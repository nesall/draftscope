#include "../internal.h"

#include <algorithm>
#include <map>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

#include "3rdparty/fmt/format.h"
#include "../stopwords.h"

namespace draftscope::core {

  namespace {

    struct PendingCluster {
      std::string kind;
      std::string term;
      uint32_t occurrence_count = 0;
      uint32_t global_count = 0;
      uint32_t min_distance_words = 0;
      uint32_t first_byte_start = 0;
    };

    struct PendingFinding {
      size_t cluster_temp_idx = 0;
      Finding finding;
    };

    struct PhraseOcc {
      uint32_t start_word_idx = 0;
      uint32_t end_word_idx = 0; // inclusive
      uint32_t chapter_idx = 0;
      uint32_t paragraph_idx = 0;
      uint32_t sentence_idx = 0;
      TextSpan span;
    };

    bool is_covered_by(const PhraseOcc &inner, const std::vector<PhraseOcc> &accepted) {
      for (const auto &outer : accepted) {
        if (inner.start_word_idx >= outer.start_word_idx && inner.end_word_idx <= outer.end_word_idx) {
          return true;
        }
      }
      return false;
    }

  } // namespace

  void analyze_repetition(const Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    std::vector<Finding> &findings,
    std::vector<RepetitionCluster> &clusters) {
    const auto &rep = config.repetition;
    if (!rep.enabled) return;

    std::unordered_set<std::string> excluded;
    for (const auto &w : rep.excluded_words) {
      const std::string norm = normalize_word(w);
      if (!norm.empty()) {
        excluded.insert(norm);
      }
    }

    std::vector<const Token *> prose_words;
    std::map<std::string, uint32_t> global_word_counts;
    prose_words.reserve(doc.tokens.size());
    for (const Token &tok : doc.tokens) {
      if (tok.kind == TokenKind::Word && tok.word_index != UINT32_MAX) {
        prose_words.push_back(&tok);
        ++global_word_counts[tok.normalized];
      }
    }
    if (prose_words.empty()) return;

    std::vector<PendingCluster> pending_clusters;
    std::vector<PendingFinding> pending_findings;
    std::vector<std::vector<PhraseOcc>> accepted_phrase_clusters;

    // --- 1. Close-proximity phrase echoes (n-grams) ---
    // Run phrases first so redundant word_echo clusters fully contained in a single
    // phrase_echo cluster can be suppressed below.
    if (rep.detect_phrases && rep.phrase_window_words > 0) {
      const uint32_t min_n = std::max<uint32_t>(2, rep.phrase_min_n);
      const uint32_t max_n = std::max<uint32_t>(min_n, rep.phrase_max_n);
      std::vector<PhraseOcc> accepted_phrase_occs;

      for (uint32_t n = max_n; n >= min_n; --n) {
        if (prose_words.size() < n) continue;

        std::map<std::string, std::vector<PhraseOcc>> phrase_positions;
        std::map<std::string, uint32_t> phrase_global_counts;

        for (size_t i = 0; i + n <= prose_words.size(); ++i) {
          const Token *first = prose_words[i];
          const Token *last = prose_words[i + n - 1];
          if (first->chapter_idx != last->chapter_idx) continue;

          bool has_content_word = false;
          std::string key;
          for (uint32_t j = 0; j < n; ++j) {
            const std::string &w = prose_words[i + j]->normalized;
            if (!is_stop_word(w) && !excluded.contains(w)) {
              has_content_word = true;
            }
            if (j > 0) key.push_back(' ');
            key.append(w);
          }
          if (!has_content_word) continue;

          ++phrase_global_counts[key];
          phrase_positions[key].push_back(PhraseOcc{
            first->word_index,
            last->word_index,
            first->chapter_idx,
            first->paragraph_idx,
            first->sentence_idx,
            offsets.make_span(first->span.byte_start, last->span.byte_end),
            });
        }

        for (const auto &[phrase, occs] : phrase_positions) {
          if (occs.size() < 2) continue;
          const uint32_t global_count = phrase_global_counts[phrase];

          size_t run_start = 0;
          while (run_start < occs.size()) {
            size_t run_end = run_start + 1;
            while (run_end < occs.size() &&
              (occs[run_end].start_word_idx - occs[run_end - 1].start_word_idx) <= rep.phrase_window_words) {
              ++run_end;
            }

            const size_t run_len = run_end - run_start;
            if (run_len >= 2) {
              // Prune if every occurrence in this run is completely subsumed by an accepted longer phrase.
              bool all_subsumed = true;
              for (size_t k = run_start; k < run_end; ++k) {
                if (!is_covered_by(occs[k], accepted_phrase_occs)) {
                  all_subsumed = false;
                  break;
                }
              }

              if (!all_subsumed) {
                uint32_t min_dist = UINT32_MAX;
                for (size_t k = run_start + 1; k < run_end; ++k) {
                  const uint32_t dist = occs[k].start_word_idx - occs[k - 1].start_word_idx;
                  if (dist < min_dist) min_dist = dist;
                }

                const size_t c_idx = pending_clusters.size();
                pending_clusters.push_back(PendingCluster{
                  "phrase_echo",
                  phrase,
                  static_cast<uint32_t>(run_len),
                  global_count,
                  min_dist,
                  occs[run_start].span.byte_start,
                  });

                const std::string severity = (run_len >= 3 || min_dist <= 40) ? "warning" : "notice";
                const std::string label = fmt::format("Phrase '{}' repeated {}x within {} words",
                  phrase, run_len, rep.phrase_window_words);

                std::vector<PhraseOcc> cluster_occs;
                cluster_occs.reserve(run_len);

                for (size_t k = run_start; k < run_end; ++k) {
                  const PhraseOcc &occ = occs[k];
                  accepted_phrase_occs.push_back(occ);
                  cluster_occs.push_back(occ);

                  const bool has_prev = (k > run_start);
                  const bool has_next = (k + 1 < run_end);
                  const uint32_t dist_prev = has_prev ? (occ.start_word_idx - occs[k - 1].start_word_idx) : 0U;
                  const uint32_t dist_next = has_next ? (occs[k + 1].start_word_idx - occ.start_word_idx) : 0U;
                  const uint32_t nearest = (has_prev && has_next)
                    ? std::min(dist_prev, dist_next)
                    : (has_prev ? dist_prev : dist_next);

                  const std::string explanation = fmt::format(
                    "Occurrence {} of {} for {}-word phrase '{}' (nearest repeat starts {} word{} away; "
                    "window: {} words; global manuscript count: {}).",
                    (k - run_start) + 1,
                    run_len,
                    n,
                    phrase,
                    nearest,
                    nearest == 1 ? "" : "s",
                    rep.phrase_window_words,
                    global_count);

                  nlohmann::json details = {
                    { "term", phrase },
                    { "n", n },
                    { "occurrence_index", static_cast<uint32_t>((k - run_start) + 1) },
                    { "cluster_count", static_cast<uint32_t>(run_len) },
                    { "distance_prev_words", has_prev ? nlohmann::json(dist_prev) : nlohmann::json(nullptr) },
                    { "distance_next_words", has_next ? nlohmann::json(dist_next) : nlohmann::json(nullptr) },
                    { "min_distance_words", min_dist },
                    { "window_words", rep.phrase_window_words },
                    { "global_count", global_count },
                  };

                  Finding f;
                  f.analyzer = "repetition";
                  f.kind = "phrase_echo";
                  f.severity = severity;
                  f.uncertain = false;
                  f.label = label;
                  f.explanation = explanation;
                  f.chapter_idx = occ.chapter_idx;
                  f.paragraph_idx = occ.paragraph_idx;
                  f.sentence_idx = occ.sentence_idx;
                  f.span = occ.span;
                  f.details = std::move(details);
                  pending_findings.push_back(PendingFinding{ c_idx, std::move(f) });
                }

                accepted_phrase_clusters.push_back(std::move(cluster_occs));
              }
            }
            run_start = run_end;
          }
        }
      }
    }

    // --- 2. Close-proximity word echoes ---
    if (rep.proximity_window_words > 0) {
      std::map<std::string, std::vector<const Token *>> positions;
      for (const Token *tok : prose_words) {
        if (utf8_codepoint_length(tok->normalized) < rep.min_word_length) continue;
        if (rep.ignore_stop_words && is_stop_word(tok->normalized)) continue;
        if (excluded.contains(tok->normalized)) continue;
        positions[tok->normalized].push_back(tok);
      }

      auto word_run_subsumed_by_phrase_cluster = [&](const std::vector<const Token *> &occs,
        size_t run_start,
        size_t run_end) -> bool {
          for (const auto &pc : accepted_phrase_clusters) {
            bool all_in_pc = true;
            for (size_t k = run_start; k < run_end; ++k) {
              const uint32_t wi = occs[k]->word_index;
              bool in_any_occ = false;
              for (const auto &p_occ : pc) {
                if (wi >= p_occ.start_word_idx && wi <= p_occ.end_word_idx) {
                  in_any_occ = true;
                  break;
                }
              }
              if (!in_any_occ) {
                all_in_pc = false;
                break;
              }
            }
            if (all_in_pc) return true;
          }
          return false;
        };

      for (const auto &[term, occs] : positions) {
        if (occs.size() < 2) continue;
        const uint32_t global_count = global_word_counts[term];

        size_t run_start = 0;
        while (run_start < occs.size()) {
          size_t run_end = run_start + 1;
          while (run_end < occs.size() &&
            (occs[run_end]->word_index - occs[run_end - 1]->word_index) <= rep.proximity_window_words) {
            ++run_end;
          }

          const size_t run_len = run_end - run_start;
          if (run_len >= 2 && !word_run_subsumed_by_phrase_cluster(occs, run_start, run_end)) {
            uint32_t min_dist = UINT32_MAX;
            for (size_t k = run_start + 1; k < run_end; ++k) {
              const uint32_t dist = occs[k]->word_index - occs[k - 1]->word_index;
              if (dist < min_dist) min_dist = dist;
            }

            const size_t c_idx = pending_clusters.size();
            pending_clusters.push_back(PendingCluster{
              "word_echo",
              term,
              static_cast<uint32_t>(run_len),
              global_count,
              min_dist,
              occs[run_start]->span.byte_start,
              });

            const std::string severity = (min_dist <= 15 || run_len >= 3) ? "warning" : "notice";
            const std::string label = fmt::format("'{}' repeated {}x within {} words",
              term, run_len, rep.proximity_window_words);

            for (size_t k = run_start; k < run_end; ++k) {
              const Token *tok = occs[k];
              const bool has_prev = (k > run_start);
              const bool has_next = (k + 1 < run_end);
              const uint32_t dist_prev = has_prev ? (tok->word_index - occs[k - 1]->word_index) : 0U;
              const uint32_t dist_next = has_next ? (occs[k + 1]->word_index - tok->word_index) : 0U;
              const uint32_t nearest = (has_prev && has_next)
                ? std::min(dist_prev, dist_next)
                : (has_prev ? dist_prev : dist_next);

              const std::string explanation = fmt::format(
                "Occurrence {} of {} in a local echo cluster of '{}' (nearest repeat is {} word{} away; "
                "window: {} words; global manuscript count: {}).",
                (k - run_start) + 1,
                run_len,
                term,
                nearest,
                nearest == 1 ? "" : "s",
                rep.proximity_window_words,
                global_count);

              nlohmann::json details = {
                { "term", term },
                { "occurrence_index", static_cast<uint32_t>((k - run_start) + 1) },
                { "cluster_count", static_cast<uint32_t>(run_len) },
                { "distance_prev_words", has_prev ? nlohmann::json(dist_prev) : nlohmann::json(nullptr) },
                { "distance_next_words", has_next ? nlohmann::json(dist_next) : nlohmann::json(nullptr) },
                { "min_distance_words", min_dist },
                { "window_words", rep.proximity_window_words },
                { "global_count", global_count },
              };

              Finding f;
              f.analyzer = "repetition";
              f.kind = "word_echo";
              f.severity = severity;
              f.uncertain = false;
              f.label = label;
              f.explanation = explanation;
              f.chapter_idx = tok->chapter_idx;
              f.paragraph_idx = tok->paragraph_idx;
              f.sentence_idx = tok->sentence_idx;
              f.span = tok->span;
              f.details = std::move(details);
              pending_findings.push_back(PendingFinding{ c_idx, std::move(f) });
            }
          }
          run_start = run_end;
        }
      }
    }

    // --- 3. Deterministic sort & stable ID assignment ---
    std::vector<size_t> cluster_order(pending_clusters.size());
    for (size_t i = 0; i < cluster_order.size(); ++i) cluster_order[i] = i;

    std::sort(cluster_order.begin(), cluster_order.end(), [&](size_t a, size_t b) {
      const auto &ca = pending_clusters[a];
      const auto &cb = pending_clusters[b];
      if (ca.first_byte_start != cb.first_byte_start) return ca.first_byte_start < cb.first_byte_start;
      if (ca.kind != cb.kind) return ca.kind < cb.kind;
      return ca.term < cb.term;
      });

    std::vector<std::string> old_to_new_id(pending_clusters.size());
    std::vector<size_t> old_to_new_idx(pending_clusters.size());
    clusters.clear();
    clusters.reserve(pending_clusters.size());

    for (size_t new_i = 0; new_i < cluster_order.size(); ++new_i) {
      const size_t old_i = cluster_order[new_i];
      const auto &pc = pending_clusters[old_i];
      const std::string cid = fmt::format("rep-c-{:04d}", static_cast<uint32_t>(new_i + 1));
      old_to_new_id[old_i] = cid;
      old_to_new_idx[old_i] = new_i;
      clusters.push_back(RepetitionCluster{
        cid,
        pc.kind,
        pc.term,
        pc.occurrence_count,
        pc.global_count,
        pc.min_distance_words,
        {},
        });
    }

    for (auto &pf : pending_findings) {
      pf.finding.cluster_id = old_to_new_id[pf.cluster_temp_idx];
    }

    std::sort(pending_findings.begin(), pending_findings.end(), [](const auto &a, const auto &b) {
      const auto &sa = a.finding.span;
      const auto &sb = b.finding.span;
      if (sa.byte_start != sb.byte_start) return sa.byte_start < sb.byte_start;
      if (sa.byte_end != sb.byte_end) return sa.byte_end < sb.byte_end;
      if (a.finding.kind != b.finding.kind) return a.finding.kind < b.finding.kind;
      return a.finding.cluster_id < b.finding.cluster_id;
      });

    findings.clear();
    findings.reserve(pending_findings.size());
    for (size_t i = 0; i < pending_findings.size(); ++i) {
      auto &pf = pending_findings[i];
      pf.finding.id = fmt::format("rep-{:04d}", static_cast<uint32_t>(i + 1));
      clusters[old_to_new_idx[pf.cluster_temp_idx]].finding_ids.push_back(pf.finding.id);
      findings.push_back(std::move(pf.finding));
    }
  }

} // namespace draftscope::core

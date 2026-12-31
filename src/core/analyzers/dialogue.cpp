#include "../internal.h"

#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "3rdparty/fmt/format.h"
#include "../stopwords.h"

namespace draftscope::core {

  namespace {

    constexpr bool is_sorted_array(const auto &arr) {
      for (size_t i = 1; i < arr.size(); ++i) {
        if (!(arr[i - 1] < arr[i])) return false;
      }
      return true;
    }

    // Strictly sorted English dialogue attribution verbs (past & present fiction forms).
    constexpr auto kAttributionVerbs = std::to_array<std::string_view>({
      "added", "adds", "admitted", "agreed", "announced", "answered", "answers",
      "asked", "asks", "barked", "begged", "bellowed", "breathed", "called",
      "calls", "chimed", "chirped", "choked", "commented", "confessed", "confirmed",
      "continued", "continues", "countered", "cried", "cries", "croaked", "declared",
      "demanded", "denied", "drawled", "echoed", "exclaimed", "explained", "explains",
      "gasped", "groaned", "growled", "grumbled", "grunted", "hissed", "hollered",
      "insisted", "interrupted", "joked", "laughed", "lied", "mumbled", "murmured",
      "murmurs", "mused", "muttered", "mutters", "noted", "objected", "observed",
      "offered", "pleaded", "pressed", "proclaimed", "promised", "protested", "purred",
      "quipped", "rasped", "recalled", "rejoined", "remarked", "remembered", "repeated",
      "replied", "replies", "responded", "retorted", "roared", "said", "says",
      "screamed", "shouted", "shouts", "shrieked", "sighed", "sighs", "snapped",
      "snaps", "snarled", "sobbed", "spat", "squeaked", "stammered", "stuttered",
      "suggested", "teased", "tells", "thought", "told", "urged", "warned",
      "whispered", "whispers", "wondered", "yelled", "yells"
      });
    static_assert(is_sorted_array(kAttributionVerbs), "kAttributionVerbs must be strictly sorted");

    // Strictly sorted common English non-adverb words ending in -ly.
    constexpr auto kNonAdverbLyWords = std::to_array<std::string_view>({
      "ally", "anomaly", "apply", "assembly", "belly", "beverly", "bodily",
      "brotherly", "bully", "burly", "butterfly", "chilly", "comely", "comply",
      "costly", "cowardly", "curly", "daily", "deadly", "disorderly", "dolly",
      "dragonfly", "early", "earthly", "elderly", "emily", "family", "fatherly",
      "firefly", "fly", "folly", "friendly", "ghastly", "ghostly", "heavenly",
      "holly", "holy", "homely", "homily", "hourly", "imply", "italy",
      "jolly", "july", "kimberly", "kingly", "knightly", "likely", "lily",
      "lonely", "lovely", "manly", "masterly", "miserly", "molly", "monopoly",
      "monthly", "motherly", "multiply", "nightly", "oily", "only", "orderly",
      "ply", "polly", "princely", "rally", "rely", "reply", "saintly",
      "sally", "scholarly", "silly", "sisterly", "slovenly", "sprightly", "stately",
      "supply", "surly", "tally", "timely", "ugly", "unlikely", "unsightly",
      "untimely", "wally", "waverly", "weekly", "womanly", "worldly", "yearly"
      });
    static_assert(is_sorted_array(kNonAdverbLyWords), "kNonAdverbLyWords must be strictly sorted");

    bool is_attribution_verb(std::string_view normalized) {
      return std::binary_search(kAttributionVerbs.begin(), kAttributionVerbs.end(), normalized);
    }

    bool is_non_adverb_ly(std::string_view normalized) {
      return std::binary_search(kNonAdverbLyWords.begin(), kNonAdverbLyWords.end(), normalized);
    }

    bool is_likely_dialogue_adverb(std::string_view normalized) {
      if (normalized.size() < 4) return false;
      if (!normalized.ends_with("ly")) return false;
      if (is_stop_word(normalized)) return false;
      if (is_non_adverb_ly(normalized)) return false;
      return true;
    }

    std::string_view tok_slice(const Document &doc, const Token &tok) {
      return std::string_view(doc.text).substr(tok.span.byte_start, tok.span.byte_end - tok.span.byte_start);
    }

    enum class QuoteKind : uint8_t {
      None,
      OpenCurly,
      CloseCurly,
      Straight,
    };

    QuoteKind classify_quote_token(const Document &doc, const Token &tok, QuoteStyle style) {
      if (tok.kind != TokenKind::Punctuation) return QuoteKind::None;
      const std::string_view s = tok_slice(doc, tok);
      if (style == QuoteStyle::Double) {
        if (s == "\xE2\x80\x9C") return QuoteKind::OpenCurly;   // U+201C “
        if (s == "\xE2\x80\x9D") return QuoteKind::CloseCurly;  // U+201D ”
        if (s == "\"") return QuoteKind::Straight;
      } else {
        if (s == "\xE2\x80\x98") return QuoteKind::OpenCurly;   // U+2018 ‘
        if (s == "\xE2\x80\x99") return QuoteKind::CloseCurly;  // U+2019 ’
        if (s == "'") return QuoteKind::Straight;
      }
      return QuoteKind::None;
    }

    bool is_sentence_terminator_tok(const Document &doc, const Token &tok) {
      if (tok.kind != TokenKind::Punctuation) return false;
      const std::string_view s = tok_slice(doc, tok);
      return s == "." || s == "!" || s == "?" || s == "\xE2\x80\xA6" || s == "...";
    }

    bool is_possessive_trailing_single(const std::vector<Token> &tokens,
      uint32_t tok_idx,
      uint32_t para_tok_start) {
      if (tok_idx <= para_tok_start) return false;
      const Token &prev = tokens[tok_idx - 1];
      const Token &curr = tokens[tok_idx];
      if (prev.kind != TokenKind::Word) return false;
      if (prev.span.byte_end != curr.span.byte_start) return false;
      return prev.normalized.ends_with("s");
    }

    struct RawDialogueSpan {
      uint32_t chapter_idx = 0;
      uint32_t paragraph_idx = 0;
      uint32_t start_tok_idx = 0;
      uint32_t end_tok_idx = 0; // exclusive
      bool multi_paragraph_continuation = false;
      bool uncertain = false;
      TextSpan span;
      uint32_t word_count = 0;
    };

    uint32_t count_balanced_curly_single_pairs(const Document &doc) {
      uint32_t pairs = 0;
      for (const Paragraph &p : doc.paragraphs) {
        if (p.is_heading || p.is_scene_break) continue;
        bool open = false;
        for (const Token &tok : doc.tokens) {
          if (tok.paragraph_idx != p.id) continue;
          const QuoteKind qk = classify_quote_token(doc, tok, QuoteStyle::Single);
          if (qk == QuoteKind::OpenCurly) {
            open = true;
          } else if (qk == QuoteKind::CloseCurly && open) {
            ++pairs;
            open = false;
          }
        }
      }
      return pairs;
    }

  } // namespace

  void analyze_dialogue(Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    DialogueReport &report,
    std::vector<DialogueChapterStats> &chapter_dialogue,
    std::vector<Finding> &findings) {
    report = DialogueReport{};
    chapter_dialogue.assign(doc.chapters.size(), DialogueChapterStats{});

    if (!config.dialogue.enabled) {
      return;
    }

    const QuoteStyle style = config.dialogue.quote_style;

    // Group token index ranges by paragraph_idx (tokens are already emitted in paragraph order).
    std::vector<std::pair<uint32_t, uint32_t>> para_tok_ranges(doc.paragraphs.size(), { 0U, 0U });
    std::vector<uint8_t> para_has_toks(doc.paragraphs.size(), 0);
    for (uint32_t i = 0; i < static_cast<uint32_t>(doc.tokens.size()); ++i) {
      const uint32_t p = doc.tokens[i].paragraph_idx;
      if (p >= para_tok_ranges.size()) continue;
      if (!para_has_toks[p]) {
        para_tok_ranges[p] = { i, i + 1 };
        para_has_toks[p] = 1;
      } else {
        para_tok_ranges[p].second = i + 1;
      }
    }

    // Collect prose words indexed by word_index.
    std::vector<const Token *> prose_words;
    prose_words.reserve(doc.tokens.size());
    for (const Token &tok : doc.tokens) {
      if (tok.kind == TokenKind::Word && tok.word_index != UINT32_MAX) {
        prose_words.push_back(&tok);
      }
    }

    std::vector<uint8_t> is_dialogue_word(prose_words.size(), 0);
    std::vector<RawDialogueSpan> raw_spans;
    std::vector<Finding> dlg_findings;

    auto paragraph_starts_with_open_quote = [&](uint32_t p_idx) -> bool {
      if (!para_has_toks[p_idx]) return false;
      const uint32_t t0 = para_tok_ranges[p_idx].first;
      const QuoteKind qk = classify_quote_token(doc, doc.tokens[t0], style);
      return qk == QuoteKind::OpenCurly || qk == QuoteKind::Straight;
      };

    auto record_span = [&](uint32_t ch_idx,
      uint32_t p_idx,
      uint32_t start_tok,
      uint32_t end_tok_excl,
      bool multi_cont,
      bool uncertain) {
        if (start_tok >= end_tok_excl) return;
        uint32_t w_count = 0;
        for (uint32_t k = start_tok; k < end_tok_excl; ++k) {
          const Token &t = doc.tokens[k];
          if (t.kind == TokenKind::Word && t.word_index != UINT32_MAX) {
            ++w_count;
            if (t.word_index < is_dialogue_word.size()) {
              is_dialogue_word[t.word_index] = 1;
            }
          }
        }
        const TextSpan sp = offsets.make_span(
          doc.tokens[start_tok].span.byte_start,
          doc.tokens[end_tok_excl - 1].span.byte_end);

        raw_spans.push_back(RawDialogueSpan{
          ch_idx,
          p_idx,
          start_tok,
          end_tok_excl,
          multi_cont,
          uncertain,
          sp,
          w_count,
          });
      };

    // Walk chapter by chapter, non-heading paragraphs.
    for (uint32_t c = 0; c < static_cast<uint32_t>(doc.chapters.size()); ++c) {
      const Chapter &ch = doc.chapters[c];
      for (uint32_t p = ch.paragraph_start; p < ch.paragraph_end; ++p) {
        if (doc.paragraphs[p].is_heading || doc.paragraphs[p].is_scene_break || !para_has_toks[p]) continue;
        const auto [t_start, t_end] = para_tok_ranges[p];

        bool in_dialogue = false;
        uint32_t open_tok_idx = 0;

        for (uint32_t t = t_start; t < t_end; ++t) {
          const QuoteKind qk = classify_quote_token(doc, doc.tokens[t], style);
          if (qk == QuoteKind::None) continue;

          if (style == QuoteStyle::Single && !in_dialogue &&
            qk != QuoteKind::OpenCurly &&
            is_possessive_trailing_single(doc.tokens, t, t_start)) {
            continue;
          }

          if (qk == QuoteKind::OpenCurly) {
            if (in_dialogue) {
              // Unclosed prior span before a new opening quote.
              record_span(c, p, open_tok_idx, t, false, true);
              Finding uf;
              uf.analyzer = "dialogue";
              uf.kind = "dialogue_uncertain";
              uf.severity = "warning";
              uf.uncertain = true;
              uf.label = "Unclosed quotation mark";
              uf.explanation = "A new opening quote appeared before the previous dialogue quote was closed; span marked uncertain.";
              uf.chapter_idx = c;
              uf.paragraph_idx = p;
              uf.sentence_idx = doc.tokens[open_tok_idx].sentence_idx;
              uf.span = doc.tokens[open_tok_idx].span;
              uf.details = { { "reason", "nested_or_unclosed_open_quote" } };
              dlg_findings.push_back(std::move(uf));
            }
            in_dialogue = true;
            open_tok_idx = t;
          } else if (qk == QuoteKind::CloseCurly) {
            if (in_dialogue) {
              record_span(c, p, open_tok_idx, t + 1, false, false);
              in_dialogue = false;
            } else {
              Finding sf;
              sf.analyzer = "dialogue";
              sf.kind = "dialogue_uncertain";
              sf.severity = "warning";
              sf.uncertain = true;
              sf.label = "Stray closing quotation mark";
              sf.explanation = "Closing quotation mark appeared without a matching opening quote in this paragraph; marked uncertain.";
              sf.chapter_idx = c;
              sf.paragraph_idx = p;
              sf.sentence_idx = doc.tokens[t].sentence_idx;
              sf.span = doc.tokens[t].span;
              sf.details = { { "reason", "stray_closing_quote" } };
              dlg_findings.push_back(std::move(sf));
            }
          } else {
            // Straight quote toggles state.
            if (!in_dialogue) {
              in_dialogue = true;
              open_tok_idx = t;
            } else {
              record_span(c, p, open_tok_idx, t + 1, false, false);
              in_dialogue = false;
            }
          }
        }

        if (in_dialogue) {
          // Check next non-heading paragraph in the same chapter for multi-paragraph continuation.
          uint32_t next_p = p + 1;
          while (next_p < ch.paragraph_end && doc.paragraphs[next_p].is_heading) {
            ++next_p;
          }
          const bool continues = (next_p < ch.paragraph_end) && paragraph_starts_with_open_quote(next_p);
          if (continues) {
            record_span(c, p, open_tok_idx, t_end, true, false);
          } else {
            record_span(c, p, open_tok_idx, t_end, false, true);
            Finding uf;
            uf.analyzer = "dialogue";
            uf.kind = "dialogue_uncertain";
            uf.severity = "warning";
            uf.uncertain = true;
            uf.label = "Unclosed quotation mark at paragraph end";
            uf.explanation = "Opening quotation mark was not closed before the end of the paragraph and the next paragraph does not open a continuation quote.";
            uf.chapter_idx = c;
            uf.paragraph_idx = p;
            uf.sentence_idx = doc.tokens[open_tok_idx].sentence_idx;
            uf.span = doc.tokens[open_tok_idx].span;
            uf.details = { { "reason", "unclosed_at_paragraph_end" } };
            dlg_findings.push_back(std::move(uf));
          }
        }
      }
    }

    // Warn when double-quote mode finds nothing but balanced curly single-quote pairs exist.
    if (style == QuoteStyle::Double && raw_spans.empty()) {
      if (count_balanced_curly_single_pairs(doc) >= 2) {
        doc.warnings.push_back(Warning{
          "POSSIBLE_SINGLE_QUOTE_DIALOGUE",
          "No double-quoted dialogue found, but paired curly single quotes were detected. Enable single-quote mode if this manuscript uses UK quote conventions.",
          std::nullopt,
          });
      }
    }

    // Build DialogueSpan records + attribution verb & adverb detection.
    std::map<std::string, uint32_t> verb_counts;
    uint32_t uncertain_spans = 0;
    uint32_t adverb_count = 0;

    report.spans.reserve(raw_spans.size());
    for (size_t i = 0; i < raw_spans.size(); ++i) {
      const RawDialogueSpan &rs = raw_spans[i];
      if (rs.uncertain) ++uncertain_spans;

      DialogueSpan ds;
      ds.id = fmt::format("dlg-s-{:04d}", static_cast<uint32_t>(i + 1));
      ds.chapter_idx = rs.chapter_idx;
      ds.paragraph_idx = rs.paragraph_idx;
      ds.span = rs.span;
      ds.word_count = rs.word_count;
      ds.multi_paragraph_continuation = rs.multi_paragraph_continuation;
      ds.uncertain = rs.uncertain;

      const auto [p_tok_start, p_tok_end] = para_tok_ranges[rs.paragraph_idx];
      const uint32_t close_sent_idx = doc.tokens[rs.end_tok_idx - 1].sentence_idx;
      const uint32_t open_sent_idx = doc.tokens[rs.start_tok_idx].sentence_idx;

      uint32_t verb_tok_idx = UINT32_MAX;
      uint32_t clause_start = 0;
      uint32_t clause_end = 0;

      // 1. Prefer post-quote attribution clause in the same sentence (up to 6 tokens).
      if (!rs.multi_paragraph_continuation && !rs.uncertain) {
        const uint32_t post_start = rs.end_tok_idx;
        uint32_t post_end = post_start;
        while (post_end < p_tok_end && (post_end - post_start) < 6U) {
          const Token &tk = doc.tokens[post_end];
          if (tk.sentence_idx != close_sent_idx) break;
          if (classify_quote_token(doc, tk, style) != QuoteKind::None) break;
          ++post_end;
          if (is_sentence_terminator_tok(doc, tk)) break;
        }
        for (uint32_t k = post_start; k < post_end; ++k) {
          const Token &tk = doc.tokens[k];
          if (tk.kind == TokenKind::Word && is_attribution_verb(tk.normalized)) {
            verb_tok_idx = k;
            clause_start = post_start;
            clause_end = post_end;
            break;
          }
        }
      }

      // 2. Fall back to pre-quote attribution clause in the same sentence (up to 6 tokens).
      if (verb_tok_idx == UINT32_MAX) {
        const uint32_t pre_end = rs.start_tok_idx;
        uint32_t pre_start = pre_end;
        while (pre_start > p_tok_start && (pre_end - pre_start) < 6U) {
          const Token &tk = doc.tokens[pre_start - 1];
          if (tk.sentence_idx != open_sent_idx) break;
          if (classify_quote_token(doc, tk, style) != QuoteKind::None) break;
          if (is_sentence_terminator_tok(doc, tk)) break;
          --pre_start;
        }
        for (uint32_t k = pre_end; k > pre_start; --k) {
          const Token &tk = doc.tokens[k - 1];
          if (tk.kind == TokenKind::Word && is_attribution_verb(tk.normalized)) {
            verb_tok_idx = k - 1;
            clause_start = pre_start;
            clause_end = pre_end;
            break;
          }
        }
      }

      if (verb_tok_idx != UINT32_MAX) {
        const Token &vt = doc.tokens[verb_tok_idx];
        ds.attribution_verb = vt.normalized;
        ds.attribution_span = vt.span;
        ++verb_counts[vt.normalized];

        if (config.dialogue.detect_attribution_adverbs) {
          // Check up to 2 tokens after verb, then up to 2 tokens before verb inside the clause.
          uint32_t adv_idx = UINT32_MAX;
          for (uint32_t k = verb_tok_idx + 1; k < clause_end && (k - verb_tok_idx) <= 2U; ++k) {
            const Token &tk = doc.tokens[k];
            if (tk.kind == TokenKind::Punctuation && tok_slice(doc, tk) != ",") break;
            if (tk.kind == TokenKind::Word && is_likely_dialogue_adverb(tk.normalized)) {
              adv_idx = k;
              break;
            }
          }
          if (adv_idx == UINT32_MAX) {
            for (uint32_t k = verb_tok_idx; k > clause_start && (verb_tok_idx - (k - 1)) <= 2U; --k) {
              const Token &tk = doc.tokens[k - 1];
              if (tk.kind == TokenKind::Punctuation && tok_slice(doc, tk) != ",") break;
              if (tk.kind == TokenKind::Word && is_likely_dialogue_adverb(tk.normalized)) {
                adv_idx = k - 1;
                break;
              }
            }
          }
          if (adv_idx != UINT32_MAX) {
            const Token &at = doc.tokens[adv_idx];
            ds.adverb = at.normalized;
            ds.adverb_span = at.span;
            ++adverb_count;

            Finding af;
            af.analyzer = "dialogue";
            af.kind = "dialogue_adverb";
            af.severity = "notice";
            af.uncertain = false;
            af.label = fmt::format("Dialogue adverb '{}' with '{}'", at.normalized, vt.normalized);
            af.explanation = fmt::format(
              "Detected '{}' near attribution verb '{}' using the -ly attribution-proximity heuristic "
              "(pre-POS-tagger rule; non-adverb -ly exceptions filtered).",
              at.normalized, vt.normalized);
            af.chapter_idx = rs.chapter_idx;
            af.paragraph_idx = rs.paragraph_idx;
            af.sentence_idx = at.sentence_idx;
            af.span = at.span;
            af.details = {
              { "adverb", at.normalized },
              { "attribution_verb", vt.normalized },
              { "dialogue_span_id", ds.id },
              { "rule", "attribution_ly_heuristic" },
            };
            dlg_findings.push_back(std::move(af));
          }
        }
      }

      report.spans.push_back(std::move(ds));
    }

    // Global & per-chapter word counts.
    uint32_t total_dialogue_words = 0;
    for (size_t wi = 0; wi < prose_words.size(); ++wi) {
      if (is_dialogue_word[wi]) {
        ++total_dialogue_words;
        const uint32_t ch = prose_words[wi]->chapter_idx;
        if (ch < chapter_dialogue.size()) {
          ++chapter_dialogue[ch].dialogue_word_count;
        }
      }
    }
    const uint32_t total_words = static_cast<uint32_t>(prose_words.size());
    report.dialogue_span_count = static_cast<uint32_t>(report.spans.size());
    report.uncertain_span_count = uncertain_spans;
    report.dialogue_word_count = total_dialogue_words;
    report.narrative_word_count = total_words >= total_dialogue_words ? (total_words - total_dialogue_words) : 0U;
    report.dialogue_word_percent = total_words > 0
      ? round_dp(static_cast<double>(total_dialogue_words) * 100.0 / static_cast<double>(total_words))
      : 0.0;
    report.dialogue_adverb_count = adverb_count;

    for (size_t c = 0; c < doc.chapters.size(); ++c) {
      const uint32_t cw = doc.chapters[c].word_count;
      chapter_dialogue[c].dialogue_word_percent = cw > 0
        ? round_dp(static_cast<double>(chapter_dialogue[c].dialogue_word_count) * 100.0 / static_cast<double>(cw))
        : 0.0;
    }

    // Sort attribution verbs by (count DESC, verb ASC).
    std::vector<std::pair<std::string, uint32_t>> verb_items(verb_counts.begin(), verb_counts.end());
    std::sort(verb_items.begin(), verb_items.end(), [](const auto &a, const auto &b) {
      if (a.second != b.second) return a.second > b.second;
      return a.first < b.first;
      });
    report.attribution_verbs.reserve(verb_items.size());
    for (const auto &[verb, count] : verb_items) {
      const double per_1000 = total_dialogue_words > 0
        ? round_dp(static_cast<double>(count) * 1000.0 / static_cast<double>(total_dialogue_words))
        : 0.0;
      report.attribution_verbs.push_back(AttributionVerbCount{ verb, count, per_1000 });
    }

    // Rolling windows over prose words.
    const uint32_t win_size = std::max<uint32_t>(1, config.dialogue.rolling_window_words);
    const uint32_t step = std::max<uint32_t>(1, config.dialogue.rolling_step_words);
    if (total_words > 0) {
      uint32_t start = 0;
      uint32_t idx = 0;
      while (start < total_words) {
        const uint32_t end = std::min<uint32_t>(total_words, start + win_size);
        uint32_t dw = 0;
        for (uint32_t wi = start; wi < end; ++wi) {
          if (is_dialogue_word[wi]) ++dw;
        }
        const uint32_t tw = end - start;
        DialogueWindow w;
        w.window_index = idx++;
        w.start_word_idx = start;
        w.end_word_idx = end;
        w.chapter_idx = prose_words[start]->chapter_idx;
        w.span = offsets.make_span(
          prose_words[start]->span.byte_start,
          prose_words[end - 1]->span.byte_end);
        w.dialogue_word_count = dw;
        w.total_word_count = tw;
        w.dialogue_percent = tw > 0
          ? round_dp(static_cast<double>(dw) * 100.0 / static_cast<double>(tw))
          : 0.0;
        report.rolling_windows.push_back(w);
        if (end >= total_words) break;
        start += step;
      }
    }

    // Deterministic sort & ID assignment for dialogue findings.
    std::sort(dlg_findings.begin(), dlg_findings.end(), [](const Finding &a, const Finding &b) {
      if (a.span.byte_start != b.span.byte_start) return a.span.byte_start < b.span.byte_start;
      if (a.span.byte_end != b.span.byte_end) return a.span.byte_end < b.span.byte_end;
      return a.kind < b.kind;
      });
    for (size_t i = 0; i < dlg_findings.size(); ++i) {
      dlg_findings[i].id = fmt::format("dlg-{:04d}", static_cast<uint32_t>(i + 1));
      findings.push_back(std::move(dlg_findings[i]));
    }
  }

} // namespace draftscope::core
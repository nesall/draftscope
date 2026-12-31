#include "internal.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "stopwords.h"

namespace draftscope::core {

  namespace {

    double percentile_linear(const std::vector<uint32_t> &sorted, double p) {
      if (sorted.empty()) return 0.0;
      if (sorted.size() == 1) return static_cast<double>(sorted[0]);
      const double rank = p * static_cast<double>(sorted.size() - 1);
      const size_t lo = static_cast<size_t>(std::floor(rank));
      const size_t hi = (lo + 1 < sorted.size()) ? (lo + 1) : lo;
      const double frac = rank - static_cast<double>(lo);
      return static_cast<double>(sorted[lo]) * (1.0 - frac) + static_cast<double>(sorted[hi]) * frac;
    }

    LengthDistribution compute_distribution(const std::vector<std::pair<uint32_t, uint32_t>> &id_and_len) {
      LengthDistribution dist;
      if (id_and_len.empty()) return dist;

      std::vector<uint32_t> vals;
      vals.reserve(id_and_len.size());
      double sum = 0.0;
      for (const auto &pair : id_and_len) {
        vals.push_back(pair.second);
        sum += static_cast<double>(pair.second);
      }
      std::sort(vals.begin(), vals.end());

      const double n = static_cast<double>(vals.size());
      const double raw_mean = sum / n;
      double sq_sum = 0.0;
      for (uint32_t v : vals) {
        const double diff = static_cast<double>(v) - raw_mean;
        sq_sum += diff * diff;
      }
      const double raw_stddev = std::sqrt(sq_sum / n);
      const double raw_p10 = percentile_linear(vals, 0.10);
      const double raw_p25 = percentile_linear(vals, 0.25);
      const double raw_p50 = percentile_linear(vals, 0.50);
      const double raw_p75 = percentile_linear(vals, 0.75);
      const double raw_p90 = percentile_linear(vals, 0.90);

      dist.count = static_cast<uint32_t>(vals.size());
      dist.min = vals.front();
      dist.max = vals.back();
      dist.mean = round_dp(raw_mean);
      dist.median = round_dp(raw_p50);
      dist.stddev = round_dp(raw_stddev);
      dist.p10 = round_dp(raw_p10);
      dist.p25 = round_dp(raw_p25);
      dist.p75 = round_dp(raw_p75);
      dist.p90 = round_dp(raw_p90);

      const double iqr = raw_p75 - raw_p25;
      if (vals.size() >= 4 && iqr > 0.0) {
        const double fence = raw_p75 + 1.5 * iqr;
        dist.outlier_threshold_high = round_dp(fence);
        for (const auto &pair : id_and_len) {
          if (static_cast<double>(pair.second) > fence) {
            dist.outlier_indices.push_back(pair.first);
          }
        }
      } else {
        dist.outlier_threshold_high = 0.0;
      }

      return dist;
    }

  } // namespace

  void compute_stats(const Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    GlobalStats &global_stats,
    std::vector<ChapterStats> &chapter_stats,
    std::vector<WordFrequency> &top_words) {
    std::map<std::string, uint32_t> freq;
    uint32_t prose_words = 0;

    for (const Token &tok : doc.tokens) {
      if (tok.kind == TokenKind::Word && tok.word_index != UINT32_MAX) {
        ++prose_words;
        ++freq[tok.normalized];
      }
    }

    std::vector<std::pair<uint32_t, uint32_t>> sent_lens;
    sent_lens.reserve(doc.sentences.size());
    for (const Sentence &s : doc.sentences) {
      sent_lens.emplace_back(s.id, s.word_count);
    }

    std::vector<std::pair<uint32_t, uint32_t>> para_lens;
    uint32_t prose_paras = 0;
    for (const Paragraph &p : doc.paragraphs) {
      if (!p.is_heading && !p.is_scene_break) {
        ++prose_paras;
        para_lens.emplace_back(p.id, p.word_count);
      }
    }

    global_stats.word_count = prose_words;
    global_stats.unique_word_count = static_cast<uint32_t>(freq.size());
    global_stats.sentence_count = static_cast<uint32_t>(doc.sentences.size());
    global_stats.paragraph_count = prose_paras;
    global_stats.chapter_count = static_cast<uint32_t>(doc.chapters.size());
    global_stats.char_count = offsets.total_chars();
    global_stats.byte_count = offsets.total_bytes();
    global_stats.sentence_length = compute_distribution(sent_lens);
    global_stats.paragraph_length = compute_distribution(para_lens);

    chapter_stats.clear();
    chapter_stats.reserve(doc.chapters.size());
    for (const Chapter &ch : doc.chapters) {
      ChapterStats cs;
      cs.chapter_id = ch.id;
      cs.title = ch.title;
      cs.word_count = ch.word_count;

      uint32_t ch_prose_paras = 0;
      for (uint32_t p = ch.paragraph_start; p < ch.paragraph_end; ++p) {
        if (!doc.paragraphs[p].is_heading && !doc.paragraphs[p].is_scene_break) {
          ++ch_prose_paras;
        }
      }
      cs.paragraph_count = ch_prose_paras;

      std::vector<std::pair<uint32_t, uint32_t>> ch_sent_lens;
      for (uint32_t s = ch.sentence_start; s < ch.sentence_end; ++s) {
        ch_sent_lens.emplace_back(s, doc.sentences[s].word_count);
      }
      cs.sentence_count = static_cast<uint32_t>(ch_sent_lens.size());
      if (!ch_sent_lens.empty()) {
        const LengthDistribution d = compute_distribution(ch_sent_lens);
        cs.mean_sentence_length = d.mean;
        cs.median_sentence_length = d.median;
      }
      chapter_stats.push_back(std::move(cs));
    }

    // Build deterministic top_words (count DESC, word ASC).
    top_words.clear();
    std::vector<std::pair<std::string, uint32_t>> items;
    items.reserve(freq.size());
    for (const auto &[word, count] : freq) {
      if (config.filter_stop_words_in_top_words && is_stop_word(word)) {
        continue;
      }
      items.emplace_back(word, count);
    }

    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b) {
      if (a.second != b.second) return a.second > b.second;
      return a.first < b.first;
      });

    const size_t limit = (config.top_words_limit > 0 && config.top_words_limit < items.size())
      ? static_cast<size_t>(config.top_words_limit)
      : items.size();

    top_words.reserve(limit);
    for (size_t i = 0; i < limit; ++i) {
      const double per_1000 = (prose_words > 0)
        ? round_dp(static_cast<double>(items[i].second) * 1000.0 / static_cast<double>(prose_words))
        : 0.0;
      top_words.push_back(WordFrequency{ items[i].first, items[i].second, per_1000 });
    }
  }

} // namespace draftscope::core

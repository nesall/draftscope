#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "3rdparty/nlohmann/json.hpp"
#include "core/document.h"
#include "core/types.h"

namespace draftscope {

  struct LengthDistribution {
    uint32_t count = 0;
    uint32_t min = 0;
    uint32_t max = 0;
    double mean = 0.0;
    double median = 0.0;
    double stddev = 0.0;
    double p10 = 0.0;
    double p25 = 0.0;
    double p75 = 0.0;
    double p90 = 0.0;
    double outlier_threshold_high = 0.0;
    std::vector<uint32_t> outlier_indices;
  };

  struct WordFrequency {
    std::string word;
    uint32_t count = 0;
    double per_1000_words = 0.0;
  };

  struct ChapterStats {
    uint32_t chapter_id = 0;
    std::string title;
    uint32_t word_count = 0;
    uint32_t sentence_count = 0;
    uint32_t paragraph_count = 0;
    double mean_sentence_length = 0.0;
    double median_sentence_length = 0.0;
    uint32_t finding_count = 0;
    double findings_per_1000_words = 0.0;
  };

  struct GlobalStats {
    uint32_t word_count = 0;
    uint32_t unique_word_count = 0;
    uint32_t sentence_count = 0;
    uint32_t paragraph_count = 0;
    uint32_t chapter_count = 0;
    uint32_t char_count = 0;
    uint32_t byte_count = 0;
    LengthDistribution sentence_length;
    LengthDistribution paragraph_length;
  };

  struct Finding {
    std::string id;
    std::string analyzer;
    std::string kind;
    std::string severity;
    bool uncertain = false;
    std::string label;
    std::string explanation;
    uint32_t chapter_idx = 0;
    uint32_t paragraph_idx = 0;
    uint32_t sentence_idx = 0;
    TextSpan span;
    std::string cluster_id;
    nlohmann::json details;
  };

  struct RepetitionCluster {
    std::string cluster_id;
    std::string kind;
    std::string term;
    uint32_t occurrence_count = 0;
    uint32_t global_count = 0;
    uint32_t min_distance_words = 0;
    std::vector<std::string> finding_ids;
  };

  struct ReportMeta {
    std::string engine_version;
    std::string schema_version;
    std::string rules_hash;
    std::string lexicon_version = "none";
    AnalysisConfig config;
  };

  struct AnalysisReport {
    ReportMeta meta;
    Document document;
    GlobalStats global_stats;
    std::vector<ChapterStats> chapter_stats;
    std::vector<WordFrequency> top_words;
    std::vector<Finding> findings;
    std::vector<RepetitionCluster> repetition_clusters;
  };

} // namespace draftscope

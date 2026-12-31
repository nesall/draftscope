#pragma once

#include <filesystem>
#include <string_view>

#include "core/analysis.h"
#include "core/document.h"
#include "core/types.h"
#include "utf8_utils.h"

namespace draftscope::core {

  Document ingest_text(std::string_view raw_text,
    std::string_view source_name,
    std::string_view source_format);

  Document ingest_file(const std::filesystem::path &path);

  OffsetIndex build_structure(Document &doc, const AnalysisConfig &config);

  void compute_stats(const Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    GlobalStats &global_stats,
    std::vector<ChapterStats> &chapter_stats,
    std::vector<WordFrequency> &top_words);

  void analyze_repetition(const Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    std::vector<Finding> &findings,
    std::vector<RepetitionCluster> &clusters);

} // namespace draftscope::core

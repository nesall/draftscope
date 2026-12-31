#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

#include "core/analysis.h"
#include "core/document.h"
#include "core/types.h"
#include "utf8_utils.h"

namespace draftscope::core {

  struct IngestedDocument {
    Document doc;
    std::vector<uint32_t> heading_paragraph_hints;
  };

  struct DialogueChapterStats {
    uint32_t dialogue_word_count = 0;
    double dialogue_word_percent = 0.0;
  };

  IngestedDocument ingest_text(std::string_view raw_text,
    std::string_view source_name,
    std::string_view source_format);

  IngestedDocument ingest_docx(const std::filesystem::path &path);

  IngestedDocument ingest_file(const std::filesystem::path &path);

  OffsetIndex build_structure(Document &doc,
    const AnalysisConfig &config,
    const std::vector<uint32_t> &heading_paragraph_hints = {});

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

  void analyze_dialogue(Document &doc,
    const OffsetIndex &offsets,
    const AnalysisConfig &config,
    DialogueReport &report,
    std::vector<DialogueChapterStats> &chapter_dialogue,
    std::vector<Finding> &findings);

  uint32_t count_syllables_word(std::string_view word);

  void analyze_readability(const Document &doc,
    const AnalysisConfig &config,
    ReadabilityReport &report);

} // namespace draftscope::core
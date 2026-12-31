#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace draftscope {

  inline constexpr const char *kSchemaVersion = "1.1.0";

  struct TextSpan {
    uint32_t byte_start = 0;
    uint32_t byte_end = 0;
    uint32_t char_start = 0;
    uint32_t char_end = 0;
    uint32_t utf16_start = 0;
    uint32_t utf16_end = 0;

    bool operator==(const TextSpan &) const = default;
  };

  struct Warning {
    std::string code;
    std::string message;
    std::optional<TextSpan> span;
  };

  enum class ParagraphMode : uint8_t {
    Auto,
    BlankLine,
    SingleNewline,
  };

  enum class QuoteStyle : uint8_t {
    Double,
    Single,
  };

  struct DialogueConfig {
    bool enabled = true;
    QuoteStyle quote_style = QuoteStyle::Double;
    uint32_t rolling_window_words = 250;
    uint32_t rolling_step_words = 100;
    bool detect_attribution_adverbs = true;
  };

  struct ReadabilityConfig {
    bool enabled = true;
  };

  struct RepetitionConfig {
    bool enabled = true;
    uint32_t proximity_window_words = 50;
    uint32_t min_word_length = 4;
    bool ignore_stop_words = true;
    bool detect_phrases = true;
    uint32_t phrase_min_n = 2;
    uint32_t phrase_max_n = 4;
    uint32_t phrase_window_words = 150;
    std::vector<std::string> excluded_words;
  };

  struct AnalysisConfig {
    ParagraphMode paragraph_mode = ParagraphMode::Auto;
    bool filter_stop_words_in_top_words = true;
    uint32_t top_words_limit = 50;
    bool include_tokens = false;
    std::vector<uint32_t> manual_chapter_paragraph_indices;
    RepetitionConfig repetition;
    DialogueConfig dialogue;
    ReadabilityConfig readability;
  };

} // namespace draftscope

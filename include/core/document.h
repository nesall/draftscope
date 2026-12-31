#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/types.h"

namespace draftscope {

  enum class TokenKind : uint8_t {
    Word,
    Number,
    Punctuation,
    Symbol,
  };

  struct Token {
    uint32_t id = 0;
    TextSpan span;
    TokenKind kind = TokenKind::Word;
    std::string normalized;
    uint32_t chapter_idx = 0;
    uint32_t paragraph_idx = 0;
    uint32_t sentence_idx = 0;
    uint32_t word_index = UINT32_MAX;
  };

  struct Sentence {
    uint32_t id = 0;
    TextSpan span;
    uint32_t chapter_idx = 0;
    uint32_t paragraph_idx = 0;
    uint32_t token_start = 0;
    uint32_t token_end = 0;
    uint32_t word_count = 0;
  };

  struct Paragraph {
    uint32_t id = 0;
    TextSpan span;
    uint32_t chapter_idx = 0;
    uint32_t sentence_start = 0;
    uint32_t sentence_end = 0;
    uint32_t word_count = 0;
    bool is_heading = false;
    bool is_scene_break = false;
  };

  struct Chapter {
    uint32_t id = 0;
    std::string title;
    bool auto_detected = false;
    TextSpan span;
    uint32_t paragraph_start = 0;
    uint32_t paragraph_end = 0;
    uint32_t sentence_start = 0;
    uint32_t sentence_end = 0;
    uint32_t word_count = 0;
  };

  struct Document {
    std::string source_name;
    std::string source_format;
    std::string text;
    std::vector<Chapter> chapters;
    std::vector<Paragraph> paragraphs;
    std::vector<Sentence> sentences;
    std::vector<Token> tokens;
    std::vector<Warning> warnings;
  };

} // namespace draftscope

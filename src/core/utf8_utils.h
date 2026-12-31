#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/types.h"

namespace draftscope::core {

  struct OffsetEntry {
    uint32_t char_offset = 0;
    uint32_t utf16_offset = 0;
  };

  class OffsetIndex {
  public:
    explicit OffsetIndex(std::string_view text);

    TextSpan make_span(uint32_t byte_start, uint32_t byte_end) const;
    uint32_t total_chars() const;
    uint32_t total_utf16() const;
    uint32_t total_bytes() const;

  private:
    std::vector<OffsetEntry> entries_;
  };

  std::string normalize_word(std::string_view utf8_word);
  std::string trim_horizontal(std::string_view s);
  bool is_word_codepoint(char32_t cp);
  bool is_digit_codepoint(char32_t cp);
  bool is_whitespace_codepoint(char32_t cp);
  bool is_uppercase_letter(char32_t cp);
  bool is_lowercase_letter(char32_t cp);
  uint32_t utf8_codepoint_length(std::string_view s);
  std::string sha256_hex(std::string_view data);
  double round_dp(double v, int dp = 4);

} // namespace draftscope::core

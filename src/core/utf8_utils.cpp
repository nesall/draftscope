#include "utf8_utils.h"

#include <array>
#include <cmath>
#include <cstring>

#include "3rdparty/fmt/format.h"
#include "3rdparty/utf8.h"

namespace draftscope::core {

  namespace {

    constexpr uint32_t rotr(uint32_t x, uint32_t n) {
      return (x >> n) | (x << (32U - n));
    }

    constexpr std::array<uint32_t, 64> kSha256K = {
      0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
      0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
      0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
      0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
      0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
      0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
      0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
      0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
    };

    char32_t fold_lowercase(char32_t cp) {
      if (cp >= U'A' && cp <= U'Z') {
        return cp + (U'a' - U'A');
      }
      if ((cp >= 0x00C0 && cp <= 0x00D6) || (cp >= 0x00D8 && cp <= 0x00DE)) {
        return cp + 0x20;
      }
      // Latin Extended-A: pairs at even code points 0x0100..0x012E, 0x0132..0x0136,
      // 0x014A..0x0176, odd code points 0x0139..0x0147, 0x0179..0x017D.
      if (cp >= 0x0100 && cp <= 0x012E && (cp % 2 == 0)) return cp + 1;
      if (cp >= 0x0132 && cp <= 0x0136 && (cp % 2 == 0)) return cp + 1;
      if (cp >= 0x0139 && cp <= 0x0147 && (cp % 2 == 1)) return cp + 1;
      if (cp >= 0x014A && cp <= 0x0176 && (cp % 2 == 0)) return cp + 1;
      if (cp == 0x0178) return 0x00FF;
      if (cp >= 0x0179 && cp <= 0x017D && (cp % 2 == 1)) return cp + 1;
      // Curly apostrophe normalization
      if (cp == 0x2019 || cp == 0x2018) return U'\'';
      return cp;
    }

  } // namespace

  OffsetIndex::OffsetIndex(std::string_view text) {
    entries_.resize(text.size() + 1);
    uint32_t chars = 0;
    uint32_t utf16 = 0;
    const char *begin = text.data();
    const char *end = begin + text.size();
    const char *it = begin;

    while (it < end) {
      const size_t start_idx = static_cast<size_t>(it - begin);
      const char *next_it = it;
      const char32_t cp = utf8::unchecked::next(next_it);
      const size_t end_idx = static_cast<size_t>(next_it - begin);
      for (size_t i = start_idx; i < end_idx; ++i) {
        entries_[i] = OffsetEntry{ chars, utf16 };
      }
      chars += 1;
      utf16 += (cp > 0xFFFF) ? 2U : 1U;
      it = next_it;
    }
    entries_[text.size()] = OffsetEntry{ chars, utf16 };
  }

  TextSpan OffsetIndex::make_span(uint32_t byte_start, uint32_t byte_end) const {
    const uint32_t max_b = total_bytes();
    const uint32_t bs = (byte_start <= max_b) ? byte_start : max_b;
    const uint32_t be = (byte_end <= max_b) ? byte_end : max_b;
    const auto &s = entries_[bs];
    const auto &e = entries_[be];
    return TextSpan{ bs, be, s.char_offset, e.char_offset, s.utf16_offset, e.utf16_offset };
  }

  uint32_t OffsetIndex::total_chars() const {
    return entries_.empty() ? 0U : entries_.back().char_offset;
  }

  uint32_t OffsetIndex::total_utf16() const {
    return entries_.empty() ? 0U : entries_.back().utf16_offset;
  }

  uint32_t OffsetIndex::total_bytes() const {
    return entries_.empty() ? 0U : static_cast<uint32_t>(entries_.size() - 1);
  }

  std::string normalize_word(std::string_view utf8_word) {
    std::string out;
    out.reserve(utf8_word.size());
    const char *it = utf8_word.data();
    const char *end = it + utf8_word.size();
    while (it < end) {
      const char32_t cp = utf8::unchecked::next(it);
      const char32_t folded = fold_lowercase(cp);
      utf8::unchecked::append(folded, std::back_inserter(out));
    }
    return out;
  }

  std::string trim_horizontal(std::string_view s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t')) --e;
    return std::string(s.substr(b, e - b));
  }

  bool is_digit_codepoint(char32_t cp) {
    return cp >= U'0' && cp <= U'9';
  }

  bool is_whitespace_codepoint(char32_t cp) {
    if (cp == U' ' || cp == U'\t' || cp == U'\n' || cp == U'\r' || cp == U'\f' || cp == U'\v') {
      return true;
    }
    if (cp == 0x00A0 || cp == 0x1680 || cp == 0x202F || cp == 0x205F || cp == 0x3000 || cp == 0xFEFF) {
      return true;
    }
    return (cp >= 0x2000 && cp <= 0x200A);
  }

  bool is_word_codepoint(char32_t cp) {
    if ((cp >= U'a' && cp <= U'z') || (cp >= U'A' && cp <= U'Z')) return true;
    if (cp >= U'0' && cp <= U'9') return true;
    if (cp < 0x00C0) return false;
    // Exclude common non-word Latin-1 symbols/punctuation.
    if (cp == 0x00D7 || cp == 0x00F7) return false;
    // Exclude general punctuation, dashes, quotes, ellipsis, currency, arrows, math, box drawing, geometric, dingbats.
    if (cp >= 0x2000 && cp <= 0x2BFF) return false;
    // Exclude CJK symbols & punctuation.
    if (cp >= 0x3000 && cp <= 0x303F) return false;
    // Exclude replacement char and specials.
    if (cp >= 0xFFF0 && cp <= 0xFFFF) return false;
    // Exclude emoji & supplementary symbol blocks.
    if (cp >= 0x1F000) return false;
    return true;
  }

  bool is_uppercase_letter(char32_t cp) {
    if (cp >= U'A' && cp <= U'Z') return true;
    if ((cp >= 0x00C0 && cp <= 0x00D6) || (cp >= 0x00D8 && cp <= 0x00DE)) return true;
    if (cp >= 0x0100 && cp <= 0x012E && (cp % 2 == 0)) return true;
    if (cp >= 0x0132 && cp <= 0x0136 && (cp % 2 == 0)) return true;
    if (cp >= 0x0139 && cp <= 0x0147 && (cp % 2 == 1)) return true;
    if (cp >= 0x014A && cp <= 0x0176 && (cp % 2 == 0)) return true;
    if (cp == 0x0178) return true;
    if (cp >= 0x0179 && cp <= 0x017D && (cp % 2 == 1)) return true;
    return false;
  }

  bool is_lowercase_letter(char32_t cp) {
    if (cp >= U'a' && cp <= U'z') return true;
    if ((cp >= 0x00DF && cp <= 0x00F6) || (cp >= 0x00F8 && cp <= 0x00FF)) return true;
    if (cp >= 0x0101 && cp <= 0x012F && (cp % 2 == 1)) return true;
    if (cp >= 0x0133 && cp <= 0x0137 && (cp % 2 == 1)) return true;
    if (cp >= 0x013A && cp <= 0x0148 && (cp % 2 == 0)) return true;
    if (cp >= 0x014B && cp <= 0x0177 && (cp % 2 == 1)) return true;
    if (cp >= 0x017A && cp <= 0x017E && (cp % 2 == 0)) return true;
    return false;
  }

  uint32_t utf8_codepoint_length(std::string_view s) {
    uint32_t count = 0;
    const char *it = s.data();
    const char *end = it + s.size();
    while (it < end) {
      utf8::unchecked::next(it);
      ++count;
    }
    return count;
  }

  std::string sha256_hex(std::string_view data) {
    std::vector<uint8_t> msg(data.begin(), data.end());
    const uint64_t bit_len = static_cast<uint64_t>(msg.size()) * 8ULL;

    msg.push_back(0x80U);
    while ((msg.size() % 64U) != 56U) {
      msg.push_back(0x00U);
    }
    for (int i = 7; i >= 0; --i) {
      msg.push_back(static_cast<uint8_t>((bit_len >> (i * 8)) & 0xFFU));
    }

    std::array<uint32_t, 8> h = {
      0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
      0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };

    std::array<uint32_t, 64> w{};
    for (size_t offset = 0; offset < msg.size(); offset += 64U) {
      for (size_t i = 0; i < 16U; ++i) {
        w[i] = (static_cast<uint32_t>(msg[offset + i * 4]) << 24) |
          (static_cast<uint32_t>(msg[offset + i * 4 + 1]) << 16) |
          (static_cast<uint32_t>(msg[offset + i * 4 + 2]) << 8) |
          (static_cast<uint32_t>(msg[offset + i * 4 + 3]));
      }
      for (size_t i = 16U; i < 64U; ++i) {
        const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
      }

      uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
      uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];

      for (size_t i = 0; i < 64U; ++i) {
        const uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const uint32_t ch = (e & f) ^ ((~e) & g);
        const uint32_t temp1 = hh + s1 + ch + kSha256K[i] + w[i];
        const uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = s0 + maj;

        hh = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
      }

      h[0] += a;
      h[1] += b;
      h[2] += c;
      h[3] += d;
      h[4] += e;
      h[5] += f;
      h[6] += g;
      h[7] += hh;
    }

    return fmt::format("{:08x}{:08x}{:08x}{:08x}{:08x}{:08x}{:08x}{:08x}",
      h[0], h[1], h[2], h[3], h[4], h[5], h[6], h[7]);
  }

  double round_dp(double v, int dp) {
    if (!std::isfinite(v)) return 0.0;
    double scale = 1.0;
    for (int i = 0; i < dp; ++i) {
      scale *= 10.0;
    }
    const double magnitude = std::floor(std::abs(v) * scale + 0.5) / scale;
    const double result = (v < 0.0) ? -magnitude : magnitude;
    return (result == 0.0) ? 0.0 : result;
  }

} // namespace draftscope::core

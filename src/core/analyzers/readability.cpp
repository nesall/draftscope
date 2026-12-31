#include "../internal.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

#include "3rdparty/utf8.h"

namespace draftscope::core {

  namespace {

    struct SyllableException {
      std::string_view word;
      uint32_t syllables;
    };

    constexpr bool exceptions_sorted(const auto &arr) {
      for (size_t i = 1; i < arr.size(); ++i) {
        if (!(arr[i - 1].word < arr[i].word)) return false;
      }
      return true;
    }

    // Strictly sorted irregular English/loanword syllable exceptions.
    constexpr std::array<SyllableException, 31> kSyllableExceptions = { {
      { "able", 2 },
      { "area", 3 },
      { "beautiful", 3 },
      { "being", 2 },
      { "business", 2 },
      { "cafe", 2 },
      { "created", 3 },
      { "dialogue", 3 },
      { "different", 3 },
      { "doing", 2 },
      { "evening", 2 },
      { "every", 2 },
      { "fire", 1 },
      { "going", 2 },
      { "hour", 1 },
      { "idea", 3 },
      { "little", 2 },
      { "maybe", 2 },
      { "our", 1 },
      { "people", 2 },
      { "poem", 2 },
      { "poet", 2 },
      { "queue", 1 },
      { "quiet", 2 },
      { "real", 1 },
      { "recipe", 3 },
      { "renee", 2 },
      { "rhythm", 2 },
      { "table", 2 },
      { "the", 1 },
      { "their", 1 },
    } };
    static_assert(exceptions_sorted(kSyllableExceptions), "kSyllableExceptions must be strictly sorted");

    char fold_ascii_letter(char32_t cp) {
      if (cp >= U'a' && cp <= U'z') return static_cast<char>(cp);
      if (cp >= U'A' && cp <= U'Z') return static_cast<char>(cp + 32);
      // Fold common Latin-1 accented vowels for syllable counting.
      switch (cp) {
        case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E3: case 0x00E4: case 0x00E5:
        case 0x00C0: case 0x00C1: case 0x00C2: case 0x00C3: case 0x00C4: case 0x00C5:
          return 'a';
        case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB:
        case 0x00C8: case 0x00C9: case 0x00CA: case 0x00CB:
          return 'e';
        case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF:
        case 0x00CC: case 0x00CD: case 0x00CE: case 0x00CF:
          return 'i';
        case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F5: case 0x00F6:
        case 0x00D2: case 0x00D3: case 0x00D4: case 0x00D5: case 0x00D6:
          return 'o';
        case 0x00F9: case 0x00FA: case 0x00FB: case 0x00FC:
        case 0x00D9: case 0x00DA: case 0x00DB: case 0x00DC:
          return 'u';
        case 0x00FD: case 0x00FF: case 0x00DD:
          return 'y';
        case 0x00E7: case 0x00C7:
          return 'c';
        case 0x00F1: case 0x00D1:
          return 'n';
        default:
          return '\0';
      }
    }

    bool is_vowel(char c) {
      return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u' || c == 'y';
    }

    uint32_t count_syllables_part(std::string_view part) {
      std::string letters;
      letters.reserve(part.size());
      const char *it = part.data();
      const char *end = it + part.size();
      while (it < end) {
        const char32_t cp = utf8::unchecked::next(it);
        const char folded = fold_ascii_letter(cp);
        if (folded != '\0') {
          letters.push_back(folded);
        }
      }
      if (letters.empty()) return 0;

      // Binary search irregular exception list.
      auto found = std::lower_bound(
        kSyllableExceptions.begin(),
        kSyllableExceptions.end(),
        std::string_view(letters),
        [](const SyllableException &entry, std::string_view key) {
          return entry.word < key;
        });
      if (found != kSyllableExceptions.end() && found->word == letters) {
        return found->syllables;
      }

      if (letters.size() <= 3) return 1;

      int count = 0;
      bool prev_vowel = false;
      for (char c : letters) {
        const bool v = is_vowel(c);
        if (v && !prev_vowel) {
          ++count;
        }
        prev_vowel = v;
      }

      const size_t n = letters.size();

      // Trailing silent 'e' (preserve consonant + "le" like "table", "bottle").
      if (letters[n - 1] == 'e') {
        const bool is_consonant_le = (n >= 3 && letters[n - 2] == 'l' && !is_vowel(letters[n - 3]));
        if (!is_consonant_le && count > 1) {
          --count;
        }
      }
      // Trailing silent "ed" (preserve "-ted", "-ded", and consonant + "-led" like "rattled").
      else if (n >= 4 && letters[n - 2] == 'e' && letters[n - 1] == 'd') {
        const char before_ed = letters[n - 3];
        const bool is_consonant_led = (before_ed == 'l' && n >= 4 && !is_vowel(letters[n - 4]));
        if (before_ed != 't' && before_ed != 'd' && !is_consonant_led && count > 1) {
          --count;
        }
      }

      // Split vowel digraphs that commonly form separate syllables (excluding tion/sion/qu/cious/tious).
      for (size_t i = 0; i + 1 < n; ++i) {
        const char a = letters[i];
        const char b = letters[i + 1];
        const bool is_split =
          (a == 'i' && (b == 'a' || b == 'o' || b == 'u' || b == 'i')) ||
          (a == 'e' && b == 'o') ||
          (a == 'u' && (b == 'a' || b == 'o'));
        if (!is_split) continue;

        // Skip "qu" + vowel ("quiet", "equal", "quote").
        if (a == 'u' && i > 0 && letters[i - 1] == 'q') continue;

        // Skip "tion", "sion", "cious", "tious".
        if (a == 'i' && b == 'o' && i > 0) {
          const char prev = letters[i - 1];
          if ((prev == 't' || prev == 's' || prev == 'c') && i + 2 < n &&
            (letters[i + 2] == 'n' || letters[i + 2] == 'u')) {
            continue;
          }
        }
        ++count;
      }

      return static_cast<uint32_t>(std::max(1, count));
    }

    ReadabilityMetrics compute_metrics(uint32_t words, uint32_t sentences, uint32_t syllables) {
      ReadabilityMetrics m;
      m.word_count = words;
      m.sentence_count = sentences;
      m.syllable_count = syllables;
      if (words == 0 || sentences == 0) {
        m.valid = false;
        return m;
      }
      const double w = static_cast<double>(words);
      const double s = static_cast<double>(sentences);
      const double y = static_cast<double>(syllables);
      const double asl = w / s;
      const double asw = y / w;

      m.valid = true;
      m.avg_sentence_length = round_dp(asl);
      m.avg_syllables_per_word = round_dp(asw);
      m.flesch_reading_ease = round_dp(206.835 - 1.015 * asl - 84.6 * asw);
      m.flesch_kincaid_grade = round_dp(0.39 * asl + 11.8 * asw - 15.59);
      return m;
    }

  } // namespace

  uint32_t count_syllables_word(std::string_view word) {
    const std::string norm = normalize_word(word);
    if (norm.empty()) return 0;

    uint32_t total = 0;
    size_t start = 0;
    while (start < norm.size()) {
      const size_t dash = norm.find('-', start);
      const size_t end = (dash == std::string::npos) ? norm.size() : dash;
      if (end > start) {
        total += count_syllables_part(std::string_view(norm).substr(start, end - start));
      }
      if (dash == std::string::npos) break;
      start = dash + 1;
    }
    return total > 0 ? total : 1U;
  }

  void analyze_readability(const Document &doc,
    const AnalysisConfig &config,
    ReadabilityReport &report) {
    report = ReadabilityReport{};
    report.disclaimer =
      "Readability scores are proxies for surface textual complexity (sentence length and syllable density), not measures of literary quality.";

    if (!config.readability.enabled) {
      return;
    }

    uint32_t global_words = 0;
    uint32_t global_syllables = 0;
    std::vector<uint32_t> ch_words(doc.chapters.size(), 0);
    std::vector<uint32_t> ch_syllables(doc.chapters.size(), 0);

    for (const Token &tok : doc.tokens) {
      if (tok.kind == TokenKind::Word && tok.word_index != UINT32_MAX) {
        const uint32_t syl = count_syllables_word(tok.normalized);
        ++global_words;
        global_syllables += syl;
        if (tok.chapter_idx < doc.chapters.size()) {
          ++ch_words[tok.chapter_idx];
          ch_syllables[tok.chapter_idx] += syl;
        }
      }
    }

    const uint32_t global_sentences = static_cast<uint32_t>(doc.sentences.size());
    report.global = compute_metrics(global_words, global_sentences, global_syllables);

    report.chapters.reserve(doc.chapters.size());
    for (size_t c = 0; c < doc.chapters.size(); ++c) {
      const Chapter &ch = doc.chapters[c];
      const uint32_t ch_sents = ch.sentence_end >= ch.sentence_start ? (ch.sentence_end - ch.sentence_start) : 0U;
      report.chapters.push_back(ChapterReadability{
        ch.id,
        ch.title,
        compute_metrics(ch_words[c], ch_sents, ch_syllables[c]),
        });
    }
  }

} // namespace draftscope::core
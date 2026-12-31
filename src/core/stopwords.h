#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace draftscope::core {

  inline constexpr std::string_view stopwords_version() {
    return "stopwords-en-v1";
  }

  // Strictly sorted lexicographically for deterministic binary search.
  inline constexpr std::array<std::string_view, 126> kEnglishStopWords = {
    "a", "about", "above", "after", "again", "against", "all", "am", "an", "and",
    "any", "are", "as", "at", "be", "because", "been", "before", "being", "below",
    "between", "both", "but", "by", "can", "could", "did", "do", "does", "doing",
    "down", "during", "each", "few", "for", "from", "further", "had", "has", "have",
    "having", "he", "her", "here", "hers", "herself", "him", "himself", "his", "how",
    "i", "if", "in", "into", "is", "it", "its", "itself", "just", "me",
    "more", "most", "my", "myself", "no", "nor", "not", "now", "of", "off",
    "on", "once", "only", "or", "other", "our", "ours", "ourselves", "out", "over",
    "own", "same", "she", "should", "so", "some", "such", "than", "that", "the",
    "their", "theirs", "them", "themselves", "then", "there", "these", "they", "this", "those",
    "through", "to", "too", "under", "until", "up", "very", "was", "we", "were",
    "what", "when", "where", "which", "while", "who", "whom", "why", "will", "with",
    "would", "you", "your", "yours", "yourself", "yourselves"
  };

  constexpr bool stopwords_are_sorted() {
    for (size_t i = 1; i < kEnglishStopWords.size(); ++i) {
      if (!(kEnglishStopWords[i - 1] < kEnglishStopWords[i])) {
        return false;
      }
    }
    return true;
  }

  static_assert(stopwords_are_sorted(), "kEnglishStopWords must be strictly sorted");

  inline bool is_stop_word(std::string_view normalized) {
    return std::binary_search(kEnglishStopWords.begin(), kEnglishStopWords.end(), normalized);
  }

} // namespace draftscope::core

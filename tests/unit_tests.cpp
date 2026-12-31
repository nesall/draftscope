#include <algorithm>
#include <cmath>
#include <iostream>
#include <string>
#include <string_view>

#include "3rdparty/utf8.h"
#include "core/engine.h"

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg, int line) {
  if (!cond) {
    std::cerr << "[FAIL] line " << line << ": " << msg << "\n";
    ++g_failures;
  }
}

#define EXPECT(cond, msg) expect((cond), (msg), __LINE__)

std::u16string to_utf16(std::string_view utf8_str) {
  std::u16string out;
  const char* it = utf8_str.data();
  const char* end = it + utf8_str.size();
  while (it < end) {
    const char32_t cp = utf8::unchecked::next(it);
    if (cp <= 0xFFFF) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      const char32_t v = cp - 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (v >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (v & 0x3FF)));
    }
  }
  return out;
}

uint32_t count_codepoints(std::string_view utf8_str) {
  uint32_t c = 0;
  const char* it = utf8_str.data();
  const char* end = it + utf8_str.size();
  while (it < end) {
    utf8::unchecked::next(it);
    ++c;
  }
  return c;
}

void verify_span_invariants(const draftscope::Document& doc, const draftscope::TextSpan& s) {
  EXPECT(s.byte_start <= s.byte_end, "byte_start <= byte_end");
  EXPECT(s.byte_end <= doc.text.size(), "byte_end <= text.size()");
  const std::string_view prefix(doc.text.data(), s.byte_start);
  const std::string_view slice(doc.text.data() + s.byte_start, s.byte_end - s.byte_start);
  EXPECT(s.char_start == count_codepoints(prefix), "char_start matches prefix codepoints");
  EXPECT(s.char_end == s.char_start + count_codepoints(slice), "char_end matches slice codepoints");
  EXPECT(s.utf16_start == to_utf16(prefix).size(), "utf16_start matches prefix UTF-16 length");
  EXPECT(s.utf16_end == s.utf16_start + to_utf16(slice).size(), "utf16_end matches slice UTF-16 length");
}

void test_triple_offsets_unicode() {
  draftscope::Engine engine;
  // Contains curly quotes, em-dash, accented e, and 4-byte UTF-8 / 2-unit UTF-16 emoji.
  const std::string text = "\xE2\x80\x9C" "Ren\xC3\xA9" "e\xE2\x80\x9D smiled \xF0\x9F\x98\x80 \xE2\x80\x94 then smiled again.";
  const auto report = engine.analyze_text(text);
  const auto& doc = report.document;

  EXPECT(doc.tokens.size() >= 6, "tokenized unicode passage");
  for (const auto& t : doc.tokens) verify_span_invariants(doc, t.span);
  for (const auto& s : doc.sentences) verify_span_invariants(doc, s.span);
  for (const auto& p : doc.paragraphs) verify_span_invariants(doc, p.span);
  for (const auto& c : doc.chapters) verify_span_invariants(doc, c.span);
  for (const auto& f : report.findings) verify_span_invariants(doc, f.span);

  // Check exact slice of the word after emoji ("then")
  auto it = std::find_if(doc.tokens.begin(), doc.tokens.end(), [](const auto& t) {
    return t.normalized == "then";
  });
  EXPECT(it != doc.tokens.end(), "found token 'then' after emoji");
  if (it != doc.tokens.end()) {
    EXPECT(it->span.utf16_start > it->span.char_start,
           "utf16_start strictly exceeds char_start after supplementary-plane emoji");
    EXPECT(it->span.utf16_start == it->span.char_start + 1,
           "emoji adds exactly +1 UTF-16 unit over codepoint count");
    const std::u16string u16 = to_utf16(doc.text);
    const std::u16string sliced = u16.substr(it->span.utf16_start, it->span.utf16_end - it->span.utf16_start);
    EXPECT(sliced == u"then", "UTF-16 slice recovers 'then'");
  }
}

void test_bom_and_crlf_invariance() {
  draftscope::Engine engine;
  const std::string lf = "Chapter 1\n\nAlpha beta gamma alpha.\n";
  const std::string bom_crlf = std::string("\xEF\xBB\xBF", 3) + "Chapter 1\r\n\r\nAlpha beta gamma alpha.\r\n";

  const auto r_lf = engine.analyze_text(lf, "test.txt", "txt");
  const auto r_bc = engine.analyze_text(bom_crlf, "test.txt", "txt");

  EXPECT(r_lf.document.text == r_bc.document.text, "BOM+CRLF normalizes to identical text as LF");
  EXPECT(r_lf.global_stats.word_count == r_bc.global_stats.word_count, "word counts identical");
  EXPECT(r_lf.findings.size() == r_bc.findings.size(), "finding counts identical");

  bool saw_bom = false;
  for (const auto& w : r_bc.document.warnings) {
    if (w.code == "UTF8_BOM_STRIPPED") saw_bom = true;
  }
  EXPECT(saw_bom, "UTF8_BOM_STRIPPED warning emitted");
}

void test_invalid_utf8_warning() {
  draftscope::Engine engine;
  const std::string bad = std::string("Hello ") + "\xFF\xFE" + " world hello.";
  const auto report = engine.analyze_text(bad);

  int invalid_count = 0;
  for (const auto& w : report.document.warnings) {
    if (w.code == "INVALID_UTF8") {
      ++invalid_count;
      EXPECT(w.span.has_value(), "INVALID_UTF8 warning carries span");
      if (w.span) verify_span_invariants(report.document, *w.span);
    }
  }
  EXPECT(invalid_count == 2, "two invalid bytes emit two INVALID_UTF8 warnings");
  EXPECT(report.document.text.find("world") != std::string::npos, "text after invalid bytes preserved");
}

void test_chapter_detection_and_overrides() {
  draftscope::Engine engine;
  // Auto-detect Markdown + fallback + manual override
  const std::string md = "# One\n\nFirst line.\n\n## Two\n\nSecond line.";
  const auto r_md = engine.analyze_text(md, "a.md", "md");
  EXPECT(r_md.document.chapters.size() == 2, "Markdown detects 2 chapters");
  EXPECT(r_md.document.paragraphs[0].is_heading, "first paragraph marked heading");
  EXPECT(r_md.global_stats.word_count == 4, "headings excluded from prose word count");

  const std::string roman = "I.\n\nOpening.\n\nII\n\nMiddle.";
  const auto r_rom = engine.analyze_text(roman);
  EXPECT(r_rom.document.chapters.size() == 2, "Roman numeral headings detected");

  const std::string plain = "Just a line.\n\nAnother line.";
  const auto r_plain = engine.analyze_text(plain);
  EXPECT(r_plain.document.chapters.size() == 1, "fallback single chapter");
  bool saw_no_ch = false;
  for (const auto& w : r_plain.document.warnings) {
    if (w.code == "NO_CHAPTER_HEADINGS") saw_no_ch = true;
  }
  EXPECT(saw_no_ch, "NO_CHAPTER_HEADINGS warning emitted");

  draftscope::AnalysisConfig override_cfg;
  override_cfg.manual_chapter_paragraph_indices = { 0, 1 };
  const auto r_ov = engine.analyze_text(plain, "p.txt", "txt", override_cfg);
  EXPECT(r_ov.document.chapters.size() == 2, "manual override creates 2 chapters");
}

void test_tokenizer_and_sentences() {
  draftscope::Engine engine;
  const std::string text =
    "Dr. Hale didn\xE2\x80\x99t blink\xE2\x80\x94" "a *well-known* habit. "
    "\xE2\x80\x9CStop!\xE2\x80\x9D she shouted. Next sentence.";
  const auto r = engine.analyze_text(text);
  const auto& doc = r.document;

  auto has_word = [&](const std::string& norm) {
    return std::any_of(doc.tokens.begin(), doc.tokens.end(), [&](const auto& t) {
      return t.kind == draftscope::TokenKind::Word && t.normalized == norm;
    });
  };
  EXPECT(has_word("didn't"), "curly apostrophe contraction preserved and normalized");
  EXPECT(has_word("well-known"), "hyphenated word preserved");
  EXPECT(has_word("blink"), "em-dash splits left word");
  EXPECT(has_word("a"), "em-dash splits right word");
  EXPECT(doc.sentences.size() == 3, "abbreviation + dialogue tag produce exactly 3 sentences");
}

void test_stats_and_repetition_overlap() {
  draftscope::Engine engine;
  const std::string text =
    "The cold wind rattled the lantern. Clara watched the cold wind cross the dark harbor lantern as wind howled.";
  const auto r = engine.analyze_text(text);

  EXPECT(r.global_stats.sentence_count == 2, "2 sentences");
  EXPECT(r.global_stats.word_count == 19, "19 words");
  EXPECT(std::abs(r.global_stats.sentence_length.mean - 9.5) < 1e-6, "mean sentence length = 9.5");

  bool has_cold_wind_phrase = false;
  bool has_cold_word = false;
  bool has_wind_word = false;
  bool has_lantern_word = false;
  for (const auto& c : r.repetition_clusters) {
    if (c.kind == "phrase_echo" && c.term == "the cold wind") has_cold_wind_phrase = true;
    if (c.kind == "word_echo" && c.term == "cold") has_cold_word = true;
    if (c.kind == "word_echo" && c.term == "wind") has_wind_word = true;
    if (c.kind == "word_echo" && c.term == "lantern") has_lantern_word = true;
  }

  bool has_overlap = false;
  for (size_t i = 0; i < r.findings.size(); ++i) {
    for (size_t j = i + 1; j < r.findings.size(); ++j) {
      const auto& a = r.findings[i].span;
      const auto& b = r.findings[j].span;
      if (a.utf16_start < b.utf16_end && b.utf16_start < a.utf16_end) {
        has_overlap = true;
      }
    }
  }
  EXPECT(has_cold_wind_phrase, "phrase_echo ('the cold wind') detected");
  EXPECT(!has_cold_word, "word_echo 'cold' suppressed because all occurrences are inside 'the cold wind'");
  EXPECT(has_wind_word, "word_echo 'wind' kept because of standalone 3rd occurrence");
  EXPECT(has_lantern_word, "word_echo 'lantern' detected");
  EXPECT(has_overlap, "word_echo ('wind') and phrase_echo ('the cold wind') overlap");

  // Exclusion removes 'lantern' word_echo cluster.
  draftscope::AnalysisConfig cfg;
  cfg.repetition.excluded_words = { "lantern" };
  const auto r_ex = engine.analyze_text(text, "<inline>", "inline", cfg);
  bool lantern_cluster = std::any_of(
    r_ex.repetition_clusters.begin(),
    r_ex.repetition_clusters.end(),
    [](const auto& c) { return c.kind == "word_echo" && c.term == "lantern"; });
  EXPECT(!lantern_cluster, "excluded word removed from word_echo clusters");
}

} // namespace

int main() {
  test_triple_offsets_unicode();
  test_bom_and_crlf_invariance();
  test_invalid_utf8_warning();
  test_chapter_detection_and_overrides();
  test_tokenizer_and_sentences();
  test_stats_and_repetition_overlap();

  if (g_failures > 0) {
    std::cerr << g_failures << " assertion(s) failed.\n";
    return 1;
  }
  std::cout << "All unit tests passed.\n";
  return 0;
}

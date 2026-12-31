#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "miniz.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "3rdparty/utf8.h"
#include "core/engine.h"

namespace {

  int g_failures = 0;

  void expect(bool cond, const std::string &msg, int line) {
    if (!cond) {
      std::cerr << "[FAIL] line " << line << ": " << msg << "\n";
      ++g_failures;
    }
  }

#define EXPECT(cond, msg) expect((cond), (msg), __LINE__)

  std::u16string to_utf16(std::string_view utf8_str) {
    std::u16string out;
    const char *it = utf8_str.data();
    const char *end = it + utf8_str.size();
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
    const char *it = utf8_str.data();
    const char *end = it + utf8_str.size();
    while (it < end) {
      utf8::unchecked::next(it);
      ++c;
    }
    return c;
  }

  void verify_span_invariants(const draftscope::Document &doc, const draftscope::TextSpan &s) {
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
    const auto &doc = report.document;

    EXPECT(doc.tokens.size() >= 6, "tokenized unicode passage");
    for (const auto &t : doc.tokens) verify_span_invariants(doc, t.span);
    for (const auto &s : doc.sentences) verify_span_invariants(doc, s.span);
    for (const auto &p : doc.paragraphs) verify_span_invariants(doc, p.span);
    for (const auto &c : doc.chapters) verify_span_invariants(doc, c.span);
    for (const auto &f : report.findings) verify_span_invariants(doc, f.span);

    // Check exact slice of the word after emoji ("then")
    auto it = std::find_if(doc.tokens.begin(), doc.tokens.end(), [](const auto &t) {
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
    for (const auto &w : r_bc.document.warnings) {
      if (w.code == "UTF8_BOM_STRIPPED") saw_bom = true;
    }
    EXPECT(saw_bom, "UTF8_BOM_STRIPPED warning emitted");
  }

  void test_invalid_utf8_warning() {
    draftscope::Engine engine;
    const std::string bad = std::string("Hello ") + "\xFF\xFE" + " world hello.";
    const auto report = engine.analyze_text(bad);

    int invalid_count = 0;
    for (const auto &w : report.document.warnings) {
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
    for (const auto &w : r_plain.document.warnings) {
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
    const auto &doc = r.document;

    auto has_word = [&](const std::string &norm) {
      return std::any_of(doc.tokens.begin(), doc.tokens.end(), [&](const auto &t) {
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
    for (const auto &c : r.repetition_clusters) {
      if (c.kind == "phrase_echo" && c.term == "the cold wind") has_cold_wind_phrase = true;
      if (c.kind == "word_echo" && c.term == "cold") has_cold_word = true;
      if (c.kind == "word_echo" && c.term == "wind") has_wind_word = true;
      if (c.kind == "word_echo" && c.term == "lantern") has_lantern_word = true;
    }

    bool has_overlap = false;
    for (size_t i = 0; i < r.findings.size(); ++i) {
      for (size_t j = i + 1; j < r.findings.size(); ++j) {
        const auto &a = r.findings[i].span;
        const auto &b = r.findings[j].span;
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
      [](const auto &c) { return c.kind == "word_echo" && c.term == "lantern"; });
    EXPECT(!lantern_cluster, "excluded word removed from word_echo clusters");
  }

  void test_dialogue_state_machine() {
    draftscope::Engine engine;
    const std::string text =
      "Chapter 1\n\n"
      "\xE2\x80\x9C" "Wait here,\xE2\x80\x9D Clara whispered softly. "
      "She stared at the friendly lantern.\n\n"
      "He replied only once, \xE2\x80\x9C" "I will return.\xE2\x80\x9D\n\n"
      "\xE2\x80\x9C" "First paragraph of speech keeps going.\n\n"
      "\xE2\x80\x9C" "Second paragraph finishes it.\xE2\x80\x9D\n\n"
      "\xE2\x80\x9C" "This quote never closes.\n\n"
      "Stray closing quote\xE2\x80\x9D right here.";

    const auto r = engine.analyze_text(text);
    EXPECT(r.dialogue.dialogue_span_count == 5, "5 quoted dialogue spans detected");
    EXPECT(r.dialogue.dialogue_word_count > 0, "dialogue word count > 0");
    EXPECT(r.dialogue.dialogue_word_percent > 0.0, "dialogue word percent > 0");

    bool saw_multi_cont = false;
    bool saw_unclosed = false;
    for (const auto &ds : r.dialogue.spans) {
      verify_span_invariants(r.document, ds.span);
      if (ds.multi_paragraph_continuation) saw_multi_cont = true;
      if (ds.uncertain) saw_unclosed = true;
    }
    EXPECT(saw_multi_cont, "multi-paragraph continuation detected");
    EXPECT(saw_unclosed, "unclosed quote marked uncertain");

    bool saw_whispered = false;
    bool saw_replied = false;
    for (const auto &v : r.dialogue.attribution_verbs) {
      if (v.verb == "whispered") saw_whispered = true;
      if (v.verb == "replied") saw_replied = true;
    }
    EXPECT(saw_whispered, "post-quote attribution verb 'whispered' detected");
    EXPECT(saw_replied, "pre-quote attribution verb 'replied' detected");

    bool saw_softly = false;
    bool saw_only_or_friendly = false;
    int uncertain_findings = 0;
    for (const auto &f : r.findings) {
      if (f.kind == "dialogue_adverb") {
        if (f.details.value("adverb", "") == "softly") saw_softly = true;
        const auto adv = f.details.value("adverb", "");
        if (adv == "only" || adv == "friendly") saw_only_or_friendly = true;
      }
      if (f.kind == "dialogue_uncertain") ++uncertain_findings;
    }
    EXPECT(saw_softly, "dialogue adverb 'softly' flagged");
    EXPECT(!saw_only_or_friendly, "non-adverb -ly words filtered out");
    EXPECT(uncertain_findings >= 2, "unclosed + stray closing quote findings emitted");

    // Single-quote mode test
    const std::string uk = "\xE2\x80\x98" "James\xE2\x80\x99" "s hat is gone,\xE2\x80\x99 she said. \xE2\x80\x98Truly.\xE2\x80\x99";
    const auto r_warn = engine.analyze_text(uk);
    bool saw_uk_warn = std::any_of(
      r_warn.document.warnings.begin(),
      r_warn.document.warnings.end(),
      [](const auto &w) { return w.code == "POSSIBLE_SINGLE_QUOTE_DIALOGUE"; });
    EXPECT(saw_uk_warn, "POSSIBLE_SINGLE_QUOTE_DIALOGUE warning emitted in double-quote mode");

    draftscope::AnalysisConfig uk_cfg;
    uk_cfg.dialogue.quote_style = draftscope::QuoteStyle::Single;
    const auto r_uk = engine.analyze_text(uk, "<uk>", "inline", uk_cfg);
    EXPECT(r_uk.dialogue.dialogue_span_count == 2, "single-quote mode detects 2 spans");
  }

  void test_syllables_and_readability() {
    EXPECT(draftscope::Engine::count_syllables("the") == 1, "the = 1");
    EXPECT(draftscope::Engine::count_syllables("fire") == 1, "fire = 1");
    EXPECT(draftscope::Engine::count_syllables("quiet") == 2, "quiet = 2");
    EXPECT(draftscope::Engine::count_syllables("table") == 2, "table = 2");
    EXPECT(draftscope::Engine::count_syllables("people") == 2, "people = 2");
    EXPECT(draftscope::Engine::count_syllables("every") == 2, "every = 2");
    EXPECT(draftscope::Engine::count_syllables("area") == 3, "area = 3");
    EXPECT(draftscope::Engine::count_syllables("dialogue") == 3, "dialogue = 3");
    EXPECT(draftscope::Engine::count_syllables("beautiful") == 3, "beautiful = 3");
    EXPECT(draftscope::Engine::count_syllables("rattled") == 2, "rattled = 2");
    EXPECT(draftscope::Engine::count_syllables("walked") == 1, "walked = 1");
    EXPECT(draftscope::Engine::count_syllables("waited") == 2, "waited = 2");
    EXPECT(draftscope::Engine::count_syllables("nation") == 2, "nation = 2");
    EXPECT(draftscope::Engine::count_syllables("well-known") == 2, "well-known = 2");

    draftscope::Engine engine;
    const auto empty_r = engine.analyze_text("");
    EXPECT(!empty_r.readability.global.valid, "empty doc readability invalid");

    // 2 sentences, 10 words, 10 syllables -> ASL = 5.0, ASW = 1.0
    // FRE = 206.835 - 5.075 - 84.6 = 117.16
    // FKGL = 1.95 + 11.8 - 15.59 = -1.84
    const auto simple_r = engine.analyze_text("The cat sat on the mat. The dog ran fast.");
    EXPECT(simple_r.readability.global.valid, "simple doc readability valid");
    EXPECT(simple_r.readability.global.word_count == 10, "10 words");
    EXPECT(simple_r.readability.global.sentence_count == 2, "2 sentences");
    EXPECT(simple_r.readability.global.syllable_count == 10, "10 syllables");
    EXPECT(std::abs(simple_r.readability.global.flesch_reading_ease - 117.16) < 0.01, "FRE matches formula");
    EXPECT(std::abs(simple_r.readability.global.flesch_kincaid_grade - (-1.84)) < 0.01, "FKGL matches formula");
  }

  void test_docx_ingestion() {
    namespace fs = std::filesystem;
    const fs::path tmp_docx = fs::temp_directory_path() / "draftscope_unit_test.docx";
    fs::remove(tmp_docx);

    const std::string doc_xml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
      "<w:body>"
      "<w:p><w:pPr><w:pStyle w:val=\"CustomH1\"/></w:pPr><w:r><w:t>Morning Light</w:t></w:r></w:p>"
      "<w:p><w:r><w:t>Hello</w:t></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>"
      "<w:ins><w:r><w:t>bright</w:t></w:r></w:ins>"
      "<w:del><w:r><w:delText>dark</w:delText></w:r></w:del>"
      "<w:r><w:t xml:space=\"preserve\"> world.</w:t></w:r></w:p>"
      "<w:tbl><w:tr><w:tc><w:p><w:r><w:t>Table note.</w:t></w:r></w:p></w:tc></w:tr></w:tbl>"
      "</w:body></w:document>";

    const std::string styles_xml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
      "<w:style w:type=\"paragraph\" w:styleId=\"CustomH1\"><w:name w:val=\"heading 1\"/></w:style>"
      "</w:styles>";

    const std::string footnotes_xml =
      "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
      "<w:footnotes xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
      "<w:footnote w:id=\"1\"><w:p><w:r><w:t>Note.</w:t></w:r></w:p></w:footnote>"
      "</w:footnotes>";

    mz_zip_archive zip{};
    const auto level = static_cast<mz_uint>(MZ_DEFAULT_COMPRESSION);
    const bool ok = mz_zip_writer_init_file(&zip, tmp_docx.string().c_str(), 0) &&
      mz_zip_writer_add_mem(&zip, "word/document.xml", doc_xml.data(), doc_xml.size(), level) &&
      mz_zip_writer_add_mem(&zip, "word/styles.xml", styles_xml.data(), styles_xml.size(), level) &&
      mz_zip_writer_add_mem(&zip, "word/footnotes.xml", footnotes_xml.data(), footnotes_xml.size(), level) &&
      mz_zip_writer_finalize_archive(&zip);
    mz_zip_writer_end(&zip);
    EXPECT(ok, "created temporary docx archive");

    draftscope::Engine engine;
    const auto r = engine.analyze_file(tmp_docx);
    fs::remove(tmp_docx);

    EXPECT(r.document.source_format == "docx", "source_format is docx");
    EXPECT(r.document.chapters.size() == 1, "1 chapter from custom Heading 1 style");
    EXPECT(r.document.chapters[0].title == "Morning Light", "chapter title from styles.xml heading");
    EXPECT(r.document.text.find("Hello bright world.") != std::string::npos, "whitespace run and w:ins preserved");
    EXPECT(r.document.text.find("dark") == std::string::npos, "w:del excluded");
    EXPECT(r.document.text.find("Table note.") != std::string::npos, "table paragraph extracted");

    bool saw_tc = false;
    bool saw_tbl = false;
    bool saw_fn = false;
    for (const auto &w : r.document.warnings) {
      if (w.code == "DOCX_TRACKED_CHANGES") saw_tc = true;
      if (w.code == "DOCX_TABLE_FLATTENED") saw_tbl = true;
      if (w.code == "DOCX_UNSUPPORTED_PARTS") saw_fn = true;
    }
    EXPECT(saw_tc, "DOCX_TRACKED_CHANGES warning emitted");
    EXPECT(saw_tbl, "DOCX_TABLE_FLATTENED warning emitted");
    EXPECT(saw_fn, "DOCX_UNSUPPORTED_PARTS warning emitted");

    for (const auto &t : r.document.tokens) verify_span_invariants(r.document, t.span);
  }

  void test_scene_breaks_and_no_zero_word_sentences() {
    draftscope::Engine engine;
    const std::string md =
      "## Prologue\n\n"
      "First prose sentence.\n\n"
      "---\n\n"
      "Second prose sentence.\n\n"
      "* * *\n\n"
      "Third prose sentence.\n\n"
      "___\n\n"
      "...\n";
    const auto r = engine.analyze_text(md, "scene.md", "md");

    int scene_breaks = 0;
    for (const auto &p : r.document.paragraphs) {
      if (p.is_scene_break) {
        ++scene_breaks;
        verify_span_invariants(r.document, p.span);
      }
    }
    EXPECT(scene_breaks == 4, "all 4 punctuation-only divider paragraphs marked is_scene_break");
    EXPECT(r.global_stats.paragraph_count == 3, "only 3 prose paragraphs counted");
    EXPECT(r.global_stats.sentence_count == 3, "only 3 prose sentences counted");
    EXPECT(r.global_stats.sentence_length.min >= 1, "min sentence length >= 1");
    EXPECT(r.global_stats.paragraph_length.min >= 1, "min paragraph length >= 1");
    for (const auto &s : r.document.sentences) {
      EXPECT(s.word_count >= 1, "every emitted sentence has >= 1 word");
    }
  }

} // namespace

int main() {
  test_triple_offsets_unicode();
  test_bom_and_crlf_invariance();
  test_invalid_utf8_warning();
  test_chapter_detection_and_overrides();
  test_tokenizer_and_sentences();
  test_stats_and_repetition_overlap();
  test_dialogue_state_machine();
  test_syllables_and_readability();
  test_docx_ingestion();
  test_scene_breaks_and_no_zero_word_sentences();

  if (g_failures > 0) {
    std::cerr << g_failures << " assertion(s) failed.\n";
    return 1;
  }
  std::cout << "All unit tests passed.\n";
  return 0;
}

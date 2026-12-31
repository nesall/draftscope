#include "internal.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <unordered_set>

#include "3rdparty/utf8.h"

namespace draftscope::core {

  namespace {

    struct ByteRange {
      uint32_t start = 0;
      uint32_t end = 0;
    };

    struct HeadingMatch {
      bool is_heading = false;
      std::string title;
    };

    bool is_roman_numeral(std::string_view s, bool allow_single_i) {
      if (s.empty() || s.size() > 7) return false;
      if (s == "I" && !allow_single_i) return false;
      for (char c : s) {
        if (c != 'I' && c != 'V' && c != 'X' && c != 'L' && c != 'C' && c != 'D' && c != 'M') {
          return false;
        }
      }
      return true;
    }

    bool is_digits(std::string_view s) {
      if (s.empty() || s.size() > 4) return false;
      for (char c : s) {
        if (c < '0' || c > '9') return false;
      }
      return true;
    }

    HeadingMatch match_chapter_heading(std::string_view raw) {
      const std::string trimmed = trim_horizontal(raw);
      if (trimmed.empty() || trimmed.size() > 120) return {};
      if (trimmed.find('\n') != std::string::npos) return {};

      // 1. Markdown ATX headings (# .. ###).
      size_t hashes = 0;
      while (hashes < trimmed.size() && trimmed[hashes] == '#') {
        ++hashes;
      }
      if (hashes >= 1 && hashes <= 3 && hashes < trimmed.size() && trimmed[hashes] == ' ') {
        std::string title = trim_horizontal(std::string_view(trimmed).substr(hashes + 1));
        // Strip optional trailing ATX hashes.
        while (!title.empty() && title.back() == '#') {
          title.pop_back();
        }
        title = trim_horizontal(title);
        if (!title.empty()) {
          return { true, title };
        }
      }

      // 2. Keyword headings: Chapter, Prologue, Epilogue, Interlude, Part.
      static constexpr std::array<std::string_view, 5> kKeywords = {
        "chapter", "prologue", "epilogue", "interlude", "part"
      };
      const std::string lower = normalize_word(trimmed);
      for (std::string_view kw : kKeywords) {
        if (lower.starts_with(kw)) {
          if (lower.size() == kw.size()) {
            return { true, trimmed };
          }
          const char next = lower[kw.size()];
          if (next == ' ' || next == '\t' || next == ':' || next == '-' || next == '.') {
            return { true, trimmed };
          }
          // Check UTF-8 em-dash (U+2014 = E2 80 94) or en-dash (U+2013 = E2 80 93).
          if (lower.size() >= kw.size() + 3 &&
            static_cast<unsigned char>(lower[kw.size()]) == 0xE2 &&
            static_cast<unsigned char>(lower[kw.size() + 1]) == 0x80 &&
            (static_cast<unsigned char>(lower[kw.size() + 2]) == 0x94 ||
              static_cast<unsigned char>(lower[kw.size() + 2]) == 0x93)) {
            return { true, trimmed };
          }
        }
      }

      // 3. Standalone numeral heading: "1", "12.", "I.", "II", "IV".
      std::string_view core = trimmed;
      bool had_dot = false;
      if (!core.empty() && core.back() == '.') {
        had_dot = true;
        core.remove_suffix(1);
      }
      if (is_digits(core) || is_roman_numeral(core, had_dot)) {
        return { true, trimmed };
      }

      return {};
    }

    ParagraphMode detect_effective_paragraph_mode(std::string_view text, ParagraphMode configured) {
      if (configured != ParagraphMode::Auto) return configured;

      // Detect blank line (\n followed by optional horizontal whitespace and another \n).
      size_t i = 0;
      while (i < text.size()) {
        if (text[i] == '\n') {
          size_t j = i + 1;
          while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) {
            ++j;
          }
          if (j < text.size() && text[j] == '\n') {
            return ParagraphMode::BlankLine;
          }
        }
        ++i;
      }
      return ParagraphMode::SingleNewline;
    }

    ByteRange trim_range(std::string_view text, uint32_t start, uint32_t end) {
      while (start < end && (text[start] == ' ' || text[start] == '\t' || text[start] == '\n')) {
        ++start;
      }
      while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\n')) {
        --end;
      }
      return { start, end };
    }

    std::vector<ByteRange> split_paragraphs(std::string_view text, ParagraphMode mode, bool peel_heading_lines) {
      std::vector<ByteRange> out;
      if (text.empty()) return out;

      const auto push_block = [&](uint32_t bs, uint32_t be) {
        ByteRange r = trim_range(text, bs, be);
        if (r.start >= r.end) return;

        // If a blank-line block starts with a chapter heading line followed by body lines,
        // peel the heading line off into its own paragraph (skipped for DOCX to preserve 1:1 indices).
        const std::string_view block = text.substr(r.start, r.end - r.start);
        const size_t first_nl = block.find('\n');
        if (peel_heading_lines && mode == ParagraphMode::BlankLine && first_nl != std::string_view::npos) {
          const std::string_view first_line = block.substr(0, first_nl);
          if (match_chapter_heading(first_line).is_heading) {
            ByteRange h = trim_range(text, r.start, r.start + static_cast<uint32_t>(first_nl));
            if (h.start < h.end) {
              out.push_back(h);
            }
            ByteRange rest = trim_range(text, r.start + static_cast<uint32_t>(first_nl + 1), r.end);
            if (rest.start < rest.end) {
              out.push_back(rest);
            }
            return;
          }
        }
        out.push_back(r);
        };

      if (mode == ParagraphMode::SingleNewline) {
        uint32_t start = 0;
        const uint32_t n = static_cast<uint32_t>(text.size());
        for (uint32_t i = 0; i < n; ++i) {
          if (text[i] == '\n') {
            push_block(start, i);
            start = i + 1;
          }
        }
        if (start < n) {
          push_block(start, n);
        }
        return out;
      }

      // BlankLine mode: split on \n[ \t]*\n runs.
      const uint32_t n = static_cast<uint32_t>(text.size());
      uint32_t block_start = 0;
      uint32_t i = 0;
      while (i < n) {
        if (text[i] == '\n') {
          uint32_t j = i + 1;
          while (j < n && (text[j] == ' ' || text[j] == '\t')) {
            ++j;
          }
          if (j < n && text[j] == '\n') {
            push_block(block_start, i);
            while (j < n) {
              if (text[j] == '\n' || text[j] == ' ' || text[j] == '\t') {
                ++j;
              } else {
                break;
              }
            }
            block_start = j;
            i = j;
            continue;
          }
        }
        ++i;
      }
      if (block_start < n) {
        push_block(block_start, n);
      }
      return out;
    }

    bool is_apostrophe(char32_t cp) {
      return cp == U'\'' || cp == 0x2019;
    }

    bool is_closing_quote_or_bracket(char32_t cp) {
      return cp == U'"' || cp == 0x201D || cp == U'\'' || cp == 0x2019 || cp == U')' || cp == U']';
    }

    bool is_ascii_punct_char(char32_t cp) {
      switch (cp) {
      case U'.': case U',': case U'!': case U'?': case U';': case U':':
      case U'"': case U'\'': case U'(': case U')': case U'[': case U']':
      case U'{': case U'}': case U'-': case U'/': case U'\\':
      case 0x2013: case 0x2014: case 0x2018: case 0x2019:
      case 0x201C: case 0x201D: case 0x2026:
        return true;
      default:
        return false;
      }
    }

    void tokenize_paragraph(const Document &doc,
      const OffsetIndex &offsets,
      uint32_t para_idx,
      uint32_t chapter_idx,
      bool is_heading,
      std::vector<Token> &out_tokens,
      uint32_t &next_word_index) {
      const Paragraph &para = doc.paragraphs[para_idx];
      const char *base = doc.text.data();
      const char *it = base + para.span.byte_start;
      const char *end = base + para.span.byte_end;

      const auto peek_cp = [&](const char *p, char32_t &out_cp, const char *&out_next) -> bool {
        if (p >= end) return false;
        out_next = p;
        out_cp = utf8::unchecked::next(out_next);
        return true;
        };

      while (it < end) {
        const char *tok_start = it;
        char32_t cp = 0;
        const char *next_it = it;
        peek_cp(it, cp, next_it);

        if (is_whitespace_codepoint(cp)) {
          it = next_it;
          continue;
        }

        Token tok;
        tok.id = static_cast<uint32_t>(out_tokens.size());
        tok.chapter_idx = chapter_idx;
        tok.paragraph_idx = para_idx;
        tok.word_index = UINT32_MAX;

        // Multi-char ellipsis "..."
        if (cp == U'.' && (end - it) >= 3 && it[1] == '.' && it[2] == '.') {
          it += 3;
          tok.kind = TokenKind::Punctuation;
        }
        // Double hyphen "--"
        else if (cp == U'-' && (end - it) >= 2 && it[1] == '-') {
          while (it < end && *it == '-') {
            ++it;
          }
          tok.kind = TokenKind::Punctuation;
        }
        // Em-dash / En-dash / Unicode ellipsis
        else if (cp == 0x2014 || cp == 0x2013 || cp == 0x2026) {
          it = next_it;
          tok.kind = TokenKind::Punctuation;
        }
        // Number token (starts with ASCII digit)
        else if (is_digit_codepoint(cp)) {
          const char *scan = next_it;
          bool all_numeric = true;
          while (scan < end) {
            char32_t c2 = 0;
            const char *after = scan;
            peek_cp(scan, c2, after);
            if (is_digit_codepoint(c2)) {
              scan = after;
            } else if ((c2 == U'.' || c2 == U',') && after < end && is_digit_codepoint(static_cast<char32_t>(static_cast<unsigned char>(*after)))) {
              scan = after;
            } else if (is_word_codepoint(c2)) {
              // Alphanumeric word like "2nd" or "40km"
              all_numeric = false;
              break;
            } else {
              break;
            }
          }
          if (all_numeric) {
            it = scan;
            tok.kind = TokenKind::Number;
          } else {
            // Parse as Word below
            scan = next_it;
            while (scan < end) {
              char32_t c2 = 0;
              const char *after = scan;
              peek_cp(scan, c2, after);
              if (is_word_codepoint(c2)) {
                scan = after;
              } else if (is_apostrophe(c2) || c2 == U'-') {
                char32_t c3 = 0;
                const char *after3 = after;
                if (peek_cp(after, c3, after3) && is_word_codepoint(c3)) {
                  scan = after3;
                } else {
                  break;
                }
              } else {
                break;
              }
            }
            it = scan;
            tok.kind = TokenKind::Word;
          }
        }
        // Word token
        else if (is_word_codepoint(cp)) {
          const char *scan = next_it;
          while (scan < end) {
            char32_t c2 = 0;
            const char *after = scan;
            peek_cp(scan, c2, after);
            if (is_word_codepoint(c2)) {
              scan = after;
            } else if (is_apostrophe(c2) || c2 == U'-') {
              char32_t c3 = 0;
              const char *after3 = after;
              if (peek_cp(after, c3, after3) && is_word_codepoint(c3)) {
                scan = after3;
              } else {
                break;
              }
            } else {
              break;
            }
          }
          it = scan;
          tok.kind = TokenKind::Word;
        }
        // Punctuation or Symbol
        else {
          it = next_it;
          tok.kind = is_ascii_punct_char(cp) ? TokenKind::Punctuation : TokenKind::Symbol;
        }

        const uint32_t bs = static_cast<uint32_t>(tok_start - base);
        const uint32_t be = static_cast<uint32_t>(it - base);
        tok.span = offsets.make_span(bs, be);
        if (tok.kind == TokenKind::Word) {
          tok.normalized = normalize_word(std::string_view(doc.text).substr(bs, be - bs));
          if (!is_heading) {
            tok.word_index = next_word_index++;
          }
        }
        out_tokens.push_back(std::move(tok));
      }
    }

    bool is_abbreviation_before_dot(const std::string &doc_text,
      const std::vector<Token> &tokens,
      uint32_t dot_idx,
      uint32_t para_tok_start) {
      if (dot_idx <= para_tok_start) return false;
      const Token &prev = tokens[dot_idx - 1];
      if (prev.kind != TokenKind::Word) return false;

      static constexpr std::array<std::string_view, 14> kAbbreviations = {
        "mr", "mrs", "ms", "dr", "prof", "sr", "jr", "st", "vs", "etc", "e.g", "i.e", "a.m", "p.m"
      };
      for (std::string_view ab : kAbbreviations) {
        if (prev.normalized == ab) return true;
      }

      // Single uppercase letter initial, e.g. "J. K. Rowling"
      const std::string_view raw_prev = std::string_view(doc_text).substr(
        prev.span.byte_start, prev.span.byte_end - prev.span.byte_start);
      if (utf8_codepoint_length(raw_prev) == 1) {
        const char *it = raw_prev.data();
        const char32_t cp = utf8::unchecked::next(it);
        if (is_uppercase_letter(cp)) return true;
      }

      // Check dotted abbreviations like "e.g." / "i.e." where token before '.' is "g" preceded by "." and "e".
      if (dot_idx >= para_tok_start + 3) {
        const Token &prev_dot = tokens[dot_idx - 2];
        const Token &prev_prev = tokens[dot_idx - 3];
        const std::string_view pd_txt = std::string_view(doc_text).substr(
          prev_dot.span.byte_start, prev_dot.span.byte_end - prev_dot.span.byte_start);
        if (pd_txt == "." && prev_prev.kind == TokenKind::Word) {
          if ((prev_prev.normalized == "e" && prev.normalized == "g") ||
            (prev_prev.normalized == "i" && prev.normalized == "e") ||
            (prev_prev.normalized == "a" && prev.normalized == "m") ||
            (prev_prev.normalized == "p" && prev.normalized == "m")) {
            return true;
          }
        }
      }

      return false;
    }

    std::string_view token_text(const std::string &doc_text, const Token &tok) {
      return std::string_view(doc_text).substr(tok.span.byte_start, tok.span.byte_end - tok.span.byte_start);
    }

    bool token_is_closing_quote_or_bracket(const std::string &doc_text, const Token &tok) {
      const std::string_view sv = token_text(doc_text, tok);
      if (sv.empty()) return false;
      const char *it = sv.data();
      const char *end = it + sv.size();
      const char32_t cp = utf8::unchecked::next(it);
      return it == end && is_closing_quote_or_bracket(cp);
    }

    bool token_is_sentence_terminator(const std::string &doc_text, const Token &tok) {
      if (tok.kind != TokenKind::Punctuation) return false;
      const std::string_view sv = token_text(doc_text, tok);
      return sv == "." || sv == "!" || sv == "?" || sv == "\xE2\x80\xA6" || sv == "...";
    }

    bool starts_with_lowercase(const std::string &doc_text, const Token &tok) {
      if (tok.kind != TokenKind::Word) return false;
      const std::string_view sv = token_text(doc_text, tok);
      if (sv.empty()) return false;
      const char *it = sv.data();
      const char32_t cp = utf8::unchecked::next(it);
      return is_lowercase_letter(cp);
    }

    bool is_scene_break_tokens(const std::vector<Token> &tokens, uint32_t tok_start, uint32_t tok_end) {
      if (tok_start >= tok_end) return false;
      for (uint32_t k = tok_start; k < tok_end; ++k) {
        if (tokens[k].kind == TokenKind::Word || tokens[k].kind == TokenKind::Number) {
          return false;
        }
      }
      return true;
    }

  } // namespace

  OffsetIndex build_structure(Document &doc,
    const AnalysisConfig &config,
    const std::vector<uint32_t> &heading_paragraph_hints) {
    OffsetIndex offsets(doc.text);
    if (doc.text.empty()) {
      return offsets;
    }

    const bool is_docx = (doc.source_format == "docx");
    const ParagraphMode eff_mode = (is_docx && config.paragraph_mode == ParagraphMode::Auto)
      ? ParagraphMode::BlankLine
      : detect_effective_paragraph_mode(doc.text, config.paragraph_mode);
    const auto para_ranges = split_paragraphs(doc.text, eff_mode, !is_docx);
    if (para_ranges.empty()) {
      return offsets;
    }

    doc.paragraphs.reserve(para_ranges.size());
    for (uint32_t i = 0; i < static_cast<uint32_t>(para_ranges.size()); ++i) {
      Paragraph p;
      p.id = i;
      p.span = offsets.make_span(para_ranges[i].start, para_ranges[i].end);
      doc.paragraphs.push_back(p);
    }

    // Build chapter boundaries (manual overrides take precedence over auto-detection).
    const bool use_manual = !config.manual_chapter_paragraph_indices.empty();
    std::unordered_set<uint32_t> manual_starts;
    if (use_manual) {
      for (uint32_t idx : config.manual_chapter_paragraph_indices) {
        if (idx < doc.paragraphs.size()) {
          manual_starts.insert(idx);
        }
      }
    }

    std::unordered_set<uint32_t> hint_set(heading_paragraph_hints.begin(), heading_paragraph_hints.end());
    bool any_auto_heading = false;
    std::vector<HeadingMatch> heading_matches(doc.paragraphs.size());
    for (uint32_t i = 0; i < static_cast<uint32_t>(doc.paragraphs.size()); ++i) {
      const auto &p = doc.paragraphs[i];
      const std::string_view p_text = std::string_view(doc.text).substr(
        p.span.byte_start, p.span.byte_end - p.span.byte_start);
      heading_matches[i] = match_chapter_heading(p_text);
      if (!heading_matches[i].is_heading && hint_set.contains(i)) {
        heading_matches[i] = HeadingMatch{ true, trim_horizontal(p_text) };
      }
      if (!use_manual && heading_matches[i].is_heading) {
        any_auto_heading = true;
      }
    }

    if (use_manual && !manual_starts.empty()) {
      uint32_t ch_num = 1;
      if (manual_starts.find(0) == manual_starts.end()) {
        Chapter ch;
        ch.id = 0;
        ch.title = "Front Matter";
        ch.auto_detected = false;
        ch.paragraph_start = 0;
        doc.chapters.push_back(std::move(ch));
      }
      for (uint32_t i = 0; i < static_cast<uint32_t>(doc.paragraphs.size()); ++i) {
        if (manual_starts.find(i) != manual_starts.end()) {
          Chapter ch;
          ch.id = static_cast<uint32_t>(doc.chapters.size());
          ch.auto_detected = false;
          ch.paragraph_start = i;
          if (heading_matches[i].is_heading) {
            ch.title = heading_matches[i].title;
            doc.paragraphs[i].is_heading = true;
          } else {
            ch.title = "Chapter " + std::to_string(ch_num);
          }
          ++ch_num;
          doc.chapters.push_back(std::move(ch));
        }
      }
    } else if (any_auto_heading) {
      for (uint32_t i = 0; i < static_cast<uint32_t>(doc.paragraphs.size()); ++i) {
        if (heading_matches[i].is_heading) {
          if (i > 0 && doc.chapters.empty()) {
            Chapter front;
            front.id = 0;
            front.title = "Front Matter";
            front.auto_detected = false;
            front.paragraph_start = 0;
            doc.chapters.push_back(std::move(front));
          }
          Chapter ch;
          ch.id = static_cast<uint32_t>(doc.chapters.size());
          ch.title = heading_matches[i].title;
          ch.auto_detected = true;
          ch.paragraph_start = i;
          doc.paragraphs[i].is_heading = true;
          doc.chapters.push_back(std::move(ch));
        }
      }
    } else {
      Chapter single;
      single.id = 0;
      single.title = "Full Manuscript";
      single.auto_detected = false;
      single.paragraph_start = 0;
      single.paragraph_end = static_cast<uint32_t>(doc.paragraphs.size());
      doc.chapters.push_back(std::move(single));
      doc.warnings.push_back(Warning{
        "NO_CHAPTER_HEADINGS",
        "No chapter headings detected; treating manuscript as a single chapter.",
        std::nullopt,
        });
    }

    // Finalize paragraph_end and chapter_idx on each paragraph.
    for (size_t c = 0; c < doc.chapters.size(); ++c) {
      const uint32_t p_start = doc.chapters[c].paragraph_start;
      const uint32_t p_end = (c + 1 < doc.chapters.size())
        ? doc.chapters[c + 1].paragraph_start
        : static_cast<uint32_t>(doc.paragraphs.size());
      doc.chapters[c].paragraph_end = p_end;
      doc.chapters[c].sentence_start = 0;
      doc.chapters[c].sentence_end = 0;
      for (uint32_t p = p_start; p < p_end; ++p) {
        doc.paragraphs[p].chapter_idx = static_cast<uint32_t>(c);
      }
      if (p_start < p_end) {
        doc.chapters[c].span = offsets.make_span(
          doc.paragraphs[p_start].span.byte_start,
          doc.paragraphs[p_end - 1].span.byte_end);
      }
    }

    // Tokenize and split sentences per paragraph.
    uint32_t next_word_index = 0;
    for (uint32_t c = 0; c < static_cast<uint32_t>(doc.chapters.size()); ++c) {
      Chapter &ch = doc.chapters[c];
      ch.sentence_start = static_cast<uint32_t>(doc.sentences.size());
      uint32_t ch_words = 0;

      for (uint32_t p = ch.paragraph_start; p < ch.paragraph_end; ++p) {
        const uint32_t tok_start = static_cast<uint32_t>(doc.tokens.size());
        const bool is_heading = doc.paragraphs[p].is_heading;

        tokenize_paragraph(doc, offsets, p, c, is_heading, doc.tokens, next_word_index);
        const uint32_t tok_end = static_cast<uint32_t>(doc.tokens.size());

        doc.paragraphs[p].sentence_start = static_cast<uint32_t>(doc.sentences.size());

        if (is_heading || tok_start == tok_end) {
          doc.paragraphs[p].sentence_end = doc.paragraphs[p].sentence_start;
          continue;
        }

        if (is_scene_break_tokens(doc.tokens, tok_start, tok_end)) {
          doc.paragraphs[p].is_scene_break = true;
          doc.paragraphs[p].sentence_end = doc.paragraphs[p].sentence_start;
          continue;
        }

        uint32_t para_words = 0;
        uint32_t sent_tok_start = tok_start;
        uint32_t i = tok_start;

        const auto emit_sentence = [&](uint32_t s_start, uint32_t s_end) {
          if (s_start >= s_end) return;
          uint32_t s_words = 0;
          for (uint32_t k = s_start; k < s_end; ++k) {
            if (doc.tokens[k].kind == TokenKind::Word) {
              ++s_words;
            }
          }
          if (s_words == 0) return;
          const uint32_t s_id = static_cast<uint32_t>(doc.sentences.size());
          for (uint32_t k = s_start; k < s_end; ++k) {
            doc.tokens[k].sentence_idx = s_id;
          }
          Sentence sent;
          sent.id = s_id;
          sent.chapter_idx = c;
          sent.paragraph_idx = p;
          sent.token_start = s_start;
          sent.token_end = s_end;
          sent.word_count = s_words;
          sent.span = offsets.make_span(
            doc.tokens[s_start].span.byte_start,
            doc.tokens[s_end - 1].span.byte_end);
          doc.sentences.push_back(sent);
          para_words += s_words;
          };

        while (i < tok_end) {
          if (token_is_sentence_terminator(doc.text, doc.tokens[i])) {
            const std::string_view term = token_text(doc.text, doc.tokens[i]);
            if (term == "." && is_abbreviation_before_dot(doc.text, doc.tokens, i, tok_start)) {
              ++i;
              continue;
            }

            uint32_t end_excl = i + 1;
            bool had_closing_quote = false;
            while (end_excl < tok_end && token_is_closing_quote_or_bracket(doc.text, doc.tokens[end_excl])) {
              had_closing_quote = true;
              ++end_excl;
            }

            // Fiction dialogue tag rule: "Stop!" she shouted. stays one sentence.
            if ((term == "!" || term == "?") && had_closing_quote && end_excl < tok_end &&
              starts_with_lowercase(doc.text, doc.tokens[end_excl])) {
              i = end_excl;
              continue;
            }

            emit_sentence(sent_tok_start, end_excl);
            sent_tok_start = end_excl;
            i = end_excl;
            continue;
          }
          ++i;
        }

        if (sent_tok_start < tok_end) {
          emit_sentence(sent_tok_start, tok_end);
        }

        doc.paragraphs[p].sentence_end = static_cast<uint32_t>(doc.sentences.size());
        doc.paragraphs[p].word_count = para_words;
        ch_words += para_words;
      }

      ch.sentence_end = static_cast<uint32_t>(doc.sentences.size());
      ch.word_count = ch_words;
    }

    return offsets;
  }

} // namespace draftscope::core

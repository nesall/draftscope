#include "internal.h"

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "3rdparty/utf8.h"
#include "core/engine.h"

namespace draftscope::core {

  IngestedDocument ingest_text(std::string_view raw_text,
    std::string_view source_name,
    std::string_view source_format) {
    Document doc;
    doc.source_name = std::string(source_name);
    doc.source_format = std::string(source_format);

    size_t pos = 0;
    // Strip leading UTF-8 BOM if present.
    if (raw_text.size() >= 3 &&
      static_cast<unsigned char>(raw_text[0]) == 0xEF &&
      static_cast<unsigned char>(raw_text[1]) == 0xBB &&
      static_cast<unsigned char>(raw_text[2]) == 0xBF) {
      pos = 3;
      doc.warnings.push_back(Warning{
        "UTF8_BOM_STRIPPED",
        "Stripped leading UTF-8 BOM from input.",
        std::nullopt,
        });
    }

    // First normalize line endings (\r\n and \r -> \n) into a temp buffer.
    std::string line_norm;
    line_norm.reserve(raw_text.size() - pos);
    for (size_t i = pos; i < raw_text.size(); ++i) {
      const char c = raw_text[i];
      if (c == '\r') {
        line_norm.push_back('\n');
        if (i + 1 < raw_text.size() && raw_text[i + 1] == '\n') {
          ++i;
        }
      } else {
        line_norm.push_back(c);
      }
    }

    // Validate UTF-8 and replace invalid byte sequences with U+FFFD (never drop text).
    std::string clean;
    clean.reserve(line_norm.size());
    std::vector<uint32_t> invalid_byte_positions;

    const char *it = line_norm.data();
    const char *end = it + line_norm.size();
    while (it < end) {
      const char *prev = it;
      try {
        const char32_t cp = utf8::next(it, end);
        utf8::unchecked::append(cp, std::back_inserter(clean));
      } catch (const utf8::exception &) {
        invalid_byte_positions.push_back(static_cast<uint32_t>(clean.size()));
        // UTF-8 encoding of U+FFFD replacement character.
        clean.append("\xEF\xBF\xBD", 3);
        it = prev + 1;
      }
    }

    doc.text = std::move(clean);

    if (!invalid_byte_positions.empty()) {
      const OffsetIndex idx(doc.text);
      for (uint32_t byte_pos : invalid_byte_positions) {
        doc.warnings.push_back(Warning{
          "INVALID_UTF8",
          "Replaced invalid UTF-8 byte sequence with U+FFFD.",
          idx.make_span(byte_pos, byte_pos + 3),
          });
      }
    }

    bool has_non_ws = false;
    for (unsigned char ch : doc.text) {
      if (ch != ' ' && ch != '\t' && ch != '\n' && ch != '\f' && ch != '\v') {
        has_non_ws = true;
        break;
      }
    }
    if (!has_non_ws) {
      doc.warnings.push_back(Warning{
        "EMPTY_DOCUMENT",
        "Document contains no prose text.",
        std::nullopt,
        });
    }

    return IngestedDocument{ std::move(doc),{} };
  }

  IngestedDocument ingest_file(const std::filesystem::path &path) {
    std::string ext = normalize_word(Engine::utf8_from_path(path.extension()));
    if (ext == ".docx") {
      return ingest_docx(path);
    }
    if (ext == ".doc" || ext == ".pdf" || ext == ".odt" || ext == ".rtf") {
      throw std::runtime_error(
        "Unsupported format '" + ext +
        "'. DraftScope supports .txt, .md, and .docx files.");
    }

    std::ifstream in(path, std::ios::binary);
    if (!in) {
      throw std::runtime_error("Failed to open file: " + Engine::utf8_from_path(path));
    }

    std::ostringstream ss;
    ss << in.rdbuf();
    const std::string raw = ss.str();

    std::string format = "txt";
    if (ext == ".md" || ext == ".markdown") {
      format = "md";
    }

    return ingest_text(raw, Engine::utf8_from_path(path.filename()), format);
  }

} // namespace draftscope::core

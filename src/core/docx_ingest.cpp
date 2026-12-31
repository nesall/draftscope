#include "internal.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "miniz.h"
#include "pugixml.hpp"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include "core/engine.h"

namespace draftscope::core {

  namespace {

    struct ZipGuard {
      mz_zip_archive *zip = nullptr;
      bool initialized = false;
      ~ZipGuard() {
        if (initialized && zip) {
          mz_zip_reader_end(zip);
        }
      }
    };

    std::string_view local_name(const char *qname) {
      if (!qname) return {};
      std::string_view sv(qname);
      const size_t colon = sv.find(':');
      return colon == std::string_view::npos ? sv : sv.substr(colon + 1);
    }

    pugi::xml_attribute find_attr_local(const pugi::xml_node &node, std::string_view target) {
      for (const pugi::xml_attribute &attr : node.attributes()) {
        if (local_name(attr.name()) == target) {
          return attr;
        }
      }
      return pugi::xml_attribute{};
    }

    pugi::xml_node find_child_local(const pugi::xml_node &node, std::string_view target) {
      for (const pugi::xml_node &child : node.children()) {
        if (child.type() == pugi::node_element && local_name(child.name()) == target) {
          return child;
        }
      }
      return pugi::xml_node{};
    }

    std::optional<std::string> extract_zip_entry(mz_zip_archive &zip, const char *entry_name) {
      const int idx = mz_zip_reader_locate_file(&zip, entry_name, nullptr, 0);
      if (idx < 0) {
        return std::nullopt;
      }
      size_t uncomp_size = 0;
      void *raw = mz_zip_reader_extract_to_heap(&zip, static_cast<mz_uint>(idx), &uncomp_size, 0);
      if (!raw) {
        return std::nullopt;
      }
      std::string out(static_cast<const char *>(raw), uncomp_size);
      mz_free(raw);
      return out;
    }

    bool is_heading_style_name(std::string_view raw_name) {
      const std::string lower = normalize_word(trim_horizontal(raw_name));
      return lower == "heading 1" || lower == "heading 2" || lower == "heading 3" ||
        lower == "heading1" || lower == "heading2" || lower == "heading3" ||
        lower == "title";
    }

    std::unordered_set<std::string> parse_heading_style_ids(const std::optional<std::string> &styles_xml) {
      std::unordered_set<std::string> ids;
      if (!styles_xml || styles_xml->empty()) {
        return ids;
      }
      pugi::xml_document doc;
      if (!doc.load_buffer(styles_xml->data(), styles_xml->size(), pugi::parse_default | pugi::parse_ws_pcdata)) {
        return ids;
      }
      const pugi::xml_node root = doc.document_element();
      if (!root) return ids;

      for (const pugi::xml_node &child : root.children()) {
        if (child.type() != pugi::node_element || local_name(child.name()) != "style") continue;
        const pugi::xml_attribute style_id_attr = find_attr_local(child, "styleId");
        const pugi::xml_node name_node = find_child_local(child, "name");
        const pugi::xml_attribute name_val = name_node ? find_attr_local(name_node, "val") : pugi::xml_attribute{};

        const std::string_view style_id = style_id_attr ? std::string_view(style_id_attr.value()) : std::string_view{};
        const std::string_view style_name = name_val ? std::string_view(name_val.value()) : std::string_view{};

        if ((!style_id.empty() && is_heading_style_name(style_id)) ||
          (!style_name.empty() && is_heading_style_name(style_name))) {
          if (!style_id.empty()) {
            ids.insert(normalize_word(style_id));
          }
        }
      }
      return ids;
    }

    bool xml_has_user_entries(const std::string &xml_bytes, std::string_view item_tag, bool filter_note_type) {
      pugi::xml_document doc;
      if (!doc.load_buffer(xml_bytes.data(), xml_bytes.size(), pugi::parse_default | pugi::parse_ws_pcdata)) {
        return false;
      }
      const pugi::xml_node root = doc.document_element();
      if (!root) return false;
      for (const pugi::xml_node &child : root.children()) {
        if (child.type() != pugi::node_element || local_name(child.name()) != item_tag) continue;
        if (filter_note_type) {
          const pugi::xml_attribute type_attr = find_attr_local(child, "type");
          if (type_attr) {
            const std::string_view tv(type_attr.value());
            if (tv == "separator" || tv == "continuationSeparator" || tv == "continuationNotice") {
              continue;
            }
          }
        }
        return true;
      }
      return false;
    }

    std::string trim_para_whitespace(std::string_view s) {
      size_t b = 0;
      size_t e = s.size();
      while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\n' || s[b] == '\r')) ++b;
      while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\n' || s[e - 1] == '\r')) --e;
      return std::string(s.substr(b, e - b));
    }

    struct ExtractContext {
      const std::unordered_set<std::string> &heading_style_ids;
      std::vector<std::string> paragraphs;
      std::vector<uint32_t> heading_hints;
      bool saw_tracked_changes = false;
      bool saw_table = false;
      bool saw_non_text = false;
    };

    void flush_paragraph(ExtractContext &ctx, std::string &current, bool is_heading) {
      std::string trimmed = trim_para_whitespace(current);
      current.clear();
      if (trimmed.empty()) return;
      const uint32_t idx = static_cast<uint32_t>(ctx.paragraphs.size());
      ctx.paragraphs.push_back(std::move(trimmed));
      if (is_heading) {
        ctx.heading_hints.push_back(idx);
      }
    }

    bool paragraph_is_heading(const pugi::xml_node &p_node,
      const std::unordered_set<std::string> &heading_style_ids) {
      const pugi::xml_node ppr = find_child_local(p_node, "pPr");
      if (!ppr) return false;
      const pugi::xml_node pstyle = find_child_local(ppr, "pStyle");
      if (!pstyle) return false;
      const pugi::xml_attribute val = find_attr_local(pstyle, "val");
      if (!val) return false;
      const std::string_view sv(val.value());
      if (is_heading_style_name(sv)) return true;
      return heading_style_ids.contains(normalize_word(sv));
    }

    void extract_run_children(const pugi::xml_node &r_node,
      ExtractContext &ctx,
      std::string &current,
      bool is_heading) {
      for (const pugi::xml_node &child : r_node.children()) {
        if (child.type() != pugi::node_element) continue;
        const std::string_view tag = local_name(child.name());
        if (tag == "t") {
          current.append(child.text().get());
        } else if (tag == "tab") {
          current.push_back('\t');
        } else if (tag == "br" || tag == "cr") {
          const pugi::xml_attribute br_type = find_attr_local(child, "type");
          if (br_type && std::string_view(br_type.value()) == "page") {
            flush_paragraph(ctx, current, is_heading);
          } else {
            current.push_back('\n');
          }
        } else if (tag == "noBreakHyphen") {
          current.push_back('-');
        } else if (tag == "softHyphen") {
          // Omit soft hyphen from prose text.
        } else if (tag == "drawing" || tag == "pict" || tag == "object" || tag == "sym") {
          ctx.saw_non_text = true;
        }
      }
    }

    void extract_inline_children(const pugi::xml_node &parent,
      ExtractContext &ctx,
      std::string &current,
      bool is_heading) {
      for (const pugi::xml_node &child : parent.children()) {
        if (child.type() != pugi::node_element) continue;
        const std::string_view tag = local_name(child.name());
        if (tag == "r") {
          extract_run_children(child, ctx, current, is_heading);
        } else if (tag == "hyperlink" || tag == "smartTag" || tag == "sdtContent" || tag == "moveTo") {
          extract_inline_children(child, ctx, current, is_heading);
        } else if (tag == "sdt") {
          const pugi::xml_node content = find_child_local(child, "sdtContent");
          if (content) {
            extract_inline_children(content, ctx, current, is_heading);
          }
        } else if (tag == "ins") {
          ctx.saw_tracked_changes = true;
          extract_inline_children(child, ctx, current, is_heading);
        } else if (tag == "del" || tag == "moveFrom") {
          ctx.saw_tracked_changes = true;
          // Skip deleted tracked-change text so current draft prose is analyzed.
        }
      }
    }

    void extract_block_children(const pugi::xml_node &container, ExtractContext &ctx) {
      for (const pugi::xml_node &child : container.children()) {
        if (child.type() != pugi::node_element) continue;
        const std::string_view tag = local_name(child.name());
        if (tag == "p") {
          const bool is_heading = paragraph_is_heading(child, ctx.heading_style_ids);
          std::string current;
          extract_inline_children(child, ctx, current, is_heading);
          flush_paragraph(ctx, current, is_heading);
        } else if (tag == "tbl") {
          ctx.saw_table = true;
          for (const pugi::xml_node &row : child.children()) {
            if (row.type() != pugi::node_element || local_name(row.name()) != "tr") continue;
            for (const pugi::xml_node &cell : row.children()) {
              if (cell.type() != pugi::node_element || local_name(cell.name()) != "tc") continue;
              extract_block_children(cell, ctx);
            }
          }
        } else if (tag == "sdt") {
          const pugi::xml_node content = find_child_local(child, "sdtContent");
          if (content) {
            extract_block_children(content, ctx);
          }
        }
      }
    }

  } // namespace

  IngestedDocument ingest_docx(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
      throw std::runtime_error("Failed to open DOCX file: " + Engine::utf8_from_path(path));
    }
    const std::streamsize file_size = in.tellg();
    if (file_size <= 0) {
      throw std::runtime_error("DOCX file is empty: " + Engine::utf8_from_path(path));
    }
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(static_cast<size_t>(file_size));
    if (!in.read(reinterpret_cast<char *>(buffer.data()), file_size)) {
      throw std::runtime_error("Failed to read DOCX file: " + Engine::utf8_from_path(path));
    }

    mz_zip_archive zip{};
    ZipGuard guard{ &zip, false };
    if (!mz_zip_reader_init_mem(&zip, buffer.data(), buffer.size(), 0)) {
      throw std::runtime_error("Invalid DOCX archive (failed to open ZIP container): " + Engine::utf8_from_path(path));
    }
    guard.initialized = true;

    const auto doc_xml = extract_zip_entry(zip, "word/document.xml");
    if (!doc_xml) {
      throw std::runtime_error("Invalid DOCX archive: missing word/document.xml");
    }

    const auto styles_xml = extract_zip_entry(zip, "word/styles.xml");
    const auto heading_style_ids = parse_heading_style_ids(styles_xml);

    // Check optional non-body parts to warn transparently if they contain entries.
    std::vector<std::string> excluded_parts;
    if (const auto fn = extract_zip_entry(zip, "word/footnotes.xml")) {
      if (xml_has_user_entries(*fn, "footnote", true)) excluded_parts.emplace_back("footnotes");
    }
    if (const auto en = extract_zip_entry(zip, "word/endnotes.xml")) {
      if (xml_has_user_entries(*en, "endnote", true)) excluded_parts.emplace_back("endnotes");
    }
    if (const auto cm = extract_zip_entry(zip, "word/comments.xml")) {
      if (xml_has_user_entries(*cm, "comment", false)) excluded_parts.emplace_back("comments");
    }

    pugi::xml_document xml_doc;
    const pugi::xml_parse_result parse_res = xml_doc.load_buffer(
      doc_xml->data(), doc_xml->size(), pugi::parse_default | pugi::parse_ws_pcdata);
    if (!parse_res) {
      throw std::runtime_error(std::string("Failed to parse word/document.xml: ") + parse_res.description());
    }

    const pugi::xml_node root = xml_doc.document_element();
    const pugi::xml_node body = root ? find_child_local(root, "body") : pugi::xml_node{};
    if (!body) {
      throw std::runtime_error("Invalid DOCX archive: word/document.xml missing w:body element");
    }

    ExtractContext ctx{ heading_style_ids,{},{}, false, false, false };
    extract_block_children(body, ctx);

    std::string joined;
    for (size_t i = 0; i < ctx.paragraphs.size(); ++i) {
      if (i > 0) joined.append("\n\n");
      joined.append(ctx.paragraphs[i]);
    }

    IngestedDocument result = ingest_text(joined, Engine::utf8_from_path(path.filename()), "docx");
    result.heading_paragraph_hints = std::move(ctx.heading_hints);

    if (ctx.saw_tracked_changes) {
      result.doc.warnings.push_back(Warning{
        "DOCX_TRACKED_CHANGES",
        "DOCX contains tracked changes; inserted text was included and deleted text was excluded.",
        std::nullopt,
        });
    }
    if (ctx.saw_table) {
      result.doc.warnings.push_back(Warning{
        "DOCX_TABLE_FLATTENED",
        "DOCX contains table(s); cell paragraphs were extracted in reading order.",
        std::nullopt,
        });
    }
    if (ctx.saw_non_text) {
      result.doc.warnings.push_back(Warning{
        "DOCX_NON_TEXT_ELEMENTS",
        "DOCX contains embedded non-text elements (drawings, images, or symbols) that were skipped.",
        std::nullopt,
        });
    }
    if (!excluded_parts.empty()) {
      std::string parts_list;
      for (size_t i = 0; i < excluded_parts.size(); ++i) {
        if (i > 0) parts_list.append(", ");
        parts_list.append(excluded_parts[i]);
      }
      result.doc.warnings.push_back(Warning{
        "DOCX_UNSUPPORTED_PARTS",
        "DOCX contains " + parts_list + " which are excluded from main body prose analysis.",
        std::nullopt,
        });
    }

    return result;
  }

} // namespace draftscope::core
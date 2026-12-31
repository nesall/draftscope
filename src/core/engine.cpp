#include "core/engine.h"

#include <algorithm>
#include <string>

#include "internal.h"
#include "stopwords.h"
#include "utf8_utils.h"

#ifndef DRAFTSCOPE_VERSION
#define DRAFTSCOPE_VERSION "0.1.0"
#endif

namespace draftscope {

  namespace {

    using nlohmann::json;

    const char *paragraph_mode_to_string(ParagraphMode mode) {
      switch (mode) {
      case ParagraphMode::Auto: return "auto";
      case ParagraphMode::BlankLine: return "blank_line";
      case ParagraphMode::SingleNewline: return "single_newline";
      }
      return "auto";
    }

    ParagraphMode paragraph_mode_from_string(std::string_view s) {
      if (s == "blank_line") return ParagraphMode::BlankLine;
      if (s == "single_newline") return ParagraphMode::SingleNewline;
      return ParagraphMode::Auto;
    }

    const char *token_kind_to_string(TokenKind kind) {
      switch (kind) {
      case TokenKind::Word: return "word";
      case TokenKind::Number: return "number";
      case TokenKind::Punctuation: return "punctuation";
      case TokenKind::Symbol: return "symbol";
      }
      return "symbol";
    }

    json span_to_json(const TextSpan &s) {
      return {
        { "byte_start", s.byte_start },
        { "byte_end", s.byte_end },
        { "char_start", s.char_start },
        { "char_end", s.char_end },
        { "utf16_start", s.utf16_start },
        { "utf16_end", s.utf16_end },
      };
    }

    json config_to_json(const AnalysisConfig &cfg) {
      std::vector<std::string> sorted_excluded;
      sorted_excluded.reserve(cfg.repetition.excluded_words.size());
      for (const auto &w : cfg.repetition.excluded_words) {
        const std::string norm = core::normalize_word(w);
        if (!norm.empty()) sorted_excluded.push_back(norm);
      }
      std::sort(sorted_excluded.begin(), sorted_excluded.end());
      sorted_excluded.erase(std::unique(sorted_excluded.begin(), sorted_excluded.end()), sorted_excluded.end());

      return {
        { "paragraph_mode", paragraph_mode_to_string(cfg.paragraph_mode) },
        { "filter_stop_words_in_top_words", cfg.filter_stop_words_in_top_words },
        { "top_words_limit", cfg.top_words_limit },
        { "include_tokens", cfg.include_tokens },
        { "manual_chapter_paragraph_indices", cfg.manual_chapter_paragraph_indices },
        { "repetition",{
            { "enabled", cfg.repetition.enabled },
            { "proximity_window_words", cfg.repetition.proximity_window_words },
            { "min_word_length", cfg.repetition.min_word_length },
            { "ignore_stop_words", cfg.repetition.ignore_stop_words },
            { "detect_phrases", cfg.repetition.detect_phrases },
            { "phrase_min_n", cfg.repetition.phrase_min_n },
            { "phrase_max_n", cfg.repetition.phrase_max_n },
            { "phrase_window_words", cfg.repetition.phrase_window_words },
            { "excluded_words", sorted_excluded },
          }
        },
      };
    }

    json distribution_to_json(const LengthDistribution &d) {
      return {
        { "count", d.count },
        { "min", d.min },
        { "max", d.max },
        { "mean", core::round_dp(d.mean) },
        { "median", core::round_dp(d.median) },
        { "stddev", core::round_dp(d.stddev) },
        { "p10", core::round_dp(d.p10) },
        { "p25", core::round_dp(d.p25) },
        { "p75", core::round_dp(d.p75) },
        { "p90", core::round_dp(d.p90) },
        { "outlier_threshold_high", core::round_dp(d.outlier_threshold_high) },
        { "outlier_indices", d.outlier_indices },
      };
    }

    std::string compute_rules_hash(const AnalysisConfig &config) {
      json hash_input = {
        { "schema_version", kSchemaVersion },
        { "stopwords_version", core::stopwords_version() },
        { "repetition_analyzer_version", "repetition-v2" },
        { "config", config_to_json(config) },
      };
      return core::sha256_hex(hash_input.dump());
    }

    AnalysisReport run_pipeline(Document doc, const AnalysisConfig &config) {
      AnalysisReport report;
      report.meta.engine_version = DRAFTSCOPE_VERSION;
      report.meta.schema_version = kSchemaVersion;
      report.meta.rules_hash = compute_rules_hash(config);
      report.meta.lexicon_version = "none";
      report.meta.config = config;

      const core::OffsetIndex offsets = core::build_structure(doc, config);
      core::compute_stats(doc, offsets, config, report.global_stats, report.chapter_stats, report.top_words);
      core::analyze_repetition(doc, offsets, config, report.findings, report.repetition_clusters);

      // Populate per-chapter finding counts and normalized rates.
      for (const Finding &f : report.findings) {
        if (f.chapter_idx < report.chapter_stats.size()) {
          ++report.chapter_stats[f.chapter_idx].finding_count;
        }
      }
      for (ChapterStats &cs : report.chapter_stats) {
        if (cs.word_count > 0) {
          cs.findings_per_1000_words = core::round_dp(
            static_cast<double>(cs.finding_count) * 1000.0 / static_cast<double>(cs.word_count));
        }
      }

      report.document = std::move(doc);
      return report;
    }

  } // namespace

  AnalysisReport Engine::analyze_text(std::string_view raw_text,
    std::string_view source_name,
    std::string_view source_format,
    const AnalysisConfig &config) const {
    return run_pipeline(core::ingest_text(raw_text, source_name, source_format), config);
  }

  AnalysisReport Engine::analyze_file(const std::filesystem::path &path,
    const AnalysisConfig &config) const {
    return run_pipeline(core::ingest_file(path), config);
  }

  std::filesystem::path Engine::path_from_utf8(std::string_view utf8_path) {
    std::u8string u8(utf8_path.size(), u8'\0');
    for (size_t i = 0; i < utf8_path.size(); ++i) {
      u8[i] = static_cast<char8_t>(static_cast<unsigned char>(utf8_path[i]));
    }
    return std::filesystem::path(u8);
  }

  std::string Engine::utf8_from_path(const std::filesystem::path &path) {
    const std::u8string u8 = path.u8string();
    std::string out;
    out.resize(u8.size());
    for (size_t i = 0; i < u8.size(); ++i) {
      out[i] = static_cast<char>(u8[i]);
    }
    return out;
  }

  nlohmann::json Engine::to_json(const AnalysisReport &report) {
    json warnings_json = json::array();
    for (const auto &w : report.document.warnings) {
      json wj = {
        { "code", w.code },
        { "message", w.message },
        { "span", w.span ? span_to_json(*w.span) : json(nullptr) },
      };
      warnings_json.push_back(std::move(wj));
    }

    json chapters_json = json::array();
    for (const auto &ch : report.document.chapters) {
      chapters_json.push_back({
        { "id", ch.id },
        { "title", ch.title },
        { "auto_detected", ch.auto_detected },
        { "span", span_to_json(ch.span) },
        { "paragraph_start", ch.paragraph_start },
        { "paragraph_end", ch.paragraph_end },
        { "sentence_start", ch.sentence_start },
        { "sentence_end", ch.sentence_end },
        { "word_count", ch.word_count },
        });
    }

    json paragraphs_json = json::array();
    for (const auto &p : report.document.paragraphs) {
      paragraphs_json.push_back({
        { "id", p.id },
        { "span", span_to_json(p.span) },
        { "chapter_idx", p.chapter_idx },
        { "sentence_start", p.sentence_start },
        { "sentence_end", p.sentence_end },
        { "word_count", p.word_count },
        { "is_heading", p.is_heading },
        });
    }

    json sentences_json = json::array();
    for (const auto &s : report.document.sentences) {
      sentences_json.push_back({
        { "id", s.id },
        { "span", span_to_json(s.span) },
        { "chapter_idx", s.chapter_idx },
        { "paragraph_idx", s.paragraph_idx },
        { "token_start", s.token_start },
        { "token_end", s.token_end },
        { "word_count", s.word_count },
        });
    }

    json doc_json = {
      { "source_name", report.document.source_name },
      { "source_format", report.document.source_format },
      { "text", report.document.text },
      { "chapters", std::move(chapters_json) },
      { "paragraphs", std::move(paragraphs_json) },
      { "sentences", std::move(sentences_json) },
      { "warnings", std::move(warnings_json) },
    };

    if (report.meta.config.include_tokens) {
      json tokens_json = json::array();
      for (const auto &t : report.document.tokens) {
        tokens_json.push_back({
          { "id", t.id },
          { "span", span_to_json(t.span) },
          { "kind", token_kind_to_string(t.kind) },
          { "normalized", t.normalized },
          { "chapter_idx", t.chapter_idx },
          { "paragraph_idx", t.paragraph_idx },
          { "sentence_idx", t.sentence_idx },
          { "word_index", t.word_index == UINT32_MAX ? json(nullptr) : json(t.word_index) },
          });
      }
      doc_json["tokens"] = std::move(tokens_json);
    }

    json chapter_stats_json = json::array();
    for (const auto &cs : report.chapter_stats) {
      chapter_stats_json.push_back({
        { "chapter_id", cs.chapter_id },
        { "title", cs.title },
        { "word_count", cs.word_count },
        { "sentence_count", cs.sentence_count },
        { "paragraph_count", cs.paragraph_count },
        { "mean_sentence_length", core::round_dp(cs.mean_sentence_length) },
        { "median_sentence_length", core::round_dp(cs.median_sentence_length) },
        { "finding_count", cs.finding_count },
        { "findings_per_1000_words", core::round_dp(cs.findings_per_1000_words) },
        });
    }

    json top_words_json = json::array();
    for (const auto &wf : report.top_words) {
      top_words_json.push_back({
        { "word", wf.word },
        { "count", wf.count },
        { "per_1000_words", core::round_dp(wf.per_1000_words) },
        });
    }

    json findings_json = json::array();
    for (const auto &f : report.findings) {
      findings_json.push_back({
        { "id", f.id },
        { "analyzer", f.analyzer },
        { "kind", f.kind },
        { "severity", f.severity },
        { "uncertain", f.uncertain },
        { "label", f.label },
        { "explanation", f.explanation },
        { "chapter_idx", f.chapter_idx },
        { "paragraph_idx", f.paragraph_idx },
        { "sentence_idx", f.sentence_idx },
        { "span", span_to_json(f.span) },
        { "cluster_id", f.cluster_id },
        { "details", f.details },
        });
    }

    json clusters_json = json::array();
    for (const auto &c : report.repetition_clusters) {
      clusters_json.push_back({
        { "cluster_id", c.cluster_id },
        { "kind", c.kind },
        { "term", c.term },
        { "occurrence_count", c.occurrence_count },
        { "global_count", c.global_count },
        { "min_distance_words", c.min_distance_words },
        { "finding_ids", c.finding_ids },
        });
    }

    const auto &gs = report.global_stats;
    return {
      { "schema_version", report.meta.schema_version },
      { "meta",{
          { "engine_version", report.meta.engine_version },
          { "schema_version", report.meta.schema_version },
          { "rules_hash", report.meta.rules_hash },
          { "lexicon_version", report.meta.lexicon_version },
          { "config", config_to_json(report.meta.config) },
        }
      },
      { "document", std::move(doc_json) },
      { "stats",{
          { "global",{
              { "word_count", gs.word_count },
              { "unique_word_count", gs.unique_word_count },
              { "sentence_count", gs.sentence_count },
              { "paragraph_count", gs.paragraph_count },
              { "chapter_count", gs.chapter_count },
              { "char_count", gs.char_count },
              { "byte_count", gs.byte_count },
              { "sentence_length", distribution_to_json(gs.sentence_length) },
              { "paragraph_length", distribution_to_json(gs.paragraph_length) },
            }
          },
          { "chapters", std::move(chapter_stats_json) },
          { "top_words", std::move(top_words_json) },
        }
      },
      { "findings", std::move(findings_json) },
      { "repetition_clusters", std::move(clusters_json) },
    };
  }

  AnalysisConfig Engine::config_from_json(const nlohmann::json &j) {
    AnalysisConfig cfg;
    if (!j.is_object()) return cfg;

    if (j.contains("paragraph_mode") && j["paragraph_mode"].is_string()) {
      cfg.paragraph_mode = paragraph_mode_from_string(j["paragraph_mode"].get<std::string>());
    }
    if (j.contains("filter_stop_words_in_top_words") && j["filter_stop_words_in_top_words"].is_boolean()) {
      cfg.filter_stop_words_in_top_words = j["filter_stop_words_in_top_words"].get<bool>();
    }
    if (j.contains("top_words_limit") && j["top_words_limit"].is_number_unsigned()) {
      cfg.top_words_limit = j["top_words_limit"].get<uint32_t>();
    }
    if (j.contains("include_tokens") && j["include_tokens"].is_boolean()) {
      cfg.include_tokens = j["include_tokens"].get<bool>();
    }
    if (j.contains("manual_chapter_paragraph_indices") && j["manual_chapter_paragraph_indices"].is_array()) {
      for (const auto &item : j["manual_chapter_paragraph_indices"]) {
        if (item.is_number_unsigned()) {
          cfg.manual_chapter_paragraph_indices.push_back(item.get<uint32_t>());
        }
      }
    }
    if (j.contains("repetition") && j["repetition"].is_object()) {
      const auto &r = j["repetition"];
      if (r.contains("enabled") && r["enabled"].is_boolean()) {
        cfg.repetition.enabled = r["enabled"].get<bool>();
      }
      if (r.contains("proximity_window_words") && r["proximity_window_words"].is_number_unsigned()) {
        cfg.repetition.proximity_window_words = r["proximity_window_words"].get<uint32_t>();
      }
      if (r.contains("min_word_length") && r["min_word_length"].is_number_unsigned()) {
        cfg.repetition.min_word_length = r["min_word_length"].get<uint32_t>();
      }
      if (r.contains("ignore_stop_words") && r["ignore_stop_words"].is_boolean()) {
        cfg.repetition.ignore_stop_words = r["ignore_stop_words"].get<bool>();
      }
      if (r.contains("detect_phrases") && r["detect_phrases"].is_boolean()) {
        cfg.repetition.detect_phrases = r["detect_phrases"].get<bool>();
      }
      if (r.contains("phrase_min_n") && r["phrase_min_n"].is_number_unsigned()) {
        cfg.repetition.phrase_min_n = r["phrase_min_n"].get<uint32_t>();
      }
      if (r.contains("phrase_max_n") && r["phrase_max_n"].is_number_unsigned()) {
        cfg.repetition.phrase_max_n = r["phrase_max_n"].get<uint32_t>();
      }
      if (r.contains("phrase_window_words") && r["phrase_window_words"].is_number_unsigned()) {
        cfg.repetition.phrase_window_words = r["phrase_window_words"].get<uint32_t>();
      }
      if (r.contains("excluded_words") && r["excluded_words"].is_array()) {
        for (const auto &item : r["excluded_words"]) {
          if (item.is_string()) {
            cfg.repetition.excluded_words.push_back(item.get<std::string>());
          }
        }
      }
    }
    return cfg;
  }

} // namespace draftscope

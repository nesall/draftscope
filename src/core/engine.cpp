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

    const char *quote_style_to_string(QuoteStyle qs) {
      switch (qs) {
      case QuoteStyle::Double: return "double";
      case QuoteStyle::Single: return "single";
      }
      return "double";
    }

    QuoteStyle quote_style_from_string(std::string_view s) {
      if (s == "single") return QuoteStyle::Single;
      return QuoteStyle::Double;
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
        { "dialogue",{
            { "enabled", cfg.dialogue.enabled },
            { "quote_style", quote_style_to_string(cfg.dialogue.quote_style) },
            { "rolling_window_words", cfg.dialogue.rolling_window_words },
            { "rolling_step_words", cfg.dialogue.rolling_step_words },
            { "detect_attribution_adverbs", cfg.dialogue.detect_attribution_adverbs },
          }
        },
        { "readability",{
            { "enabled", cfg.readability.enabled },
          }
        },
      };
    }

    json readability_metrics_to_json(const ReadabilityMetrics &m) {
      return {
        { "valid", m.valid },
        { "word_count", m.word_count },
        { "sentence_count", m.sentence_count },
        { "syllable_count", m.syllable_count },
        { "avg_sentence_length", core::round_dp(m.avg_sentence_length) },
        { "avg_syllables_per_word", core::round_dp(m.avg_syllables_per_word) },
        { "flesch_reading_ease", core::round_dp(m.flesch_reading_ease) },
        { "flesch_kincaid_grade", core::round_dp(m.flesch_kincaid_grade) },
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
        { "structure_version", "structure-v2" },
        { "stopwords_version", core::stopwords_version() },
        { "repetition_analyzer_version", "repetition-v2" },
        { "dialogue_analyzer_version", "dialogue-v1" },
        { "readability_version", "readability-v1" },
        { "syllables_version", "syllables-en-v1" },
        { "config", config_to_json(config) },
      };
      return core::sha256_hex(hash_input.dump());
    }

    AnalysisReport run_pipeline(core::IngestedDocument ingested, const AnalysisConfig &config) {
      Document &doc = ingested.doc;
      AnalysisReport report;
      report.meta.engine_version = DRAFTSCOPE_VERSION;
      report.meta.schema_version = kSchemaVersion;
      report.meta.rules_hash = compute_rules_hash(config);
      report.meta.lexicon_version = "none";
      report.meta.config = config;

      const core::OffsetIndex offsets = core::build_structure(doc, config, ingested.heading_paragraph_hints);
      core::compute_stats(doc, offsets, config, report.global_stats, report.chapter_stats, report.top_words);
      core::analyze_repetition(doc, offsets, config, report.findings, report.repetition_clusters);

      std::vector<core::DialogueChapterStats> chapter_dialogue;
      core::analyze_dialogue(doc, offsets, config, report.dialogue, chapter_dialogue, report.findings);
      core::analyze_readability(doc, config, report.readability);

      // Keep merged findings deterministically ordered across analyzers.
      std::sort(report.findings.begin(), report.findings.end(), [](const Finding &a, const Finding &b) {
        if (a.span.byte_start != b.span.byte_start) return a.span.byte_start < b.span.byte_start;
        if (a.span.byte_end != b.span.byte_end) return a.span.byte_end < b.span.byte_end;
        if (a.analyzer != b.analyzer) return a.analyzer < b.analyzer;
        if (a.kind != b.kind) return a.kind < b.kind;
        return a.id < b.id;
        });

      // Populate per-chapter finding counts, dialogue stats, and readability scores.
      for (const Finding &f : report.findings) {
        if (f.chapter_idx < report.chapter_stats.size()) {
          ++report.chapter_stats[f.chapter_idx].finding_count;
        }
      }
      for (size_t c = 0; c < report.chapter_stats.size(); ++c) {
        ChapterStats &cs = report.chapter_stats[c];
        if (cs.word_count > 0) {
          cs.findings_per_1000_words = core::round_dp(
            static_cast<double>(cs.finding_count) * 1000.0 / static_cast<double>(cs.word_count));
        }
        if (c < chapter_dialogue.size()) {
          cs.dialogue_word_count = chapter_dialogue[c].dialogue_word_count;
          cs.dialogue_word_percent = chapter_dialogue[c].dialogue_word_percent;
        }
        if (c < report.readability.chapters.size() && report.readability.chapters[c].metrics.valid) {
          cs.flesch_reading_ease = report.readability.chapters[c].metrics.flesch_reading_ease;
          cs.flesch_kincaid_grade = report.readability.chapters[c].metrics.flesch_kincaid_grade;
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

  uint32_t Engine::count_syllables(std::string_view word) {
    return core::count_syllables_word(word);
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
        { "is_scene_break", p.is_scene_break },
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
        { "dialogue_word_count", cs.dialogue_word_count },
        { "dialogue_word_percent", core::round_dp(cs.dialogue_word_percent) },
        { "flesch_reading_ease", core::round_dp(cs.flesch_reading_ease) },
        { "flesch_kincaid_grade", core::round_dp(cs.flesch_kincaid_grade) },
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

    json dlg_spans_json = json::array();
    for (const auto &ds : report.dialogue.spans) {
      dlg_spans_json.push_back({
        { "id", ds.id },
        { "chapter_idx", ds.chapter_idx },
        { "paragraph_idx", ds.paragraph_idx },
        { "span", span_to_json(ds.span) },
        { "word_count", ds.word_count },
        { "multi_paragraph_continuation", ds.multi_paragraph_continuation },
        { "uncertain", ds.uncertain },
        { "attribution_verb", ds.attribution_verb.empty() ? json(nullptr) : json(ds.attribution_verb) },
        { "attribution_span", ds.attribution_span ? span_to_json(*ds.attribution_span) : json(nullptr) },
        { "adverb", ds.adverb.empty() ? json(nullptr) : json(ds.adverb) },
        { "adverb_span", ds.adverb_span ? span_to_json(*ds.adverb_span) : json(nullptr) },
        });
    }

    json dlg_verbs_json = json::array();
    for (const auto &vc : report.dialogue.attribution_verbs) {
      dlg_verbs_json.push_back({
        { "verb", vc.verb },
        { "count", vc.count },
        { "per_1000_dialogue_words", core::round_dp(vc.per_1000_dialogue_words) },
        });
    }

    json dlg_windows_json = json::array();
    for (const auto &dw : report.dialogue.rolling_windows) {
      dlg_windows_json.push_back({
        { "window_index", dw.window_index },
        { "start_word_idx", dw.start_word_idx },
        { "end_word_idx", dw.end_word_idx },
        { "chapter_idx", dw.chapter_idx },
        { "span", span_to_json(dw.span) },
        { "dialogue_word_count", dw.dialogue_word_count },
        { "total_word_count", dw.total_word_count },
        { "dialogue_percent", core::round_dp(dw.dialogue_percent) },
        });
    }

    json readability_chapters_json = json::array();
    for (const auto &cr : report.readability.chapters) {
      readability_chapters_json.push_back({
        { "chapter_id", cr.chapter_id },
        { "title", cr.title },
        { "metrics", readability_metrics_to_json(cr.metrics) },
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
          { "readability",{
              { "global", readability_metrics_to_json(report.readability.global) },
              { "chapters", std::move(readability_chapters_json) },
              { "disclaimer", report.readability.disclaimer },
            }
          },
        }
      },
      { "dialogue",{
          { "dialogue_span_count", report.dialogue.dialogue_span_count },
          { "uncertain_span_count", report.dialogue.uncertain_span_count },
          { "dialogue_word_count", report.dialogue.dialogue_word_count },
          { "narrative_word_count", report.dialogue.narrative_word_count },
          { "dialogue_word_percent", core::round_dp(report.dialogue.dialogue_word_percent) },
          { "dialogue_adverb_count", report.dialogue.dialogue_adverb_count },
          { "attribution_verbs", std::move(dlg_verbs_json) },
          { "rolling_windows", std::move(dlg_windows_json) },
          { "spans", std::move(dlg_spans_json) },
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
    if (j.contains("dialogue") && j["dialogue"].is_object()) {
      const auto &d = j["dialogue"];
      if (d.contains("enabled") && d["enabled"].is_boolean()) {
        cfg.dialogue.enabled = d["enabled"].get<bool>();
      }
      if (d.contains("quote_style") && d["quote_style"].is_string()) {
        cfg.dialogue.quote_style = quote_style_from_string(d["quote_style"].get<std::string>());
      }
      if (d.contains("rolling_window_words") && d["rolling_window_words"].is_number_unsigned()) {
        cfg.dialogue.rolling_window_words = d["rolling_window_words"].get<uint32_t>();
      }
      if (d.contains("rolling_step_words") && d["rolling_step_words"].is_number_unsigned()) {
        cfg.dialogue.rolling_step_words = d["rolling_step_words"].get<uint32_t>();
      }
      if (d.contains("detect_attribution_adverbs") && d["detect_attribution_adverbs"].is_boolean()) {
        cfg.dialogue.detect_attribution_adverbs = d["detect_attribution_adverbs"].get<bool>();
      }
    }
    if (j.contains("readability") && j["readability"].is_object()) {
      const auto &rd = j["readability"];
      if (rd.contains("enabled") && rd["enabled"].is_boolean()) {
        cfg.readability.enabled = rd["enabled"].get<bool>();
      }
    }
    return cfg;
  }

} // namespace draftscope

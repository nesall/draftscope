#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "3rdparty/CLI11.hpp"
#include "core/engine.h"
#include "core/types.h"

#ifndef DRAFTSCOPE_VERSION
#define DRAFTSCOPE_VERSION "0.1.0"
#endif

int main(int argc, char *argv[]) {
  CLI::App app{ "DraftScope — local-first, deterministic manuscript analytics" };
  app.require_subcommand(1);

  auto *ver_cmd = app.add_subcommand("version", "Print engine and schema version");
  ver_cmd->callback([]() {
    std::cout << "DraftScope " << DRAFTSCOPE_VERSION
      << " (schema " << draftscope::kSchemaVersion << ")\n";
    });

  std::string input_path;
  std::string output_path;
  bool pretty = false;
  bool no_phrases = false;
  bool no_dialogue = false;
  bool single_quotes = false;
  bool no_readability = false;
  bool include_tokens = false;
  uint32_t window_words = 50;
  uint32_t min_word_len = 4;
  std::vector<std::string> excluded_words;

  auto *analyze_cmd = app.add_subcommand("analyze", "Analyze a manuscript file (or '-' for stdin)");
  analyze_cmd->add_option("input", input_path, "Input .txt, .md, or .docx file path, or '-' for stdin")->required();
  analyze_cmd->add_option("-o,--output", output_path, "Write JSON report to output file instead of stdout");
  analyze_cmd->add_flag("--pretty", pretty, "Pretty-print JSON with 2-space indentation");
  analyze_cmd->add_option("--window", window_words, "Close-proximity word echo window (words)")->default_val(50);
  analyze_cmd->add_option("--min-word-len", min_word_len, "Minimum word length for word echo detection")->default_val(4);
  analyze_cmd->add_flag("--no-phrases", no_phrases, "Disable phrase echo detection");
  analyze_cmd->add_flag("--no-dialogue", no_dialogue, "Disable dialogue analysis");
  analyze_cmd->add_flag("--single-quotes", single_quotes, "Use single quotes for dialogue detection (UK convention)");
  analyze_cmd->add_flag("--no-readability", no_readability, "Disable readability metrics");
  analyze_cmd->add_option("--exclude", excluded_words, "Exclude word from repetition detection (repeatable)");
  analyze_cmd->add_flag("--include-tokens", include_tokens, "Include token array in JSON output");

  CLI11_PARSE(app, argc, argv);

  if (analyze_cmd->parsed()) {
    try {
      draftscope::AnalysisConfig cfg;
      cfg.include_tokens = include_tokens;
      cfg.repetition.proximity_window_words = window_words;
      cfg.repetition.min_word_length = min_word_len;
      cfg.repetition.detect_phrases = !no_phrases;
      cfg.repetition.excluded_words = excluded_words;
      cfg.dialogue.enabled = !no_dialogue;
      cfg.dialogue.quote_style = single_quotes
        ? draftscope::QuoteStyle::Single
        : draftscope::QuoteStyle::Double;
      cfg.readability.enabled = !no_readability;

      draftscope::Engine engine;
      draftscope::AnalysisReport report;
      if (input_path == "-") {
#ifdef _WIN32
        _setmode(_fileno(stdin), _O_BINARY);
#endif
        std::ostringstream ss;
        ss << std::cin.rdbuf();
        report = engine.analyze_text(ss.str(), "<stdin>", "inline", cfg);
      } else {
        report = engine.analyze_file(draftscope::Engine::path_from_utf8(input_path), cfg);
      }

      const auto j = draftscope::Engine::to_json(report);
      std::string out = pretty ? j.dump(2) : j.dump();
      out.push_back('\n');

      if (!output_path.empty()) {
        const auto out_p = draftscope::Engine::path_from_utf8(output_path);
        if (out_p.has_parent_path()) {
          std::filesystem::create_directories(out_p.parent_path());
        }
        std::ofstream ofs(out_p, std::ios::binary | std::ios::trunc);
        if (!ofs) {
          std::cerr << "Error: failed to open output file: " << output_path << '\n';
          return 1;
        }
        ofs.write(out.data(), static_cast<std::streamsize>(out.size()));
      } else {
#ifdef _WIN32
        _setmode(_fileno(stdout), _O_BINARY);
#endif
        std::cout.write(out.data(), static_cast<std::streamsize>(out.size()));
      }
    } catch (const std::exception &e) {
      std::cerr << "Error: " << e.what() << '\n';
      return 1;
    }
  }

  return 0;
}

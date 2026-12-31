#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "3rdparty/subprocess.h"

namespace fs = std::filesystem;

namespace {

  std::string read_binary(const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) {
      throw std::runtime_error("Cannot open file: " + p.string());
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
  }

  void write_binary(const fs::path &p, const std::string &data) {
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    if (!out) {
      throw std::runtime_error("Cannot write file: " + p.string());
    }
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
  }

  int run_cli_analyze(const std::string &cli_exe,
    const fs::path &input_file,
    const fs::path &output_file) {
    const std::string in_s = input_file.string();
    const std::string out_s = output_file.string();
    const char *cmd[] = {
      cli_exe.c_str(),
      "analyze",
      in_s.c_str(),
      "--pretty",
      "-o",
      out_s.c_str(),
      nullptr
    };

    subprocess_s proc{};
    if (subprocess_create(cmd, subprocess_option_inherit_environment, &proc) != 0) {
      std::cerr << "[FAIL] Failed to launch CLI: " << cli_exe << "\n";
      return -1;
    }
    int exit_code = -1;
    subprocess_join(&proc, &exit_code);
    subprocess_destroy(&proc);
    return exit_code;
  }

} // namespace

int main(int argc, char *argv[]) {
  if (argc < 3) {
    std::cerr << "Usage: draftscope_golden_tests <draftscope_cli> <tests_dir>\n";
    return 2;
  }

  const std::string cli_exe = argv[1];
  const fs::path tests_dir = argv[2];
  const fs::path fixtures_dir = tests_dir / "fixtures";
  const fs::path golden_dir = tests_dir / "golden";
  const fs::path temp_dir = fs::temp_directory_path() / "draftscope_golden_test";
  fs::create_directories(temp_dir);

  const std::array<std::string, 4> fixtures = {
    "01_plain_prose.txt",
    "02_markdown_chapters.md",
    "03_unicode_edge_cases.txt",
    "04_sample_manuscript.docx",
  };

  int failures = 0;
  for (const auto &name : fixtures) {
    const fs::path input_path = fixtures_dir / name;
    const fs::path golden_path = golden_dir / (name + ".golden.json");
    const fs::path actual_path = temp_dir / (name + ".actual.json");

    if (!fs::exists(golden_path)) {
      std::cerr << "[FAIL] Missing golden file: " << golden_path << "\n";
      ++failures;
      continue;
    }

    const int rc = run_cli_analyze(cli_exe, input_path, actual_path);
    if (rc != 0) {
      std::cerr << "[FAIL] CLI exited with " << rc << " on " << name << "\n";
      ++failures;
      continue;
    }

    const std::string expected = read_binary(golden_path);
    const std::string actual = read_binary(actual_path);
    if (expected != actual) {
      std::cerr << "[FAIL] Golden mismatch for " << name
        << " (expected " << expected.size() << " bytes, got " << actual.size() << " bytes)\n";
      ++failures;
    } else {
      std::cout << "[PASS] " << name << " (" << actual.size() << " bytes identical)\n";
    }
  }

  // CRLF invariance check using a temp copy with the same filename.
  {
    const fs::path crlf_dir = temp_dir / "crlf";
    fs::create_directories(crlf_dir);
    const fs::path orig = fixtures_dir / "01_plain_prose.txt";
    const fs::path crlf_copy = crlf_dir / "01_plain_prose.txt";
    const fs::path crlf_out = temp_dir / "01_plain_prose.crlf.json";
    const fs::path golden_path = golden_dir / "01_plain_prose.txt.golden.json";

    const std::string raw = read_binary(orig);
    std::string crlf;
    crlf.reserve(raw.size() + 64);
    for (size_t i = 0; i < raw.size(); ++i) {
      if (raw[i] == '\n' && (i == 0 || raw[i - 1] != '\r')) {
        crlf.push_back('\r');
      }
      crlf.push_back(raw[i]);
    }
    write_binary(crlf_copy, crlf);

    const int rc = run_cli_analyze(cli_exe, crlf_copy, crlf_out);
    if (rc != 0) {
      std::cerr << "[FAIL] CLI exited with " << rc << " on CRLF copy\n";
      ++failures;
    } else if (read_binary(golden_path) != read_binary(crlf_out)) {
      std::cerr << "[FAIL] CRLF copy output differed from LF golden snapshot\n";
      ++failures;
    } else {
      std::cout << "[PASS] 01_plain_prose.txt CRLF invariance\n";
    }
  }

  fs::remove_all(temp_dir);
  return failures == 0 ? 0 : 1;
}

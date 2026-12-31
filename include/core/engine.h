#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "3rdparty/nlohmann/json.hpp"
#include "core/analysis.h"
#include "core/types.h"

namespace draftscope {

  class Engine {
  public:
    AnalysisReport analyze_text(std::string_view raw_text,
      std::string_view source_name = "<inline>",
      std::string_view source_format = "inline",
      const AnalysisConfig &config = {}) const;

    AnalysisReport analyze_file(const std::filesystem::path &path, const AnalysisConfig &config = {}) const;

    static std::filesystem::path path_from_utf8(std::string_view utf8_path);
    static std::string utf8_from_path(const std::filesystem::path &path);
    static uint32_t count_syllables(std::string_view word);

    static nlohmann::json to_json(const AnalysisReport &report);
    static AnalysisConfig config_from_json(const nlohmann::json &j);
  };

} // namespace draftscope

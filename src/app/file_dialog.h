#pragma once

#include <optional>
#include <string>

namespace draftscope {

  // Opens a native OS file picker for manuscript files (.txt, .md, .markdown).
  // Returns a UTF-8 file path, or std::nullopt if cancelled.
  std::optional<std::string> open_manuscript_file_dialog();

} // namespace draftscope

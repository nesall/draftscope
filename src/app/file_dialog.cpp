#include "file_dialog.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#include "3rdparty/portable-file-dialogs.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace draftscope {

  std::optional<std::string> open_manuscript_file_dialog() {
    if (!pfd::settings::available()) {
      return std::nullopt;
    }

    // Pass empty default_path so the OS remembers the user's last folder cleanly
    // (and to avoid PFD's buffer-length quirk when copying a non-empty default_path on Win32).
    auto selection = pfd::open_file(
      "Open Manuscript",
      "",
      { "Manuscripts (*.txt, *.md, *.docx)", "*.txt *.md *.markdown *.docx", "All Files", "*" },
      pfd::opt::none
    ).result();

    if (selection.empty()) {
      return std::nullopt;
    }
    return selection.front();
  }

} // namespace draftscope

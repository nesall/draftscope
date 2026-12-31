#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "bridge.h"
#include "core/engine.h"
#include "webview/webview.h"

namespace fs = std::filesystem;

namespace {

  std::string read_file(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
  }

} // namespace

int main(int argc, char *argv[]) {
  bool dev_mode = false;
  for (int i = 1; i < argc; ++i) {
    if (std::string_view(argv[i]) == "--dev") {
      dev_mode = true;
    }
  }

  draftscope::Engine engine;
  webview::webview w(dev_mode, nullptr);
  w.set_title("DraftScope");
  w.set_size(1280, 840, WEBVIEW_HINT_NONE);

  draftscope::AppBridge bridge(w, engine);
  bridge.register_bindings();

  if (dev_mode) {
    w.navigate("http://localhost:5173");
  } else {
    const auto exe_dir = fs::weakly_canonical(argv[0]).parent_path();
    const auto html = read_file(exe_dir / "ui" / "index.html");
    w.set_html(html.empty() ? "<h1>Missing ui/index.html</h1>" : html);
  }

  w.run();
  return 0;
}

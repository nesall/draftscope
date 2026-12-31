#pragma once

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <queue>
#include <string>
#include <thread>

#include "3rdparty/nlohmann/json.hpp"
#include "webview/webview.h"

namespace draftscope {

  class Engine;

  class AppBridge {
  public:
    AppBridge(webview::webview &window, Engine &engine);
    ~AppBridge();

    AppBridge(const AppBridge &) = delete;
    AppBridge &operator=(const AppBridge &) = delete;

    void register_bindings();

  private:
    struct Job {
      std::string id;
      std::string raw_args;
    };

    void worker_loop(std::stop_token stop_token);
    nlohmann::json dispatch_command(const std::string &cmd, const nlohmann::json &payload);

    webview::webview &window_;
    Engine &engine_;

    std::mutex queue_mutex_;
    std::condition_variable_any queue_cv_;
    std::queue<Job> jobs_;
    std::atomic<bool> dialog_open_{ false };
    std::jthread worker_;
  };

} // namespace draftscope

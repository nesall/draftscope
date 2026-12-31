#include "bridge.h"

#include <exception>
#include <stdexcept>
#include <string>

#include "core/engine.h"
#include "core/types.h"
#include "file_dialog.h"

#ifndef DRAFTSCOPE_VERSION
#define DRAFTSCOPE_VERSION "0.1.0"
#endif

namespace draftscope {

  namespace {

    struct AtomicFlagGuard {
      std::atomic<bool> &flag;
      ~AtomicFlagGuard() { flag.store(false, std::memory_order_release); }
    };

  } // namespace

  AppBridge::AppBridge(webview::webview &window, Engine &engine)
    : window_(window),
    engine_(engine),
    worker_([this](std::stop_token st) { worker_loop(st); }) {}

  AppBridge::~AppBridge() {
    worker_.request_stop();
    queue_cv_.notify_all();
  }

  void AppBridge::register_bindings() {
    // JS calls: window.invoke(cmd, payload) -> Promise<any>
    window_.bind(
      "invoke",
      [this](const std::string &id, const std::string &req, void *) {
        {
          std::lock_guard lock(queue_mutex_);
          jobs_.push(Job{ id, req });
        }
        queue_cv_.notify_one();
      },
      nullptr);
  }

  void AppBridge::worker_loop(std::stop_token stop_token) {
    while (true) {
      Job job;
      {
        std::unique_lock lock(queue_mutex_);
        queue_cv_.wait(lock, stop_token, [this] { return !jobs_.empty(); });
        if (stop_token.stop_requested() && jobs_.empty()) {
          return;
        }
        job = std::move(jobs_.front());
        jobs_.pop();
      }

      try {
        const auto args = nlohmann::json::parse(job.raw_args);
        const auto cmd = args.at(0).get<std::string>();
        const auto payload = args.size() > 1 ? args.at(1) : nlohmann::json::object();

        const auto result = dispatch_command(cmd, payload);
        window_.resolve(job.id, 0, result.dump());
      } catch (const std::exception &e) {
        const nlohmann::json err = { { "error", e.what() } };
        window_.resolve(job.id, 1, err.dump());
      }
    }
  }

  nlohmann::json AppBridge::dispatch_command(const std::string &cmd,
    const nlohmann::json &payload) {
    if (cmd == "get_version") {
      return {
        { "version", DRAFTSCOPE_VERSION },
        { "schema_version", kSchemaVersion },
      };
    }

    if (cmd == "open_file_dialog") {
      bool expected = false;
      if (!dialog_open_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return { { "cancelled", true },{ "busy", true } };
      }
      AtomicFlagGuard guard{ dialog_open_ };

      const auto picked = open_manuscript_file_dialog();
      if (!picked.has_value()) {
        return { { "cancelled", true } };
      }
      return { { "cancelled", false },{ "path", *picked } };
    }

    if (cmd == "analyze_text") {
      if (!payload.is_object() || !payload.contains("text") || !payload["text"].is_string()) {
        throw std::runtime_error("analyze_text requires a string 'text' field.");
      }
      const auto text = payload["text"].get<std::string>();
      const auto source_name = payload.value("source_name", std::string("<inline>"));
      const auto source_format = payload.value("source_format", std::string("inline"));
      const AnalysisConfig cfg = payload.contains("config")
        ? Engine::config_from_json(payload["config"])
        : AnalysisConfig{};

      return Engine::to_json(engine_.analyze_text(text, source_name, source_format, cfg));
    }

    if (cmd == "analyze_file") {
      if (!payload.is_object() || !payload.contains("path") || !payload["path"].is_string()) {
        throw std::runtime_error("analyze_file requires a string 'path' field.");
      }
      const auto path_str = payload["path"].get<std::string>();
      const AnalysisConfig cfg = payload.contains("config")
        ? Engine::config_from_json(payload["config"])
        : AnalysisConfig{};

      return Engine::to_json(engine_.analyze_file(Engine::path_from_utf8(path_str), cfg));
    }

    throw std::runtime_error("Unknown command: " + cmd);
  }

} // namespace draftscope

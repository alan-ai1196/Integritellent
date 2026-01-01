#pragma once

#include <filesystem>
#include <mutex>

#include "nlohmann/json.hpp"

namespace aw::audit {

// Append-only JSONL action/audit log.
// File location (default): %APPDATA%/AgenticWorkspace/logs/actions.jsonl
class ActionLog {
 public:
  explicit ActionLog(std::filesystem::path path);

  ActionLog(const ActionLog&) = delete;
  ActionLog& operator=(const ActionLog&) = delete;

  const std::filesystem::path& path() const { return path_; }

  void Append(const nlohmann::json& entry);

 private:
  std::filesystem::path path_;
  std::mutex mu_;
};

// Process-wide singleton.
ActionLog& GlobalActionLog();

}  // namespace aw::audit


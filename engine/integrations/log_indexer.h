#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "nlohmann/json.hpp"
#include "runtime/log_event_sink.h"
#include "store/store_api.h"

namespace aw::integrations {

struct LogIndexStats {
  int64_t lines_read = 0;
  int64_t events_indexed = 0;
  int64_t last_offset = 0;
};

struct LogIndexResult {
  bool ok = false;
  std::string error;
  LogIndexStats stats;
};

struct LogEventPayload {
  aw::store::LogEventIndexRow meta;
  nlohmann::json payload;
};

LogIndexResult IndexActionsLog(aw::store::StoreApi& api,
                               const std::filesystem::path& actions_path,
                               const std::string& source,
                               aw::runtime::ILogEventSink* event_sink = nullptr);

LogIndexResult IndexActionsLogIncremental(aw::store::StoreApi& api,
                                          const std::filesystem::path& actions_path,
                                          const std::string& source,
                                          int64_t max_lines,
                                          int64_t max_bytes,
                                          bool from_beginning,
                                          aw::runtime::ILogEventSink* event_sink = nullptr);

std::optional<LogEventPayload> FetchLogEventPayload(aw::store::StoreApi& api,
                                                    const std::string& event_id,
                                                    std::string* error);

}  // namespace aw::integrations

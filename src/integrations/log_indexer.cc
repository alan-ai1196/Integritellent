#include "integrations/log_indexer.h"

#include <chrono>
#include <cstdint>
#include <ctime>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json_canon.h"
#include "integrations/snapshotter.h"

namespace aw::integrations
{
  namespace
  {

    constexpr size_t kMaxPayloadBytes = 256 * 1024;
    constexpr int kBatchSize = 200;

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t c : u8)
      {
        out.push_back(static_cast<char>(c));
      }
      return out;
    }

    bool ParseInt(const std::string &s, size_t pos, size_t len, int *out)
    {
      if (pos + len > s.size())
        return false;
      int value = 0;
      for (size_t i = 0; i < len; i++)
      {
        const char c = s[pos + i];
        if (c < '0' || c > '9')
          return false;
        value = value * 10 + (c - '0');
      }
      *out = value;
      return true;
    }

    bool TryParseIsoUtcMs(const std::string &ts, int64_t *out_ms)
    {
      if (ts.size() < 20)
        return false;
      if (ts[4] != '-' || ts[7] != '-' || ts[10] != 'T' ||
          ts[13] != ':' || ts[16] != ':')
      {
        return false;
      }
      int year = 0;
      int mon = 0;
      int day = 0;
      int hour = 0;
      int min = 0;
      int sec = 0;
      if (!ParseInt(ts, 0, 4, &year) || !ParseInt(ts, 5, 2, &mon) ||
          !ParseInt(ts, 8, 2, &day) || !ParseInt(ts, 11, 2, &hour) ||
          !ParseInt(ts, 14, 2, &min) || !ParseInt(ts, 17, 2, &sec))
      {
        return false;
      }
      int ms = 0;
      size_t pos = 19;
      if (pos < ts.size() && ts[pos] == '.')
      {
        if (ts.size() < pos + 4)
          return false;
        if (!ParseInt(ts, pos + 1, 3, &ms))
          return false;
        pos += 4;
      }
      if (pos >= ts.size() || ts[pos] != 'Z' || pos != ts.size() - 1)
      {
        return false;
      }
      std::tm tm{};
      tm.tm_year = year - 1900;
      tm.tm_mon = mon - 1;
      tm.tm_mday = day;
      tm.tm_hour = hour;
      tm.tm_min = min;
      tm.tm_sec = sec;
      const time_t t = _mkgmtime(&tm);
      if (t == static_cast<time_t>(-1))
        return false;
      *out_ms = static_cast<int64_t>(t) * 1000 + ms;
      return true;
    }

    int64_t ExtractTsMs(const nlohmann::json &event)
    {
      if (event.contains("ts_ms") && event.at("ts_ms").is_number_integer())
      {
        return event.at("ts_ms").get<int64_t>();
      }
      if (event.contains("ts") && event.at("ts").is_string())
      {
        int64_t ms = 0;
        if (TryParseIsoUtcMs(event.at("ts").get<std::string>(), &ms))
        {
          return ms;
        }
      }
      return 0;
    }

    std::string ExtractString(const nlohmann::json &event, const char *key)
    {
      if (event.contains(key) && event.at(key).is_string())
      {
        return event.at(key).get<std::string>();
      }
      return std::string();
    }

    std::optional<int64_t> ExtractInt64(const nlohmann::json &event, const char *key)
    {
      if (event.contains(key) && event.at(key).is_number_integer())
      {
        return event.at(key).get<int64_t>();
      }
      return std::nullopt;
    }

    aw::store::PropertyValue TextProp(const std::string &value)
    {
      return aw::store::PropertyValue{"text", aw::util::DumpCanonical(nlohmann::json(value))};
    }

    aw::store::PropertyValue TimestampProp(int64_t ms)
    {
      return aw::store::PropertyValue{"timestamp", aw::util::DumpCanonical(nlohmann::json(ms))};
    }

    aw::store::PropertyValue JsonProp(const nlohmann::json &value)
    {
      return aw::store::PropertyValue{"json", aw::util::DumpCanonical(value)};
    }

    bool UpsertBlockWithProps(aw::store::StoreApi &api, const aw::store::BlockRow &block,
                              const aw::store::PropertyMap &props, int64_t updated_at,
                              std::string *error)
    {
      if (!api.UpsertBlockRow(block, error))
      {
        return false;
      }
      if (!props.empty())
      {
        return api.UpdateBlock(block.id, props, updated_at, error);
      }
      return true;
    }

  } // namespace

  LogIndexResult IndexActionsLogInternal(aw::store::StoreApi &api,
                                         const std::filesystem::path &actions_path,
                                         const std::string &source,
                                         int64_t max_lines,
                                         int64_t max_bytes,
                                         bool from_beginning,
                                         Snapshotter *snapshotter)
  {
    LogIndexResult result;
    if (source.empty())
    {
      result.error = "source is required";
      return result;
    }

    std::error_code ec;
    const auto abs_path = std::filesystem::absolute(actions_path, ec);
    const auto normalized = ec ? actions_path : abs_path;
    const std::string path_utf8 = PathToUtf8(normalized);

    // Ensure actions log exists (touch empty file if missing)
    if (!std::filesystem::exists(normalized, ec) || ec)
    {
      spdlog::info("LogIndexer: actions log missing ({}), creating empty file", path_utf8);
      ec.clear();
      std::filesystem::create_directories(normalized.parent_path(), ec);
      if (ec)
      {
        result.error = "failed to create logs directory: " + ec.message();
        return result;
      }
      std::ofstream touch(normalized, std::ios::out | std::ios::app | std::ios::binary);
      if (!touch.is_open())
      {
        result.error = "failed to create actions log file";
        return result;
      }
      touch.close();
    }

    int64_t last_offset = 0;
    if (!from_beginning)
    {
      if (auto state = api.GetLogIndexState(source, &result.error))
      {
        last_offset = state->last_offset;
        if (state->file_path != path_utf8)
        {
          spdlog::info("LogIndexer: file path changed for {} ({} -> {}), resetting offset",
                       source, state->file_path, path_utf8);
          last_offset = 0;
        }
      }
      else if (!result.error.empty())
      {
        return result;
      }
    }
    else
    {
      spdlog::info("LogIndexer: reindex requested for {}, resetting offset to 0", source);
      last_offset = 0;
    }

    const auto file_size = std::filesystem::file_size(normalized, ec);
    if (ec)
    {
      result.error = "failed to stat actions log: " + ec.message();
      return result;
    }
    if (static_cast<uint64_t>(last_offset) > file_size)
    {
      spdlog::info("LogIndexer: file truncated, resetting offset to 0");
      last_offset = 0;
    }

    std::ifstream in(normalized, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      result.error = "failed to open actions log";
      return result;
    }

    bool ends_with_newline = false;
    if (file_size > 0)
    {
      in.seekg(static_cast<std::streamoff>(file_size - 1), std::ios::beg);
      char last = '\0';
      in.read(&last, 1);
      ends_with_newline = (last == '\n');
    }

    in.clear();
    in.seekg(static_cast<std::streamoff>(last_offset), std::ios::beg);

    std::string current_run_id;
    bool current_run_inferred = false;
    std::string current_rebuild_id;
    std::string current_rebuild_run_id;

    int64_t current_offset = last_offset;
    int64_t last_complete_offset = last_offset;
    int batch_count = 0;
    int64_t bytes_read = 0;

    std::string line;
    while (std::getline(in, line))
    {
      if (in.eof() && !ends_with_newline)
      {
        break;
      }

      const int64_t line_offset = current_offset;
      const int64_t line_len = static_cast<int64_t>(line.size());
      current_offset = line_offset + line_len + 1;
      last_complete_offset = current_offset;
      result.stats.lines_read++;
      bytes_read += line_len + 1;

      nlohmann::json event;
      try
      {
        event = aw::util::ParseJsonStrict(line);
      }
      catch (const std::exception &e)
      {
        spdlog::warn("LogIndexer: invalid JSON at offset {}: {}", line_offset, e.what());
        continue;
      }

      std::string event_type = ExtractString(event, "kind");
      if (event_type.empty())
      {
        event_type = ExtractString(event, "type");
      }
      if (event_type.empty())
      {
        event_type = "unknown";
      }

      const int64_t ts_ms = ExtractTsMs(event);
      const std::string event_id = aw::util::Sha256Hex(
          path_utf8 + ":" + std::to_string(line_offset) + ":" + std::to_string(line_len));
      const std::string payload_hash = aw::util::Sha256Hex(line);
      if (event_id.empty() || payload_hash.empty())
      {
        result.error = "failed to compute SHA256";
        return result;
      }
      const std::string run_id_field = ExtractString(event, "run_id");
      std::string run_id = run_id_field;
      bool run_inferred = false;

      if (!run_id.empty())
      {
        current_run_id = run_id;
        current_run_inferred = false;
      }
      else if (event_type == "adapter_run_start")
      {
        run_id = aw::util::Sha256Hex(source + ":" + event_id);
        current_run_id = run_id;
        current_run_inferred = true;
        run_inferred = true;
      }
      else if (!current_run_id.empty())
      {
        run_id = current_run_id;
        run_inferred = current_run_inferred;
      }

      aw::store::LogEventIndexRow row;
      row.event_id = event_id;
      row.source = source;
      row.file_path = path_utf8;
      row.file_offset = line_offset;
      row.byte_len = line_len;
      row.payload_hash = payload_hash;
      row.ts_ms = ts_ms;
      row.event_type = event_type;
      row.run_id = run_id.empty() ? std::nullopt : std::optional<std::string>(run_id);
      row.event_seq = ExtractInt64(event, "step");
      row.summary = event_type;
      if (!api.InsertLogEventIndex(row, &result.error))
      {
        return result;
      }
      result.stats.events_indexed++;
      if (snapshotter)
      {
        snapshotter->OnLogEvent(row);
      }

      if (event_type == "adapter_run_start")
      {
        current_rebuild_id.clear();
        current_rebuild_run_id.clear();
        const std::string adapter_id = ExtractString(event, "adapter_id");
        const std::string ts_str = ExtractString(event, "ts");
        const std::string title = "Run " + (adapter_id.empty() ? run_id : adapter_id) +
                                  (ts_str.empty() ? "" : " " + ts_str);
        aw::store::BlockRow block;
        block.id = run_id;
        block.type = "run";
        block.created_at_ms = ts_ms;
        block.updated_at_ms = ts_ms;

        aw::store::PropertyMap props;
        props["_title"] = TextProp(title);
        props["_status"] = TextProp("RUNNING");
        if (!ExtractString(event, "origin").empty())
        {
          props["_origin"] = TextProp(ExtractString(event, "origin"));
        }
        if (!ExtractString(event, "url").empty())
        {
          props["_url"] = TextProp(ExtractString(event, "url"));
        }
        if (ts_ms > 0)
        {
          props["_started_at"] = TimestampProp(ts_ms);
        }
        if (run_inferred)
        {
          props["_summary"] = TextProp("run_id inferred");
        }
        const auto payload = event.value("payload", nlohmann::json::object());
        if (payload.contains("fingerprint"))
        {
          props["_fingerprint"] = JsonProp(payload.at("fingerprint"));
        }
        if (!UpsertBlockWithProps(api, block, props, ts_ms, &result.error))
        {
          return result;
        }
      }
      else if (event_type == "adapter_run_success" || event_type == "adapter_run_fail")
      {
        current_rebuild_id.clear();
        current_rebuild_run_id.clear();
        if (!run_id.empty())
        {
          aw::store::BlockRow block;
          block.id = run_id;
          block.type = "run";
          block.updated_at_ms = ts_ms;

          aw::store::PropertyMap props;
          props["_status"] = TextProp(event_type == "adapter_run_success" ? "SUCCESS" : "FAILED");
          if (ts_ms > 0)
          {
            props["_ended_at"] = TimestampProp(ts_ms);
          }
          const auto payload = event.value("payload", nlohmann::json::object());
          if (payload.contains("error") && payload.at("error").is_string())
          {
            props["_error"] = TextProp(payload.at("error").get<std::string>());
          }
          if (!UpsertBlockWithProps(api, block, props, ts_ms, &result.error))
          {
            return result;
          }
        }
      }
      else if (event_type == "rebuild_enter")
      {
        if (!run_id.empty())
        {
          const std::string rebuild_id =
              aw::util::Sha256Hex(source + ":" + event_id + ":rebuild");
          current_rebuild_id = rebuild_id;
          current_rebuild_run_id = run_id;

          aw::store::BlockRow block;
          block.id = rebuild_id;
          block.type = "rebuild";
          block.parent_id = run_id;
          block.created_at_ms = ts_ms;
          block.updated_at_ms = ts_ms;

          const auto payload = event.value("payload", nlohmann::json::object());
          std::string title = "Rebuild";
          const std::string adapter_id = ExtractString(event, "adapter_id");
          if (!adapter_id.empty())
          {
            title += " " + adapter_id;
          }
          if (payload.contains("element_name") && payload.at("element_name").is_string())
          {
            title += " " + payload.at("element_name").get<std::string>();
          }

          aw::store::PropertyMap props;
          props["_title"] = TextProp(title);
          props["_status"] = TextProp("REBUILD");
          if (ts_ms > 0)
          {
            props["_started_at"] = TimestampProp(ts_ms);
          }
          if (payload.contains("reason") && payload.at("reason").is_string())
          {
            props["_reason"] = TextProp(payload.at("reason").get<std::string>());
          }
          if (!UpsertBlockWithProps(api, block, props, ts_ms, &result.error))
          {
            return result;
          }
          api.AddRelation(run_id, rebuild_id, "run_rebuild", nullptr);

          aw::store::PropertyMap run_props;
          run_props["_status"] = TextProp("REBUILD");
          api.UpdateBlock(run_id, run_props, ts_ms, nullptr);
        }
      }
      else if (event_type == "rebuild_apply")
      {
        std::string rebuild_id = current_rebuild_id;
        if (rebuild_id.empty())
        {
          rebuild_id = aw::util::Sha256Hex(source + ":" + event_id + ":rebuild");
        }
        if (!rebuild_id.empty())
        {
          const std::string effective_run_id =
              current_rebuild_run_id.empty() ? run_id : current_rebuild_run_id;
          aw::store::BlockRow block;
          block.id = rebuild_id;
          block.type = "rebuild";
          if (!effective_run_id.empty())
          {
            block.parent_id = effective_run_id;
          }
          block.updated_at_ms = ts_ms;

          const auto payload = event.value("payload", nlohmann::json::object());
          aw::store::PropertyMap props;
          props["_status"] = TextProp("APPLIED");
          if (ts_ms > 0)
          {
            props["_ended_at"] = TimestampProp(ts_ms);
          }
          std::string patch_summary;
          if (payload.contains("element_name") && payload.at("element_name").is_string())
          {
            patch_summary = payload.at("element_name").get<std::string>();
          }
          if (payload.contains("role") && payload.at("role").is_string())
          {
            patch_summary += " -> " + payload.at("role").get<std::string>();
          }
          if (payload.contains("name") && payload.at("name").is_string())
          {
            patch_summary += " / " + payload.at("name").get<std::string>();
          }
          if (!patch_summary.empty())
          {
            props["_patch_summary"] = TextProp(patch_summary);
          }
          if (!UpsertBlockWithProps(api, block, props, ts_ms, &result.error))
          {
            return result;
          }
          if (!effective_run_id.empty())
          {
            api.AddRelation(effective_run_id, rebuild_id, "run_rebuild", nullptr);
          }
        }
      }

      batch_count++;
      if (batch_count >= kBatchSize)
      {
        aw::store::LogIndexStateRow state;
        state.source = source;
        state.file_path = path_utf8;
        state.last_offset = last_complete_offset;
        state.updated_at_ms = NowUnixMs();
        if (!api.UpsertLogIndexState(state, &result.error))
        {
          return result;
        }
        batch_count = 0;
      }

      const bool hit_line_cap = (max_lines > 0 && result.stats.lines_read >= max_lines);
      const bool hit_byte_cap = (max_bytes > 0 && bytes_read >= max_bytes);
      if (hit_line_cap || hit_byte_cap)
      {
        break;
      }
    }

    aw::store::LogIndexStateRow state;
    state.source = source;
    state.file_path = path_utf8;
    state.last_offset = last_complete_offset;
    state.updated_at_ms = NowUnixMs();
    if (!api.UpsertLogIndexState(state, &result.error))
    {
      return result;
    }

    result.ok = true;
    result.stats.last_offset = last_complete_offset;
    return result;
  }

  LogIndexResult IndexActionsLog(aw::store::StoreApi &api,
                                 const std::filesystem::path &actions_path,
                                 const std::string &source,
                                 Snapshotter *snapshotter)
  {
    return IndexActionsLogInternal(api, actions_path, source, 0, 0, false, snapshotter);
  }

  LogIndexResult IndexActionsLogIncremental(aw::store::StoreApi &api,
                                            const std::filesystem::path &actions_path,
                                            const std::string &source,
                                            int64_t max_lines,
                                            int64_t max_bytes,
                                            bool from_beginning,
                                            Snapshotter *snapshotter)
  {
    LogIndexResult result;
    std::string err;
    const bool ok = api.RunInTransaction(
        [&](aw::store::StoreApi &api_ref)
        {
          result =
              IndexActionsLogInternal(api_ref, actions_path, source, max_lines, max_bytes,
                                      from_beginning, snapshotter);
          return result.ok;
        },
        &err);
    if (!ok)
    {
      if (!result.ok)
      {
        if (result.error.empty())
        {
          result.error = err.empty() ? "indexer transaction failed" : err;
        }
        return result;
      }
      result.ok = false;
      result.error = err.empty() ? "indexer transaction failed" : err;
    }
    return result;
  }

  std::optional<LogEventPayload> FetchLogEventPayload(aw::store::StoreApi &api,
                                                      const std::string &event_id,
                                                      std::string *error)
  {
    const auto row = api.GetLogEventIndex(event_id, error);
    if (!row)
    {
      return std::nullopt;
    }
    if (row->byte_len > static_cast<int64_t>(kMaxPayloadBytes))
    {
      if (error)
      {
        *error = "payload exceeds size cap";
      }
      return std::nullopt;
    }

    std::ifstream in(aw::util::Utf8ToPath(row->file_path),
                     std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error)
        *error = "failed to open log file";
      return std::nullopt;
    }
    in.seekg(static_cast<std::streamoff>(row->file_offset), std::ios::beg);
    std::string payload;
    payload.resize(static_cast<size_t>(row->byte_len));
    in.read(payload.data(), static_cast<std::streamsize>(row->byte_len));
    if (in.gcount() != static_cast<std::streamsize>(row->byte_len))
    {
      if (error)
        *error = "failed to read payload";
      return std::nullopt;
    }

    try
    {
      LogEventPayload out;
      out.meta = *row;
      out.payload = aw::util::ParseJsonStrict(payload);
      return out;
    }
    catch (const std::exception &e)
    {
      if (error)
        *error = e.what();
      return std::nullopt;
    }
  }

} // namespace aw::integrations

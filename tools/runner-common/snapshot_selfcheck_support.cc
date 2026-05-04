#include "runner-common/snapshot_selfcheck_support.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

#include "integrations/workspace_snapshot.h"
#include "runner-common/runner_support.h"
#include "runner-common/selfcheck_projection_support.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw::runner::shared
{
  namespace
  {
    constexpr char kSnapshotWorkspacePanelId[] = "panel_web_main";
    constexpr char kSnapshotWorkspaceWebPanelId[] = "web_panel_main";

    bool StartsWith(const std::string &value, const std::string &prefix)
    {
      return value.rfind(prefix, 0) == 0;
    }

    std::string BuildIdemKey(const std::string &workspace_id,
                             const std::string &event_key,
                             const std::string &reason)
    {
      return workspace_id + ":" + event_key + ":" + reason;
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

    nlohmann::json BuildSelfcheckLayoutState()
    {
      constexpr double kDefaultRatio = 0.35;
      nlohmann::json layout;
      layout["layout_version"] = "0.1";
      layout["split_ratio"] = kDefaultRatio;
      layout["panel_assignments"] = nlohmann::json::object(
          {{kSnapshotWorkspacePanelId, kSnapshotWorkspaceWebPanelId}});
      layout["active_panel_id"] = kSnapshotWorkspacePanelId;
      layout["focus_panel_id"] = kSnapshotWorkspacePanelId;
      return layout;
    }
  }

  nlohmann::json BuildSnapshotSelfcheckPayload(const std::string &kind,
                                               const std::string &reason)
  {
    nlohmann::json payload;
    payload["snapshot_version"] = "0.1";
    payload["created_at_ms"] = NowUnixMs();
    payload["kind"] = kind;
    payload["reason"] = reason;
    payload["workspace_id"] = aw::integrations::kWorkspaceRootBlockId;
    payload["layout"] = BuildSelfcheckLayoutState();

    nlohmann::json web_state;
    web_state["block_id"] = kSnapshotWorkspaceWebPanelId;
    web_state["url"] = "http://localhost/selfcheck";
    web_state["scroll_ratio"] = 0.0;
    web_state["captured_at_ms"] = NowUnixMs();
    web_state["errors"] = nlohmann::json::array({"selfcheck"});
    payload["web_states"] = nlohmann::json::array({web_state});
    return payload;
  }

  std::optional<std::string> MapSnapshotEventTypeToReason(const std::string &event_type)
  {
    if (event_type == "run_start") return "run_start";
    if (event_type == "run_success") return "run_success";
    if (event_type == "run_fail") return "run_fail";
    if (event_type == "rebuild_enter") return "rebuild_enter";
    if (event_type == "rebuild_apply") return "rebuild_apply";
    return std::nullopt;
  }

  bool ParseLogEventsForSnapshotSelfcheck(const std::filesystem::path &actions_path,
                                          std::vector<ParsedSnapshotLogEvent> *out,
                                          std::string *error)
  {
    if (!out)
    {
      if (error) *error = "log event output is null";
      return false;
    }
    out->clear();

    std::error_code ec;
    const auto abs_path = std::filesystem::absolute(actions_path, ec);
    const auto normalized = ec ? actions_path : abs_path;
    const std::string path_utf8 = PathToUtf8(normalized);

    const auto file_size = std::filesystem::file_size(normalized, ec);
    if (ec)
    {
      if (error) *error = "failed to stat actions log";
      return false;
    }
    std::ifstream in(normalized, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error) *error = "failed to open actions log";
      return false;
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
    in.seekg(0, std::ios::beg);

    int64_t offset = 0;
    std::string line;
    while (std::getline(in, line))
    {
      if (in.eof() && !ends_with_newline)
      {
        break;
      }
      const int64_t line_offset = offset;
      const int64_t line_len = static_cast<int64_t>(line.size());
      offset = line_offset + line_len + 1;

      nlohmann::json event;
      try
      {
        event = aw::util::ParseJsonStrict(line);
      }
      catch (...)
      {
        continue;
      }

      std::string event_type;
      if (event.contains("kind") && event.at("kind").is_string())
      {
        event_type = event.at("kind").get<std::string>();
      }
      else if (event.contains("type") && event.at("type").is_string())
      {
        event_type = event.at("type").get<std::string>();
      }
      else
      {
        event_type = "unknown";
      }

      const std::string event_id = aw::util::Sha256Hex(
          path_utf8 + ":" + std::to_string(line_offset) + ":" + std::to_string(line_len));
      if (event_id.empty())
      {
        continue;
      }
      out->push_back({event_id, event_type});
    }

    return true;
  }

  AutoSnapshotCreateStats CreateAutoSnapshotsFromEvents(aw::store::StoreApi &api,
                                                        const std::vector<ParsedSnapshotLogEvent> &events,
                                                        std::string *error)
  {
    AutoSnapshotCreateStats stats;
    std::unordered_set<std::string> reasons_used;
    for (const auto &event : events)
    {
      const auto reason = MapSnapshotEventTypeToReason(event.event_type);
      if (!reason)
      {
        continue;
      }
      if (reasons_used.find(*reason) != reasons_used.end())
      {
        continue;
      }
      const std::string idem = BuildIdemKey(aw::integrations::kWorkspaceRootBlockId,
                                            event.event_id, *reason);
      bool exists = false;
      std::string err;
      if (!aw::integrations::SnapshotIdemExists(
              api, aw::integrations::kWorkspaceRootBlockId, idem, &exists, &err))
      {
        if (error) *error = err.empty() ? "SnapshotIdemExists failed" : err;
        return stats;
      }
      if (exists)
      {
        stats.skipped++;
        reasons_used.insert(*reason);
        continue;
      }
      aw::integrations::SnapshotCreateParams params;
      params.title = "Auto Snapshot (" + *reason + ")";
      params.kind = "auto";
      params.reason = *reason;
      params.pinned = false;
      params.idem = idem;
      params.payload = BuildSnapshotSelfcheckPayload("auto", *reason);

      aw::integrations::SnapshotRecord record;
      if (!aw::integrations::CreateSnapshotBlock(api, params, &record, &err))
      {
        if (error) *error = err.empty() ? "CreateSnapshotBlock failed" : err;
        return stats;
      }
      stats.created++;
      reasons_used.insert(*reason);
    }
    return stats;
  }

  bool QuerySnapshotIdsFromView(aw::store::StoreApi &api,
                                std::vector<std::string> *out,
                                std::string *error)
  {
    if (!out)
    {
      if (error) *error = "snapshot id output is null";
      return false;
    }
    out->clear();
    aw::store::ViewQueryParams params;
    params.limit = 200;
    params.workspace_id = aw::integrations::kWorkspaceRootBlockId;

    while (true)
    {
      aw::store::ViewQueryResult result;
      if (!api.QueryView("snapshots_all", params, &result, error))
      {
        return false;
      }
      for (const auto &row : result.rows)
      {
        out->push_back(row.block_id);
      }
      if (!result.next_cursor)
      {
        break;
      }
      params.cursor = result.next_cursor;
    }
    return true;
  }

  bool ValidateSnapshots(aw::store::StoreApi &api,
                         const std::vector<std::string> &snapshot_ids,
                         const std::unordered_set<std::string> &relation_ids,
                         SnapshotValidationResult *out,
                         std::vector<std::string> *warnings,
                         std::string *error)
  {
    if (!out)
    {
      if (error) *error = "snapshot validation output is null";
      return false;
    }
    *out = SnapshotValidationResult{};

    const std::unordered_set<std::string> allowed_reasons = {
        "manual_freeze", "run_start", "run_success", "run_fail",
        "rebuild_enter", "rebuild_apply"};
    const std::unordered_set<std::string> auto_reasons = {
        "run_start", "run_success", "run_fail", "rebuild_enter", "rebuild_apply"};

    const auto workspace_root = aw::util::GetAppDataDir() / "workspace";
    for (const auto &snapshot_id : snapshot_ids)
    {
      std::string err;
      auto block = api.GetBlock(snapshot_id, &err);
      if (!block)
      {
        if (error) *error = err.empty() ? "snapshot block missing" : err;
        return false;
      }
      if (block->block.type != "snapshot")
      {
        if (error) *error = "snapshot block type mismatch: " + block->block.type;
        return false;
      }
      if (!block->block.parent_id || *block->block.parent_id != aw::integrations::kWorkspaceRootBlockId)
      {
        if (error) *error = "snapshot parent_id mismatch";
        return false;
      }
      if (relation_ids.find(snapshot_id) == relation_ids.end())
      {
        if (error) *error = "snapshot missing workspace relation";
        return false;
      }

      const auto kind = ReadPropText(block->properties, "_kind").value_or("");
      const auto reason = ReadPropText(block->properties, "_reason").value_or("");
      if (kind != "manual" && kind != "auto")
      {
        if (error) *error = "snapshot kind invalid";
        return false;
      }
      if (reason.empty() || allowed_reasons.find(reason) == allowed_reasons.end())
      {
        if (error) *error = "snapshot reason invalid";
        return false;
      }
      if (kind == "manual" && reason != "manual_freeze")
      {
        if (error) *error = "manual snapshot reason invalid";
        return false;
      }
      if (kind == "auto" && auto_reasons.find(reason) == auto_reasons.end())
      {
        if (error) *error = "auto snapshot reason invalid";
        return false;
      }

      const bool pinned = ReadPropBool(block->properties, "_pinned").value_or(false);
      if (kind == "manual")
      {
        out->manual++;
      }
      else
      {
        out->auto_count++;
        if (!pinned) out->auto_unpinned++;
        const auto idem = ReadPropText(block->properties, "_idem").value_or("");
        if (idem.empty())
        {
          if (error) *error = "auto snapshot missing _idem";
          return false;
        }
        if (!out->auto_idems.insert(idem).second)
        {
          if (error) *error = "duplicate auto snapshot _idem";
          return false;
        }
        out->has_auto_reason = out->has_auto_reason || !reason.empty();
      }
      if (auto_reasons.find(reason) != auto_reasons.end()) out->has_auto_reason = true;

      if (kind == "manual")
      {
        const auto note = ReadPropText(block->properties, "_note").value_or("");
        if (note == "selfcheck" && out->selfcheck_manual_id.empty())
        {
          out->selfcheck_manual_id = snapshot_id;
        }
      }

      const auto payload_ref = ReadPropText(block->properties, "_payload_ref").value_or("");
      if (payload_ref.empty())
      {
        if (error) *error = "snapshot missing _payload_ref";
        return false;
      }
      if (!StartsWith(payload_ref, "snapshots/") && !StartsWith(payload_ref, "snapshots\\"))
      {
        if (error) *error = "snapshot _payload_ref not in snapshots/";
        return false;
      }

      std::error_code ec;
      const auto candidate = workspace_root / aw::util::Utf8ToPath(payload_ref);
      const auto canonical = aw::util::TryCanonicalize(candidate);
      if (!canonical)
      {
        if (error) *error = "snapshot payload path canonicalize failed";
        return false;
      }
      if (!aw::util::IsPathWithinRoot(*canonical, workspace_root))
      {
        if (error) *error = "snapshot payload escapes workspace";
        return false;
      }
      if (!std::filesystem::exists(*canonical, ec))
      {
        if (error) *error = "snapshot payload file missing";
        return false;
      }
      const auto file_size = std::filesystem::file_size(*canonical, ec);
      if (ec)
      {
        if (error) *error = "failed to stat snapshot payload file";
        return false;
      }

      std::string payload_text;
      if (!aw::integrations::ReadSnapshotPayloadFile(payload_ref, &payload_text, &err))
      {
        if (error) *error = err.empty() ? "snapshot payload read failed" : err;
        return false;
      }

      nlohmann::json payload;
      try
      {
        payload = aw::util::ParseJsonStrict(payload_text);
      }
      catch (const std::exception &e)
      {
        if (error) *error = e.what();
        return false;
      }
      if (!payload.is_object())
      {
        if (error) *error = "snapshot payload not object";
        return false;
      }
      if (payload.value("snapshot_version", "") != "0.1")
      {
        if (error) *error = "snapshot_version mismatch";
        return false;
      }
      if (payload.value("workspace_id", "") != aw::integrations::kWorkspaceRootBlockId)
      {
        if (error) *error = "snapshot workspace_id mismatch";
        return false;
      }
      if (payload.value("kind", "") != kind)
      {
        if (error) *error = "snapshot payload kind mismatch";
        return false;
      }
      if (payload.value("reason", "") != reason)
      {
        if (error) *error = "snapshot payload reason mismatch";
        return false;
      }
      const auto layout = payload.value("layout", nlohmann::json());
      if (!layout.is_object())
      {
        if (error) *error = "snapshot layout missing";
        return false;
      }
      const auto states = payload.value("web_states", nlohmann::json::array());
      if (!states.is_array())
      {
        if (error) *error = "snapshot web_states invalid";
        return false;
      }
      for (const auto &state : states)
      {
        if (!state.is_object())
        {
          if (error) *error = "snapshot web_state invalid";
          return false;
        }
        if (!state.contains("block_id") || !state.at("block_id").is_string())
        {
          if (error) *error = "snapshot web_state missing block_id";
          return false;
        }
        if (!state.contains("url") || !state.at("url").is_string())
        {
          if (error) *error = "snapshot web_state missing url";
          return false;
        }
        if (!state.contains("scroll_ratio") || !state.at("scroll_ratio").is_number())
        {
          if (error) *error = "snapshot web_state missing scroll_ratio";
          return false;
        }
        const double ratio = state.at("scroll_ratio").get<double>();
        if (ratio < 0.0 || ratio > 1.0)
        {
          if (error) *error = "snapshot scroll_ratio out of range";
          return false;
        }
      }

      std::string canonical_payload;
      try
      {
        canonical_payload = aw::util::DumpCanonical(payload);
      }
      catch (const std::exception &e)
      {
        if (error) *error = e.what();
        return false;
      }
      if (canonical_payload != payload_text)
      {
        if (warnings) warnings->push_back("snapshot payload JSON not canonical: " + snapshot_id);
      }

      const auto payload_digest = ReadPropText(block->properties, "_payload_digest").value_or("");
      if (payload_digest.empty())
      {
        if (error) *error = "snapshot missing _payload_digest";
        return false;
      }
      const auto actual_digest = aw::util::Sha256Hex(payload_text);
      if (actual_digest != payload_digest)
      {
        if (error) *error = "snapshot payload digest mismatch";
        return false;
      }
      const auto stored_size_opt = ReadPropInt64(block->properties, "_payload_size");
      if (!stored_size_opt || *stored_size_opt != static_cast<int64_t>(file_size))
      {
        if (error) *error = "snapshot payload size mismatch";
        return false;
      }
      if (payload_ref == out->selfcheck_payload_ref)
      {
        out->selfcheck_payload_ref = payload_ref;
      }
      if (kind == "manual" && out->selfcheck_payload_ref.empty() && out->selfcheck_manual_id == snapshot_id)
      {
        out->selfcheck_payload_ref = payload_ref;
      }
      out->total++;
    }

    return true;
  }

} // namespace aw::runner::shared

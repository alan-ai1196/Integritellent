#include "runner/world_events_selfcheck.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "app/event_stream_query.h"
#include "contracts/action_envelope.h"
#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/fs.h"
#include "util/json.h"

namespace aw::runner::shared
{
  namespace
  {
    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string NowIsoUtcForLog()
    {
      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);
      std::tm tm{};
    #if defined(_WIN32)
      gmtime_s(&tm, &now_t);
    #else
      gmtime_r(&now_t, &tm);
    #endif
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
    }

    uint64_t CurrentProcessIdPortable()
    {
    #if defined(_WIN32)
      return static_cast<uint64_t>(::GetCurrentProcessId());
    #else
      return static_cast<uint64_t>(::getpid());
    #endif
    }

    bool WriteTextFile(const std::filesystem::path &path,
                       const std::string &data,
                       std::string *error)
    {
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
        {
          *error = "failed to write: " + path.string();
        }
        return false;
      }
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      if (!out)
      {
        if (error)
        {
          *error = "failed to write: " + path.string();
        }
        return false;
      }
      return true;
    }
  } // namespace

  bool RunWorldEventsSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                               std::string *report,
                               std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    const auto run_id =
        "world_events_selfcheck_" + std::to_string(CurrentProcessIdPortable()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;

    bool ok = false;
    std::string run_error;
    try
    {
      aw::util::EnsureDir(base);

      integrations::AgentAuditConfig audit_cfg;
      audit_cfg.log_path = base / "actions.jsonl";
      audit_cfg.user_managed_path = true;

      EventStreamQueryDeps event_stream_deps;
      event_stream_deps.load_ui_settings = [&audit_cfg]()
      {
        nlohmann::json settings = nlohmann::json::object();
        integrations::ApplyAgentAuditConfigToSettings(audit_cfg, &settings);
        return settings;
      };

      auto append_entry = [&](const std::string &channel,
                              const std::string &kind,
                              const nlohmann::json &payload)
      {
        nlohmann::json entry;
        entry["ts"] = NowIsoUtcForLog();
        entry["level"] = "audit";
        entry["channel"] = channel;
        entry["kind"] = kind;
        entry["run_id"] = "world_selfcheck";
        entry["origin"] = "";
        entry["url"] = "";
        entry["adapter_id"] = "";
        entry["state_id"] = "";
        entry["payload"] = payload;
        std::string append_err;
        if (!integrations::AppendAuditEntry(audit_cfg, entry, &append_err))
        {
          fail(append_err.empty() ? "AppendAuditEntry failed" : append_err);
        }
      };

      auto append_world_action_event = [&](const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           std::optional<std::string> correlation_id) -> std::string
      {
        const auto command_envelope = aw::engine::contracts::MakeActionCommandEnvelope(
            action,
            result,
            true,
            aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            std::nullopt,
            std::nullopt,
            correlation_id);
        const auto event_envelope = aw::engine::contracts::MakeActionEventEnvelope(
            action,
            result,
            true,
            aw::engine::contracts::EnvelopeSource{"runtime", "world-runtime"},
            aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
            nlohmann::json{{"source_method", "world.action.apply"}},
            std::nullopt,
            std::nullopt,
            correlation_id,
            command_envelope.message_id);
        append_entry("world", "world.action", aw::engine::contracts::EnvelopeToJson(event_envelope));
        return command_envelope.message_id;
      };

      aw::store::StoreDb db(aw::store::StoreDbConfig{base / "workspace" / "integritellent.db"});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open world selfcheck db" : open.error);
      }
      aw::store::StoreApi api(&db);

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("Event Stream", std::nullopt, std::nullopt, true, &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      const std::string alpha_correlation_id = "corr-alpha-create";
      const std::string update_correlation_id = "corr-beta-minimize";
      const std::string delete_correlation_id = "corr-gamma-delete";

      aw::store::DesktopNodeRow first_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Alpha Pane"),
                                 std::optional<std::string>("https://example.com/alpha"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 24.0, 36.0, 640.0, 420.0, 1, true, std::nullopt,
                                 &first_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode first failed" : err);
      }
      const auto alpha_command_id = append_world_action_event(
          nlohmann::json{{"type", "node.create"},
                         {"correlation_id", alpha_correlation_id},
                         {"workspace_id", workspace.workspace_id},
                         {"node_type", "pane"},
                         {"title", "Alpha Pane"},
                         {"url", "https://example.com/alpha"}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "node.create"},
                         {"correlation_id", alpha_correlation_id},
                         {"node",
                          nlohmann::json{{"node_id", first_node.node_id},
                                         {"workspace_id", first_node.workspace_id},
                                         {"node_type", first_node.node_type},
                                         {"state", first_node.state}}}},
          alpha_correlation_id);

      aw::store::DesktopNodeRow second_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Beta Pane"),
                                 std::optional<std::string>("https://example.com/beta"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt,
                                 std::optional<std::string>(first_node.node_id),
                                 48.0, 72.0, 640.0, 420.0, 2, false, std::nullopt,
                                 &second_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode second failed" : err);
      }
      const auto beta_command_id = append_world_action_event(
          nlohmann::json{{"type", "node.create"},
                         {"workspace_id", workspace.workspace_id},
                         {"node_type", "pane"},
                         {"title", "Beta Pane"},
                         {"url", "https://example.com/beta"},
                         {"parent_node_id", first_node.node_id}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "node.create"},
                         {"node",
                          nlohmann::json{{"node_id", second_node.node_id},
                                         {"workspace_id", second_node.workspace_id},
                                         {"node_type", second_node.node_type},
                                         {"state", second_node.state}}}},
          std::nullopt);

      aw::store::DesktopNodeRow delete_node;
      if (!api.CreateDesktopNode(workspace.workspace_id, "pane", "open",
                                 std::optional<std::string>("Gamma Pane"),
                                 std::optional<std::string>("https://example.com/gamma"),
                                 std::nullopt, std::nullopt, false, std::nullopt,
                                 std::nullopt, std::nullopt, std::nullopt,
                                 96.0, 108.0, 640.0, 420.0, 3, false, std::nullopt,
                                 &delete_node, &err))
      {
        fail(err.empty() ? "CreateDesktopNode delete target failed" : err);
      }
      const auto gamma_command_id = append_world_action_event(
          nlohmann::json{{"type", "node.create"},
                         {"workspace_id", workspace.workspace_id},
                         {"node_type", "pane"},
                         {"title", "Gamma Pane"},
                         {"url", "https://example.com/gamma"}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "node.create"},
                         {"node",
                          nlohmann::json{{"node_id", delete_node.node_id},
                                         {"workspace_id", delete_node.workspace_id},
                                         {"node_type", delete_node.node_type},
                                         {"state", delete_node.state}}}},
          std::nullopt);

      aw::store::DesktopEdgeRow edge;
      if (!api.CreateDesktopEdge(workspace.workspace_id,
                                 first_node.node_id,
                                 second_node.node_id,
                                 "reference",
                                 std::optional<std::string>("spawned-from-link"),
                                 std::nullopt,
                                 std::nullopt,
                                 false,
                                 false,
                                 &edge,
                                 &err))
      {
        fail(err.empty() ? "CreateDesktopEdge failed" : err);
      }
      const auto edge_command_id = append_world_action_event(
          nlohmann::json{{"type", "edge.create"},
                         {"workspace_id", workspace.workspace_id},
                         {"from_node_id", first_node.node_id},
                         {"to_node_id", second_node.node_id},
                         {"label", "spawned-from-link"}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "edge.create"},
                         {"edge",
                          nlohmann::json{{"edge_id", edge.edge_id},
                                         {"workspace_id", edge.workspace_id},
                                         {"from_node_id", edge.from_node_id},
                                         {"to_node_id", edge.to_node_id}}}},
          std::nullopt);

      auto updated_second = api.GetDesktopNode(second_node.node_id, &err);
      if (!updated_second)
      {
        fail(err.empty() ? "GetDesktopNode update target failed" : err);
      }
      updated_second->state = "minimized";
      updated_second->updated_at_ms = NowUnixMs();
      if (!api.UpsertDesktopNodeRow(*updated_second, &err))
      {
        fail(err.empty() ? "UpsertDesktopNodeRow update failed" : err);
      }
      const auto update_command_id = append_world_action_event(
          nlohmann::json{{"type", "node.update"},
                         {"correlation_id", update_correlation_id},
                         {"node_id", updated_second->node_id},
                         {"state", "minimized"}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "node.update"},
                         {"correlation_id", update_correlation_id},
                         {"node",
                          nlohmann::json{{"node_id", updated_second->node_id},
                                         {"workspace_id", updated_second->workspace_id},
                                         {"node_type", updated_second->node_type},
                                         {"state", updated_second->state}}}},
          update_correlation_id);

      const auto deleted_node_id = delete_node.node_id;
      if (!api.DeleteDesktopNode(deleted_node_id, &err))
      {
        fail(err.empty() ? "DeleteDesktopNode selfcheck failed" : err);
      }
      const auto delete_command_id = append_world_action_event(
          nlohmann::json{{"type", "node.delete"},
                         {"correlation_id", delete_correlation_id},
                         {"node_id", deleted_node_id}},
          nlohmann::json{{"ok", true},
                         {"contract_version", "vnext-1"},
                         {"action_type", "node.delete"},
                         {"correlation_id", delete_correlation_id},
                         {"deleted_node_id", deleted_node_id},
                         {"deleted_node",
                          nlohmann::json{{"node_id", delete_node.node_id},
                                         {"workspace_id", delete_node.workspace_id},
                                         {"node_type", delete_node.node_type},
                                         {"state", delete_node.state}}}},
          delete_correlation_id);

      append_entry("agent", "agent.action",
                   nlohmann::json{{"agent_id", "noise-agent"},
                                  {"action", nlohmann::json{{"type", "node.delete"}}},
                                  {"ok", true}});

      auto parse_event_stream_batch = [&](const nlohmann::json &input,
                                          const std::string &label,
                                          std::vector<nlohmann::json> *out_events,
                                          int64_t *next_cursor)
      {
        const auto response = BuildEventStreamQueryResponse(input, event_stream_deps);
        if (!response.ok)
        {
          fail(label + " failed: " + response.error);
        }
        nlohmann::json envelope;
        try
        {
          envelope = aw::util::ParseJsonOrThrow(response.payload);
        }
        catch (...)
        {
          fail(label + " returned invalid JSON");
        }
        if (!envelope.is_object() ||
            envelope.value("message_type", std::string()) != "query" ||
            envelope.value("name", std::string()) != "event.stream")
        {
          fail(label + " returned invalid event.stream envelope");
        }
        if (!envelope.contains("payload") || !envelope.at("payload").is_object())
        {
          fail(label + " missing payload");
        }
        const auto &payload = envelope.at("payload");
        if (!payload.value("ok", false) ||
            payload.value("include_world_events", false) != input.value("include_world_events", true) ||
            payload.value("include_agent_events", false) != input.value("include_agent_events", true))
        {
          fail(label + " include flags mismatch");
        }
        if (!payload.contains("events") || !payload.at("events").is_array())
        {
          fail(label + " missing events array");
        }
        if (payload.value("audit_log_path", std::string()) != audit_cfg.log_path.string() ||
            !payload.value("audit_log_user_managed", false))
        {
          fail(label + " audit log metadata mismatch");
        }
        if (out_events)
        {
          out_events->clear();
          for (const auto &entry : payload.at("events"))
          {
            out_events->push_back(entry);
          }
        }
        if (next_cursor)
        {
          *next_cursor = payload.value("next_cursor", -1ll);
        }
      };

      std::vector<nlohmann::json> first_batch;
      int64_t first_next_cursor = 0;
      parse_event_stream_batch(
          nlohmann::json{{"cursor", 0},
                         {"limit", 2},
                         {"include_world_events", true},
                         {"include_agent_events", false},
                         {"include_user_events", false},
                         {"include_collab_events", false}},
          "event stream first batch",
          &first_batch,
          &first_next_cursor);
      if (first_batch.size() != 2)
      {
        fail("expected exactly two event-stream entries in first batch");
      }

      std::vector<nlohmann::json> second_batch;
      int64_t second_next_cursor = first_next_cursor;
      parse_event_stream_batch(
          nlohmann::json{{"cursor", first_next_cursor},
                         {"limit", 10},
                         {"include_world_events", true},
                         {"include_agent_events", false},
                         {"include_user_events", false},
                         {"include_collab_events", false}},
          "event stream second batch",
          &second_batch,
          &second_next_cursor);
      if (second_batch.size() != 4)
      {
        fail("expected exactly four remaining event-stream entries in second batch");
      }
      if (second_next_cursor <= first_next_cursor)
      {
        fail("second batch cursor did not advance");
      }

      for (const auto &event : first_batch)
      {
        if (!event.is_object() || !event.contains("entry") || !integrations::IsWorldEvent(event.at("entry")))
        {
          fail("first batch contained non-world event");
        }
      }
      for (const auto &event : second_batch)
      {
        if (!event.is_object() || !event.contains("entry") || !integrations::IsWorldEvent(event.at("entry")))
        {
          fail("second batch contained non-world event");
        }
      }

      auto envelope_payload = [&](const nlohmann::json &event) -> const nlohmann::json &
      {
        return event.at("entry").at("payload");
      };
      auto result_payload = [&](const nlohmann::json &event) -> const nlohmann::json &
      {
        return event.at("entry").at("payload").at("payload").at("result");
      };

      const auto all_action_types = std::vector<std::string>{
          result_payload(first_batch.at(0)).at("action_type").get<std::string>(),
          result_payload(first_batch.at(1)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(0)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(1)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(2)).at("action_type").get<std::string>(),
          result_payload(second_batch.at(3)).at("action_type").get<std::string>(),
      };
      if (std::count(all_action_types.begin(), all_action_types.end(), "node.create") != 3 ||
          std::count(all_action_types.begin(), all_action_types.end(), "edge.create") != 1 ||
          std::count(all_action_types.begin(), all_action_types.end(), "node.update") != 1 ||
          std::count(all_action_types.begin(), all_action_types.end(), "node.delete") != 1)
      {
        fail("unexpected vnext action types observed in event batches");
      }

      std::vector<const nlohmann::json *> all_events;
      all_events.reserve(first_batch.size() + second_batch.size());
      for (const auto &event : first_batch)
      {
        all_events.push_back(&event);
      }
      for (const auto &event : second_batch)
      {
        all_events.push_back(&event);
      }

      auto find_event = [&](const std::string &action_type,
                            const std::string &title,
                            const std::string &node_id) -> const nlohmann::json *
      {
        for (const auto *event : all_events)
        {
          if (!event ||
              !event->is_object() ||
              !event->contains("entry") ||
              !event->at("entry").contains("payload") ||
              !event->at("entry").at("payload").is_object())
          {
            continue;
          }
          const auto &payload = envelope_payload(*event);
          if (!payload.contains("payload") || !payload.at("payload").is_object())
          {
            continue;
          }
          if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object() ||
              payload.at("payload").at("result").value("action_type", std::string()) != action_type)
          {
            continue;
          }
          if (!title.empty())
          {
            if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
                payload.at("payload").at("action").value("title", std::string()) != title)
            {
              continue;
            }
          }
          if (!node_id.empty())
          {
            if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
                payload.at("payload").at("action").value("node_id", std::string()) != node_id)
            {
              continue;
            }
          }
          return event;
        }
        return nullptr;
      };

      for (const auto *event : all_events)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail("event stream payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("message_type", std::string()) != "event")
        {
          fail("event stream message_type mismatch");
        }
        if (payload.value("envelope_version", std::string()) != aw::engine::contracts::kEnvelopeVersion)
        {
          fail("event stream envelope_version mismatch");
        }
        if (payload.at("meta").value("source_method", std::string()) != "world.action.apply")
        {
          fail("event stream source_method mismatch");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object())
        {
          fail("event stream nested payload missing");
        }
        if (!payload.at("payload").value("ok", false))
        {
          fail("event stream ok flag mismatch");
        }
        if (!payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object())
        {
          fail("event stream action missing");
        }
        if (!payload.at("payload").contains("result") ||
            !payload.at("payload").at("result").is_object() ||
            payload.at("payload").at("result").value("contract_version", std::string()) != "vnext-1")
        {
          fail("event stream contract_version mismatch");
        }
        if (payload.at("payload").at("action").value("type", std::string()) !=
            payload.at("payload").at("result").value("action_type", std::string()))
        {
          fail("event stream action/result type mismatch");
        }
      }

      auto require_correlation = [&](const nlohmann::json *event,
                                     const std::string &expected,
                                     const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("correlation_id", std::string()) != expected)
        {
          fail(label + " event missing top-level correlation_id");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object() ||
            !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object() ||
            payload.at("payload").at("action").value("correlation_id", std::string()) != expected)
        {
          fail(label + " event action missing correlation_id");
        }
        if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object() ||
            payload.at("payload").at("result").value("correlation_id", std::string()) != expected)
        {
          fail(label + " event result missing correlation_id");
        }
      };

      auto require_causation = [&](const nlohmann::json *event,
                                   const std::string &expected,
                                   const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.value("causation_id", std::string()) != expected)
        {
          fail(label + " event causation_id mismatch");
        }
      };

      auto require_no_correlation = [&](const nlohmann::json *event,
                                        const std::string &label)
      {
        if (!event ||
            !event->is_object() ||
            !event->contains("entry") ||
            !event->at("entry").contains("payload") ||
            !event->at("entry").at("payload").is_object())
        {
          fail(label + " event payload missing");
        }
        const auto &payload = event->at("entry").at("payload");
        if (payload.contains("correlation_id"))
        {
          fail(label + " event unexpectedly had top-level correlation_id");
        }
        if (!payload.contains("payload") || !payload.at("payload").is_object() ||
            !payload.at("payload").contains("action") || !payload.at("payload").at("action").is_object())
        {
          fail(label + " event action missing");
        }
        if (payload.at("payload").at("action").contains("correlation_id"))
        {
          fail(label + " event action unexpectedly had correlation_id");
        }
        if (!payload.at("payload").contains("result") || !payload.at("payload").at("result").is_object())
        {
          fail(label + " event result missing");
        }
        if (payload.at("payload").at("result").contains("correlation_id"))
        {
          fail(label + " event result unexpectedly had correlation_id");
        }
      };

      const auto *alpha_event = find_event("node.create", "Alpha Pane", "");
      require_correlation(alpha_event, alpha_correlation_id, "alpha create");
      require_causation(alpha_event, alpha_command_id, "alpha create");

      const auto *beta_event = find_event("node.create", "Beta Pane", "");
      require_no_correlation(beta_event, "beta create");
      require_causation(beta_event, beta_command_id, "beta create");

      const auto *gamma_event = find_event("node.create", "Gamma Pane", "");
      require_no_correlation(gamma_event, "gamma create");
      require_causation(gamma_event, gamma_command_id, "gamma create");

      const auto *edge_event = find_event("edge.create", "", "");
      require_no_correlation(edge_event, "edge.create");
      require_causation(edge_event, edge_command_id, "edge.create");

      const auto *update_event = find_event("node.update", "", updated_second->node_id);
      require_correlation(update_event, update_correlation_id, "node.update");
      require_causation(update_event, update_command_id, "node.update");

      const nlohmann::json *delete_event = nullptr;
      for (const auto &event : second_batch)
      {
        if (event.is_object() &&
            event.contains("entry") &&
            event.at("entry").contains("payload") &&
            event.at("entry").at("payload").is_object() &&
            event.at("entry").at("payload").contains("payload") &&
            event.at("entry").at("payload").at("payload").is_object() &&
            event.at("entry").at("payload").at("payload").contains("result") &&
            event.at("entry").at("payload").at("payload").at("result").is_object() &&
            event.at("entry").at("payload").at("payload").at("result").value("action_type", std::string()) == "node.delete")
        {
          delete_event = &event;
          break;
        }
      }
      if (!delete_event)
      {
        fail("node.delete event-stream entry was not observed");
      }
      require_correlation(delete_event, delete_correlation_id, "node.delete");
      require_causation(delete_event, delete_command_id, "node.delete");
      const auto &delete_result = delete_event->at("entry").at("payload").at("payload").at("result");
      if (delete_result.value("deleted_node_id", std::string()) != deleted_node_id)
      {
        fail("node.delete event reported the wrong deleted_node_id");
      }
      if (!delete_result.contains("deleted_node") ||
          !delete_result.at("deleted_node").is_object() ||
          delete_result.at("deleted_node").value("node_type", std::string()) != "pane")
      {
        fail("node.delete event missing deleted_node pane metadata");
      }

      lines.push_back("workspace_id=" + workspace.workspace_id);
      lines.push_back("actions_log=" + audit_cfg.log_path.string());
      lines.push_back("first_batch_size=" + std::to_string(first_batch.size()));
      lines.push_back("second_batch_size=" + std::to_string(second_batch.size()));
      lines.push_back("first_next_cursor=" + std::to_string(first_next_cursor));
      lines.push_back("second_next_cursor=" + std::to_string(second_next_cursor));
      lines.push_back("final_state=" + updated_second->state);
      lines.push_back("deleted_node_id=" + deleted_node_id);
      lines.push_back("alpha_correlation_id=" + alpha_correlation_id);
      lines.push_back("update_correlation_id=" + update_correlation_id);
      lines.push_back("delete_correlation_id=" + delete_correlation_id);

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text;
    report_text += std::string("world_events_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    if (out_dir)
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        WriteTextFile(*out_dir / "world_events_selfcheck.txt", report_text, &write_err);
      }
      catch (...)
      {
      }
    }
    return ok;
  }

} // namespace aw::runner::shared

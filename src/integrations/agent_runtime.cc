#include "integrations/agent_runtime.h"

#include <algorithm>
#include <fstream>
#include <system_error>

#include "audit/action_log.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw::integrations
{
  namespace
  {

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t ch : u8)
      {
        out.push_back(static_cast<char>(ch));
      }
      return out;
    }

    bool IsEventByChannelOrKind(const nlohmann::json &entry,
                                const char *channel_name,
                                const char *kind_prefix)
    {
      if (!entry.is_object())
      {
        return false;
      }
      if (entry.contains("channel") && entry.at("channel").is_string())
      {
        if (entry.at("channel").get<std::string>() == channel_name)
        {
          return true;
        }
      }
      if (entry.contains("kind") && entry.at("kind").is_string())
      {
        const auto kind = entry.at("kind").get<std::string>();
        const std::string prefix(kind_prefix);
        if (kind.rfind(prefix, 0) == 0)
        {
          return true;
        }
      }
      return false;
    }

    void RewriteIdField(nlohmann::json *action,
                        const char *field,
                        const std::unordered_map<std::string, std::string> &id_map)
    {
      if (!action || !action->is_object())
      {
        return;
      }
      if (!action->contains(field) || !action->at(field).is_string())
      {
        return;
      }
      const auto old_id = action->at(field).get<std::string>();
      const auto it = id_map.find(old_id);
      if (it == id_map.end())
      {
        return;
      }
      (*action)[field] = it->second;
    }

  } // namespace

  AgentAuditConfig ParseAgentAuditConfig(const nlohmann::json &settings)
  {
    AgentAuditConfig config;
    config.log_path = util::GetActionsLogPath();
    if (!settings.is_object())
    {
      return config;
    }
    if (!settings.contains(kAgentAuditSettingsKey) ||
        !settings.at(kAgentAuditSettingsKey).is_object())
    {
      return config;
    }
    const auto &agent_settings = settings.at(kAgentAuditSettingsKey);
    if (agent_settings.contains(kAgentAuditLogPathKey) &&
        agent_settings.at(kAgentAuditLogPathKey).is_string())
    {
      const auto path_text = agent_settings.at(kAgentAuditLogPathKey).get<std::string>();
      if (!path_text.empty())
      {
        config.log_path = util::Utf8ToPath(path_text);
        config.user_managed_path = true;
      }
    }
    config.audit_state_reads = agent_settings.value(kAgentAuditStateReadsKey, false);
    config.audit_user_events = agent_settings.value(kAgentAuditUserEventsKey, false);
    config.audit_collab_events = agent_settings.value(kAgentAuditCollabEventsKey, false);
    return config;
  }

  void ApplyAgentAuditConfigToSettings(const AgentAuditConfig &config,
                                       nlohmann::json *settings)
  {
    if (!settings)
    {
      return;
    }
    if (!settings->is_object())
    {
      *settings = nlohmann::json::object();
    }
    nlohmann::json agent_settings = nlohmann::json::object();
    if (config.user_managed_path)
    {
      agent_settings[kAgentAuditLogPathKey] = PathToUtf8(config.log_path);
    }
    agent_settings[kAgentAuditStateReadsKey] = config.audit_state_reads;
    agent_settings[kAgentAuditUserEventsKey] = config.audit_user_events;
    agent_settings[kAgentAuditCollabEventsKey] = config.audit_collab_events;
    (*settings)[kAgentAuditSettingsKey] = std::move(agent_settings);
  }

  bool AppendAuditEntry(const AgentAuditConfig &config,
                        const nlohmann::json &entry,
                        std::string *error)
  {
    if (!entry.is_object())
    {
      if (error)
      {
        *error = "audit entry must be object";
      }
      return false;
    }

    // Default path uses the process-global logger to preserve append semantics.
    if (!config.user_managed_path && config.log_path == util::GetActionsLogPath())
    {
      audit::GlobalActionLog().Append(entry);
      return true;
    }

    util::EnsureDir(config.log_path.parent_path());
    std::ofstream out(config.log_path, std::ios::out | std::ios::app | std::ios::binary);
    if (!out.is_open())
    {
      if (error)
      {
        *error = "failed to open audit log path";
      }
      return false;
    }
    out << util::DumpCanonical(entry) << "\n";
    if (!out.good())
    {
      if (error)
      {
        *error = "failed to append audit log entry";
      }
      return false;
    }
    return true;
  }

  bool ReadAuditEvents(const AgentAuditConfig &config,
                       const AgentEventReadOptions &options,
                       std::vector<AgentAuditEvent> *out_events,
                       int64_t *next_cursor,
                       std::string *error)
  {
    if (!out_events || !next_cursor)
    {
      if (error)
      {
        *error = "out_events/next_cursor must be provided";
      }
      return false;
    }
    out_events->clear();
    *next_cursor = std::max<int64_t>(0, options.cursor);

    std::error_code ec;
    if (!std::filesystem::exists(config.log_path, ec) || ec)
    {
      return true;
    }

    std::ifstream in(config.log_path, std::ios::in | std::ios::binary);
    if (!in.is_open())
    {
      if (error)
      {
        *error = "failed to open audit log path for read";
      }
      return false;
    }

    const int limit = std::clamp(options.limit, 1, 1000);
    int64_t line_no = 0;
    std::string line;
    while (std::getline(in, line))
    {
      line_no += 1;
      *next_cursor = line_no;
      if (line_no <= options.cursor)
      {
        continue;
      }

      nlohmann::json parsed;
      try
      {
        parsed = util::ParseJsonStrict(line);
      }
      catch (...)
      {
        continue;
      }

      bool include = false;
      if (options.include_agent && IsAgentEvent(parsed))
      {
        include = true;
      }
      if (!include && options.include_user && IsUserEvent(parsed))
      {
        include = true;
      }
      if (!include && options.include_collab && IsCollabEvent(parsed))
      {
        include = true;
      }
      if (!include && options.include_world && IsWorldEvent(parsed))
      {
        include = true;
      }
      if (!include)
      {
        continue;
      }

      AgentAuditEvent event;
      event.seq = line_no;
      event.entry = std::move(parsed);
      out_events->push_back(std::move(event));
      if (static_cast<int>(out_events->size()) >= limit)
      {
        break;
      }
    }
    return true;
  }

  bool IsAgentEvent(const nlohmann::json &entry)
  {
    return IsEventByChannelOrKind(entry, "agent", "agent.");
  }

  bool IsUserEvent(const nlohmann::json &entry)
  {
    return IsEventByChannelOrKind(entry, "user", "user.");
  }

  bool IsCollabEvent(const nlohmann::json &entry)
  {
    return IsEventByChannelOrKind(entry, "collab", "collab.");
  }

  bool IsWorldEvent(const nlohmann::json &entry)
  {
    return IsEventByChannelOrKind(entry, "world", "world.");
  }

  void RewriteActionIdsForReplay(nlohmann::json *action, const ReplayIdMap &id_map)
  {
    if (!action || !action->is_object())
    {
      return;
    }
    RewriteIdField(action, "node_id", id_map.node_ids);
    RewriteIdField(action, "from_node_id", id_map.node_ids);
    RewriteIdField(action, "to_node_id", id_map.node_ids);
    RewriteIdField(action, "parent_node_id", id_map.node_ids);
    RewriteIdField(action, "edge_id", id_map.edge_ids);
  }

} // namespace aw::integrations

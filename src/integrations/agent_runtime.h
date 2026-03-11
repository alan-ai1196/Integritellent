#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::integrations
{

  inline constexpr const char *kAgentAuditSettingsKey = "agent_audit";
  inline constexpr const char *kAgentAuditLogPathKey = "log_path";
  inline constexpr const char *kAgentAuditStateReadsKey = "audit_state_reads";
  inline constexpr const char *kAgentAuditUserEventsKey = "audit_user_events";
  inline constexpr const char *kAgentAuditCollabEventsKey = "audit_collab_events";

  struct AgentAuditConfig
  {
    std::filesystem::path log_path;
    bool user_managed_path = false;
    bool audit_state_reads = false;
    bool audit_user_events = false;
    bool audit_collab_events = false;
  };

  struct AgentEventReadOptions
  {
    int64_t cursor = 0;
    int limit = 100;
    bool include_agent = true;
    bool include_user = false;
    bool include_collab = false;
    bool include_vnext = false;
  };

  struct AgentAuditEvent
  {
    int64_t seq = 0;
    nlohmann::json entry = nlohmann::json::object();
  };

  struct ReplayIdMap
  {
    std::unordered_map<std::string, std::string> node_ids;
    std::unordered_map<std::string, std::string> edge_ids;
  };

  AgentAuditConfig ParseAgentAuditConfig(const nlohmann::json &settings);
  void ApplyAgentAuditConfigToSettings(const AgentAuditConfig &config,
                                       nlohmann::json *settings);

  bool AppendAuditEntry(const AgentAuditConfig &config,
                        const nlohmann::json &entry,
                        std::string *error);

  bool ReadAuditEvents(const AgentAuditConfig &config,
                       const AgentEventReadOptions &options,
                       std::vector<AgentAuditEvent> *out_events,
                       int64_t *next_cursor,
                       std::string *error);

  bool IsAgentEvent(const nlohmann::json &entry);
  bool IsUserEvent(const nlohmann::json &entry);
  bool IsCollabEvent(const nlohmann::json &entry);
  bool IsVnextEvent(const nlohmann::json &entry);

  // Rewrites node/edge identifiers in an action payload by applying replay maps.
  void RewriteActionIdsForReplay(nlohmann::json *action, const ReplayIdMap &id_map);

} // namespace aw::integrations

#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  enum class DiscoverySubjectKind
  {
    kCapability,
    kPlugin,
  };

  enum class DiscoverySummaryTag
  {
    kPolicyFiltered,
    kSettingsReadDenied,
    kSettingsNormalized,
  };

  enum class DiscoveryWarningCode
  {
    kCapabilityPolicyFiltered,
    kPluginPermissionBlocked,
    kPluginSettingsReadDenied,
    kPluginSettingsNormalized,
  };

  std::string_view DiscoverySubjectKindToString(DiscoverySubjectKind kind);
  bool TryParseDiscoverySubjectKind(std::string_view raw,
                                    DiscoverySubjectKind *out);
  std::string_view DiscoverySummaryTagToString(DiscoverySummaryTag tag);
  bool TryParseDiscoverySummaryTag(std::string_view raw,
                                   DiscoverySummaryTag *out);
  std::string_view DiscoveryWarningCodeToString(DiscoveryWarningCode code);
  bool TryParseDiscoveryWarningCode(std::string_view raw,
                                    DiscoveryWarningCode *out);
  std::string_view DiscoveryWarningDefaultMessage(DiscoveryWarningCode code);

  enum class DiscoveryWarningSeverity
  {
    kInfo,
    kWarning,
    kError,
  };

  std::string_view DiscoveryWarningSeverityToString(DiscoveryWarningSeverity severity);
  bool ParseDiscoveryWarningSeverity(std::string_view raw,
                                     DiscoveryWarningSeverity *out);

  struct DiscoveryWarning
  {
    std::string code;
    DiscoveryWarningSeverity severity = DiscoveryWarningSeverity::kInfo;
    std::string message;
    int count = 0;
    std::vector<std::string> subject_refs;
    std::optional<std::string> hint;
  };

  struct DiscoveryReport
  {
    DiscoverySubjectKind subject_kind = DiscoverySubjectKind::kCapability;
    int total_count = 0;
    int returned_count = 0;
    int visible_count = 0;
    int hidden_count = 0;
    int policy_filtered_count = 0;
    int compatibility_filtered_count = 0;
    int provider_filtered_count = 0;
    int scope_filtered_count = 0;
    int env_filtered_count = 0;
    int search_filtered_count = 0;
    int deprecated_count = 0;
    int disabled_count = 0;
    std::vector<DiscoveryWarning> warnings;
    std::vector<std::string> summary_tags;
    nlohmann::json subject_specific = nlohmann::json::object();
  };

  void AddDiscoverySummaryTag(DiscoveryReport *report,
                              DiscoverySummaryTag tag);
  DiscoveryWarning BuildDiscoveryWarning(DiscoveryWarningCode code,
                                         DiscoveryWarningSeverity severity,
                                         int count,
                                         std::vector<std::string> subject_refs = {},
                                         std::optional<std::string> hint = std::nullopt);

  bool ValidateDiscoveryWarning(const DiscoveryWarning &warning, std::string *error);
  bool ValidateDiscoveryReport(const DiscoveryReport &report, std::string *error);
  bool ParseDiscoveryWarning(const nlohmann::json &input,
                             DiscoveryWarning *out,
                             std::string *error);
  bool ParseDiscoveryReport(const nlohmann::json &input,
                            DiscoveryReport *out,
                            std::string *error);
  nlohmann::json DiscoveryWarningToJson(const DiscoveryWarning &warning);
  nlohmann::json DiscoveryReportToJson(const DiscoveryReport &report);
  nlohmann::json BuildDiscoveryResultJson(const nlohmann::json &items,
                                          const DiscoveryReport &report);

} // namespace aw::engine::contracts

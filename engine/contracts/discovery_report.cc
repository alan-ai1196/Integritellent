#include "contracts/discovery_report.h"

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace aw::engine::contracts
{

  std::string_view DiscoverySubjectKindToString(DiscoverySubjectKind kind)
  {
    switch (kind)
    {
    case DiscoverySubjectKind::kPlugin:
      return "plugin";
    case DiscoverySubjectKind::kCapability:
    default:
      return "capability";
    }
  }

  bool TryParseDiscoverySubjectKind(std::string_view raw,
                                    DiscoverySubjectKind *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "capability")
    {
      *out = DiscoverySubjectKind::kCapability;
      return true;
    }
    if (raw == "plugin")
    {
      *out = DiscoverySubjectKind::kPlugin;
      return true;
    }
    return false;
  }

  std::string_view DiscoverySummaryTagToString(DiscoverySummaryTag tag)
  {
    switch (tag)
    {
    case DiscoverySummaryTag::kSettingsReadDenied:
      return "settings_read_denied";
    case DiscoverySummaryTag::kSettingsNormalized:
      return "settings_normalized";
    case DiscoverySummaryTag::kPolicyFiltered:
    default:
      return "policy_filtered";
    }
  }

  std::string_view DiscoveryWarningCodeToString(DiscoveryWarningCode code)
  {
    switch (code)
    {
    case DiscoveryWarningCode::kPluginPermissionBlocked:
      return "plugin.permission_blocked";
    case DiscoveryWarningCode::kPluginSettingsReadDenied:
      return "plugin.settings_read_denied";
    case DiscoveryWarningCode::kPluginSettingsNormalized:
      return "plugin.settings_normalized";
    case DiscoveryWarningCode::kCapabilityPolicyFiltered:
    default:
      return "capability.policy_filtered";
    }
  }

  std::string_view DiscoveryWarningDefaultMessage(DiscoveryWarningCode code)
  {
    switch (code)
    {
    case DiscoveryWarningCode::kPluginPermissionBlocked:
      return "Some plugin surfaces were filtered by policy.";
    case DiscoveryWarningCode::kPluginSettingsReadDenied:
      return "Some plugin settings schemas were hidden because settings read was denied.";
    case DiscoveryWarningCode::kPluginSettingsNormalized:
      return "Some plugin settings were normalized to manifest defaults.";
    case DiscoveryWarningCode::kCapabilityPolicyFiltered:
    default:
      return "Some capability descriptors were filtered by policy.";
    }
  }

  std::string_view DiscoveryWarningSeverityToString(DiscoveryWarningSeverity severity)
  {
    switch (severity)
    {
    case DiscoveryWarningSeverity::kWarning:
      return "warning";
    case DiscoveryWarningSeverity::kError:
      return "error";
    case DiscoveryWarningSeverity::kInfo:
    default:
      return "info";
    }
  }

  bool ParseDiscoveryWarningSeverity(std::string_view raw,
                                     DiscoveryWarningSeverity *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "info")
    {
      *out = DiscoveryWarningSeverity::kInfo;
      return true;
    }
    if (raw == "warning")
    {
      *out = DiscoveryWarningSeverity::kWarning;
      return true;
    }
    if (raw == "error")
    {
      *out = DiscoveryWarningSeverity::kError;
      return true;
    }
    return false;
  }

  void AddDiscoverySummaryTag(DiscoveryReport *report,
                              DiscoverySummaryTag tag)
  {
    if (!report)
    {
      return;
    }
    const auto value = std::string(DiscoverySummaryTagToString(tag));
    if (std::find(report->summary_tags.begin(), report->summary_tags.end(), value) == report->summary_tags.end())
    {
      report->summary_tags.push_back(value);
    }
  }

  DiscoveryWarning BuildDiscoveryWarning(DiscoveryWarningCode code,
                                         DiscoveryWarningSeverity severity,
                                         int count,
                                         std::vector<std::string> subject_refs,
                                         std::optional<std::string> hint)
  {
    DiscoveryWarning warning;
    warning.code = std::string(DiscoveryWarningCodeToString(code));
    warning.severity = severity;
    warning.message = std::string(DiscoveryWarningDefaultMessage(code));
    warning.count = count;
    warning.subject_refs = std::move(subject_refs);
    warning.hint = std::move(hint);
    return warning;
  }

  bool ValidateDiscoveryWarning(const DiscoveryWarning &warning, std::string *error)
  {
    if (warning.code.empty() || warning.message.empty())
    {
      if (error)
      {
        *error = "discovery warning code and message are required";
      }
      return false;
    }
    if (warning.count < 0)
    {
      if (error)
      {
        *error = "discovery warning count must be non-negative";
      }
      return false;
    }
    return true;
  }

  bool ParseDiscoveryWarning(const nlohmann::json &input,
                             DiscoveryWarning *out,
                             std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "discovery warning output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "discovery warning must be object";
      }
      return false;
    }
    DiscoveryWarning warning;
    warning.code = input.value("code", std::string());
    const auto severity_raw = input.value("severity", std::string("info"));
    if (!ParseDiscoveryWarningSeverity(severity_raw, &warning.severity))
    {
      if (error)
      {
        *error = "discovery warning severity must be info|warning|error";
      }
      return false;
    }
    warning.message = input.value("message", std::string());
    warning.count = input.value("count", 0);
    if (input.contains("subject_refs") && input.at("subject_refs").is_array())
    {
      for (const auto &entry : input.at("subject_refs"))
      {
        if (entry.is_string())
        {
          warning.subject_refs.push_back(entry.get<std::string>());
        }
      }
    }
    if (input.contains("hint") && input.at("hint").is_string())
    {
      warning.hint = input.at("hint").get<std::string>();
    }
    if (!ValidateDiscoveryWarning(warning, error))
    {
      return false;
    }
    *out = std::move(warning);
    return true;
  }

  bool ValidateDiscoveryReport(const DiscoveryReport &report, std::string *error)
  {
    const auto counts = std::vector<int>{
        report.total_count,
        report.returned_count,
        report.visible_count,
        report.hidden_count,
        report.policy_filtered_count,
        report.compatibility_filtered_count,
        report.provider_filtered_count,
        report.scope_filtered_count,
        report.env_filtered_count,
        report.search_filtered_count,
        report.deprecated_count,
        report.disabled_count,
    };
    if (std::any_of(counts.begin(), counts.end(), [](int value) { return value < 0; }))
    {
      if (error)
      {
        *error = "discovery report counts must be non-negative";
      }
      return false;
    }
    if (!report.subject_specific.is_object())
    {
      if (error)
      {
        *error = "discovery report subject_specific must be object";
      }
      return false;
    }
    std::unordered_set<std::string> warning_codes;
    for (const auto &warning : report.warnings)
    {
      if (!ValidateDiscoveryWarning(warning, error))
      {
        return false;
      }
      if (!warning_codes.insert(warning.code).second)
      {
        if (error)
        {
          *error = "discovery warning codes must be unique";
        }
        return false;
      }
    }
    return true;
  }

  bool ParseDiscoveryReport(const nlohmann::json &input,
                            DiscoveryReport *out,
                            std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "discovery report output is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "discovery report must be object";
      }
      return false;
    }
    DiscoveryReport report;
    const auto subject_kind_raw = input.value("subject_kind", std::string());
    if (!TryParseDiscoverySubjectKind(subject_kind_raw, &report.subject_kind))
    {
      if (error)
      {
        *error = "discovery report subject_kind invalid";
      }
      return false;
    }
    report.total_count = input.value("total_count", 0);
    report.returned_count = input.value("returned_count", 0);
    report.visible_count = input.value("visible_count", 0);
    report.hidden_count = input.value("hidden_count", 0);
    report.policy_filtered_count = input.value("policy_filtered_count", 0);
    report.compatibility_filtered_count = input.value("compatibility_filtered_count", 0);
    report.provider_filtered_count = input.value("provider_filtered_count", 0);
    report.scope_filtered_count = input.value("scope_filtered_count", 0);
    report.env_filtered_count = input.value("env_filtered_count", 0);
    report.search_filtered_count = input.value("search_filtered_count", 0);
    report.deprecated_count = input.value("deprecated_count", 0);
    report.disabled_count = input.value("disabled_count", 0);
    if (input.contains("warnings") && input.at("warnings").is_array())
    {
      for (const auto &entry : input.at("warnings"))
      {
        DiscoveryWarning warning;
        if (!ParseDiscoveryWarning(entry, &warning, error))
        {
          return false;
        }
        report.warnings.push_back(std::move(warning));
      }
    }
    if (input.contains("summary_tags") && input.at("summary_tags").is_array())
    {
      for (const auto &entry : input.at("summary_tags"))
      {
        if (entry.is_string())
        {
          report.summary_tags.push_back(entry.get<std::string>());
        }
      }
    }
    if (input.contains("subject_specific") && input.at("subject_specific").is_object())
    {
      report.subject_specific = input.at("subject_specific");
    }
    if (!ValidateDiscoveryReport(report, error))
    {
      return false;
    }
    *out = std::move(report);
    return true;
  }

  nlohmann::json DiscoveryWarningToJson(const DiscoveryWarning &warning)
  {
    return nlohmann::json{
        {"code", warning.code},
        {"severity", std::string(DiscoveryWarningSeverityToString(warning.severity))},
        {"message", warning.message},
        {"count", warning.count},
        {"subject_refs", warning.subject_refs},
        {"hint", warning.hint ? nlohmann::json(*warning.hint) : nlohmann::json(nullptr)},
    };
  }

  nlohmann::json DiscoveryReportToJson(const DiscoveryReport &report)
  {
    nlohmann::json warnings = nlohmann::json::array();
    for (const auto &warning : report.warnings)
    {
      warnings.push_back(DiscoveryWarningToJson(warning));
    }
    return nlohmann::json{
        {"subject_kind", std::string(DiscoverySubjectKindToString(report.subject_kind))},
        {"total_count", report.total_count},
        {"returned_count", report.returned_count},
        {"visible_count", report.visible_count},
        {"hidden_count", report.hidden_count},
        {"policy_filtered_count", report.policy_filtered_count},
        {"compatibility_filtered_count", report.compatibility_filtered_count},
        {"provider_filtered_count", report.provider_filtered_count},
        {"scope_filtered_count", report.scope_filtered_count},
        {"env_filtered_count", report.env_filtered_count},
        {"search_filtered_count", report.search_filtered_count},
        {"deprecated_count", report.deprecated_count},
        {"disabled_count", report.disabled_count},
        {"warnings", warnings},
        {"summary_tags", report.summary_tags},
        {"subject_specific", report.subject_specific},
    };
  }

  nlohmann::json BuildDiscoveryResultJson(const nlohmann::json &items,
                                          const DiscoveryReport &report)
  {
    return nlohmann::json{
        {"ok", true},
        {"items", items},
        {"report", DiscoveryReportToJson(report)},
    };
  }

} // namespace aw::engine::contracts

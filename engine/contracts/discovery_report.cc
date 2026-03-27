#include "contracts/discovery_report.h"

#include <algorithm>

namespace aw::engine::contracts
{

  bool ValidateDiscoveryWarning(const DiscoveryWarning &warning, std::string *error)
  {
    if (warning.code.empty() || warning.severity.empty() || warning.message.empty())
    {
      if (error)
      {
        *error = "discovery warning code, severity, and message are required";
      }
      return false;
    }
    if (warning.severity != "info" &&
        warning.severity != "warning" &&
        warning.severity != "error")
    {
      if (error)
      {
        *error = "discovery warning severity must be info|warning|error";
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

  bool ValidateDiscoveryReport(const DiscoveryReport &report, std::string *error)
  {
    if (report.subject_kind.empty())
    {
      if (error)
      {
        *error = "discovery report subject_kind is required";
      }
      return false;
    }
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
    for (const auto &warning : report.warnings)
    {
      if (!ValidateDiscoveryWarning(warning, error))
      {
        return false;
      }
    }
    return true;
  }

  nlohmann::json DiscoveryWarningToJson(const DiscoveryWarning &warning)
  {
    return nlohmann::json{
        {"code", warning.code},
        {"severity", warning.severity},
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
        {"subject_kind", report.subject_kind},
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

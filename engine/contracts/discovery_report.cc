#include "contracts/discovery_report.h"
#include "contracts/parse_semantics.h"

#include <algorithm>
#include <string_view>
#include <unordered_set>

namespace aw::engine::contracts
{

  namespace
  {

    template <typename EnumT, typename TryParseFn>
    bool ParseEnumStringField(const nlohmann::json &input,
                              std::string_view key,
                              std::string_view field_label,
                              bool required,
                              EnumT default_value,
                              TryParseFn try_parse,
                              std::string_view expected,
                              EnumT *out,
                              std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = std::string(field_label) + " output is null";
        }
        return false;
      }

      std::string raw;
      const auto state = ReadContractStringField(input, key, &raw);
      if (state == ContractStringFieldState::kMissing)
      {
        if (required)
        {
          SetContractParseError(error, field_label, state, expected);
          return false;
        }
        *out = default_value;
        return true;
      }
      if (state != ContractStringFieldState::kValid)
      {
        SetContractParseError(error, field_label, state, expected);
        return false;
      }
      if (!try_parse(raw, out))
      {
        SetContractParseError(error, field_label, ContractStringFieldState::kInvalid, expected);
        return false;
      }
      return true;
    }

    bool ParseNonNegativeIntField(const nlohmann::json &input,
                                  std::string_view key,
                                  int fallback,
                                  int *out,
                                  std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = std::string(key) + " output is null";
        }
        return false;
      }
      const auto it = input.find(std::string(key));
      if (it == input.end())
      {
        *out = fallback;
        return true;
      }
      if (!it->is_number_integer())
      {
        if (error)
        {
          *error = std::string(key) + " invalid; expected non-negative integer";
        }
        return false;
      }
      *out = it->get<int>();
      if (*out < 0)
      {
        if (error)
        {
          *error = std::string(key) + " invalid; expected non-negative integer";
        }
        return false;
      }
      return true;
    }

  } // namespace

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

  bool TryParseDiscoverySummaryTag(std::string_view raw,
                                   DiscoverySummaryTag *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "policy_filtered")
    {
      *out = DiscoverySummaryTag::kPolicyFiltered;
      return true;
    }
    if (raw == "settings_read_denied")
    {
      *out = DiscoverySummaryTag::kSettingsReadDenied;
      return true;
    }
    if (raw == "settings_normalized")
    {
      *out = DiscoverySummaryTag::kSettingsNormalized;
      return true;
    }
    return false;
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

  bool TryParseDiscoveryWarningCode(std::string_view raw,
                                    DiscoveryWarningCode *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "capability.policy_filtered")
    {
      *out = DiscoveryWarningCode::kCapabilityPolicyFiltered;
      return true;
    }
    if (raw == "plugin.permission_blocked")
    {
      *out = DiscoveryWarningCode::kPluginPermissionBlocked;
      return true;
    }
    if (raw == "plugin.settings_read_denied")
    {
      *out = DiscoveryWarningCode::kPluginSettingsReadDenied;
      return true;
    }
    if (raw == "plugin.settings_normalized")
    {
      *out = DiscoveryWarningCode::kPluginSettingsNormalized;
      return true;
    }
    return false;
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

    DiscoveryWarningCode code = DiscoveryWarningCode::kCapabilityPolicyFiltered;
    if (!TryParseDiscoveryWarningCode(warning.code, &code))
    {
      if (error)
      {
        *error = "discovery warning code invalid; expected canonical warning code";
      }
      return false;
    }

    const auto expected_message = DiscoveryWarningDefaultMessage(code);
    if (warning.message != expected_message)
    {
      if (error)
      {
        *error = "discovery warning message invalid; expected canonical message for code";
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
    DiscoveryWarningCode warning_code = DiscoveryWarningCode::kCapabilityPolicyFiltered;
    if (!ParseEnumStringField(input,
                              "code",
                              "warning.code",
                              true,
                              DiscoveryWarningCode::kCapabilityPolicyFiltered,
                              TryParseDiscoveryWarningCode,
                              "capability.policy_filtered|plugin.permission_blocked|plugin.settings_read_denied|plugin.settings_normalized",
                              &warning_code,
                              error))
    {
      return false;
    }
    warning.code = std::string(DiscoveryWarningCodeToString(warning_code));

    if (!ParseEnumStringField(input,
                              "severity",
                              "warning.severity",
                              false,
                              DiscoveryWarningSeverity::kInfo,
                              ParseDiscoveryWarningSeverity,
                              "info|warning|error",
                              &warning.severity,
                              error))
    {
      return false;
    }

    const auto default_message = std::string(DiscoveryWarningDefaultMessage(warning_code));
    std::string parsed_message;
    const auto message_state = ReadContractStringField(input, "message", &parsed_message);
    if (message_state == ContractStringFieldState::kMissing)
    {
      warning.message = default_message;
    }
    else if (message_state != ContractStringFieldState::kValid)
    {
      SetContractParseError(
          error,
          "warning.message",
          message_state,
          "canonical message for warning.code");
      return false;
    }
    else if (parsed_message != default_message)
    {
      SetContractParseError(
          error,
          "warning.message",
          ContractStringFieldState::kInvalid,
          "canonical message for warning.code");
      return false;
    }
    else
    {
      warning.message = std::move(parsed_message);
    }

    if (!ParseNonNegativeIntField(input, "count", 0, &warning.count, error))
    {
      return false;
    }

    if (input.contains("subject_refs"))
    {
      if (!input.at("subject_refs").is_array())
      {
        if (error)
        {
          *error = "warning.subject_refs invalid; expected array of strings";
        }
        return false;
      }
      for (const auto &entry : input.at("subject_refs"))
      {
        if (!entry.is_string())
        {
          if (error)
          {
            *error = "warning.subject_refs invalid; expected array of strings";
          }
          return false;
        }
        warning.subject_refs.push_back(entry.get<std::string>());
      }
    }

    if (input.contains("hint"))
    {
      const auto &hint_value = input.at("hint");
      if (hint_value.is_null())
      {
        warning.hint.reset();
      }
      else if (!hint_value.is_string())
      {
        if (error)
        {
          *error = "warning.hint invalid; expected string";
        }
        return false;
      }
      else
      {
        warning.hint = hint_value.get<std::string>();
      }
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

    std::unordered_set<std::string> summary_tags;
    for (const auto &tag : report.summary_tags)
    {
      DiscoverySummaryTag parsed = DiscoverySummaryTag::kPolicyFiltered;
      if (!TryParseDiscoverySummaryTag(tag, &parsed))
      {
        if (error)
        {
          *error = "discovery summary tag invalid; expected canonical summary tag";
        }
        return false;
      }
      const auto canonical = std::string(DiscoverySummaryTagToString(parsed));
      if (!summary_tags.insert(canonical).second)
      {
        if (error)
        {
          *error = "discovery summary tags must be unique";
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
    if (!ParseEnumStringField(input,
                              "subject_kind",
                              "discovery report subject_kind",
                              true,
                              DiscoverySubjectKind::kCapability,
                              TryParseDiscoverySubjectKind,
                              "capability|plugin",
                              &report.subject_kind,
                              error))
    {
      return false;
    }
    if (!ParseNonNegativeIntField(input, "total_count", 0, &report.total_count, error) ||
        !ParseNonNegativeIntField(input, "returned_count", 0, &report.returned_count, error) ||
        !ParseNonNegativeIntField(input, "visible_count", 0, &report.visible_count, error) ||
        !ParseNonNegativeIntField(input, "hidden_count", 0, &report.hidden_count, error) ||
        !ParseNonNegativeIntField(input, "policy_filtered_count", 0, &report.policy_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "compatibility_filtered_count", 0, &report.compatibility_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "provider_filtered_count", 0, &report.provider_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "scope_filtered_count", 0, &report.scope_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "env_filtered_count", 0, &report.env_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "search_filtered_count", 0, &report.search_filtered_count, error) ||
        !ParseNonNegativeIntField(input, "deprecated_count", 0, &report.deprecated_count, error) ||
        !ParseNonNegativeIntField(input, "disabled_count", 0, &report.disabled_count, error))
    {
      return false;
    }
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
    if (input.contains("summary_tags"))
    {
      if (!input.at("summary_tags").is_array())
      {
        if (error)
        {
          *error = "summary_tags invalid; expected array of canonical tags";
        }
        return false;
      }
      int index = 0;
      for (const auto &entry : input.at("summary_tags"))
      {
        std::string raw_tag;
        if (!entry.is_string())
        {
          if (error)
          {
            *error = "summary_tags[" + std::to_string(index) + "] invalid; expected canonical tag string";
          }
          return false;
        }
        raw_tag = entry.get<std::string>();
        if (raw_tag.empty())
        {
          if (error)
          {
            *error = "summary_tags[" + std::to_string(index) + "] empty; expected canonical tag string";
          }
          return false;
        }
        DiscoverySummaryTag tag = DiscoverySummaryTag::kPolicyFiltered;
        if (!TryParseDiscoverySummaryTag(raw_tag, &tag))
        {
          if (error)
          {
            *error = "summary_tags[" + std::to_string(index) + "] invalid; expected canonical summary tag";
          }
          return false;
        }
        AddDiscoverySummaryTag(&report, tag);
        ++index;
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

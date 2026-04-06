#include "contracts/capability_descriptor.h"
#include "contracts/parse_semantics.h"

#include <string_view>

namespace aw::engine::contracts
{
  namespace
  {
    std::string NormalizeBucketKey(std::string_view raw)
    {
      if (raw.empty())
      {
        return "unknown";
      }
      std::string out;
      out.reserve(raw.size());
      for (const auto ch : raw)
      {
        if (ch >= 'A' && ch <= 'Z')
        {
          out.push_back(static_cast<char>(ch - 'A' + 'a'));
          continue;
        }
        if (ch == ' ' || ch == '-')
        {
          out.push_back('_');
          continue;
        }
        out.push_back(static_cast<char>(ch));
      }
      return out;
    }

    std::vector<std::string> ParseStringArray(const nlohmann::json &input, const char *key,
                                              std::string *error)
    {
      std::vector<std::string> out;
      if (!input.contains(key))
      {
        return out;
      }
      if (!input.at(key).is_array())
      {
        if (error)
        {
          *error = std::string(key) + " must be an array";
        }
        return {};
      }
      for (const auto &entry : input.at(key))
      {
        if (!entry.is_string())
        {
          if (error)
          {
            *error = std::string(key) + " entries must be strings";
          }
          return {};
        }
        out.push_back(entry.get<std::string>());
      }
      return out;
    }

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

    bool ParseRequiredStringField(const nlohmann::json &input,
                                  std::string_view key,
                                  std::string *out,
                                  std::string *error)
    {
      std::string value;
      const auto state = ReadContractStringField(input, key, &value);
      if (state != ContractStringFieldState::kValid)
      {
        SetContractParseError(error, key, state, "non-empty string");
        return false;
      }
      if (out)
      {
        *out = std::move(value);
      }
      return true;
    }

  } // namespace

  std::string_view AuditLevelToString(AuditLevel value)
  {
    switch (value)
    {
    case AuditLevel::kNone:
      return "none";
    case AuditLevel::kFull:
      return "full";
    case AuditLevel::kRequired:
      return "required";
    case AuditLevel::kBasic:
    default:
      return "basic";
    }
  }

  bool TryParseAuditLevel(std::string_view raw, AuditLevel *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "none")
    {
      *out = AuditLevel::kNone;
      return true;
    }
    if (raw == "basic" || raw == "normal")
    {
      *out = AuditLevel::kBasic;
      return true;
    }
    if (raw == "full")
    {
      *out = AuditLevel::kFull;
      return true;
    }
    if (raw == "required")
    {
      *out = AuditLevel::kRequired;
      return true;
    }
    return false;
  }

  std::string_view ProviderKindToString(ProviderKind value)
  {
    switch (value)
    {
    case ProviderKind::kPlugin:
      return "plugin";
    case ProviderKind::kExternal:
      return "external";
    case ProviderKind::kWorkflow:
      return "workflow";
    case ProviderKind::kAgent:
      return "agent";
    case ProviderKind::kBuiltin:
    default:
      return "builtin";
    }
  }

  bool TryParseProviderKind(std::string_view raw, ProviderKind *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "builtin")
    {
      *out = ProviderKind::kBuiltin;
      return true;
    }
    if (raw == "plugin")
    {
      *out = ProviderKind::kPlugin;
      return true;
    }
    if (raw == "external")
    {
      *out = ProviderKind::kExternal;
      return true;
    }
    if (raw == "workflow")
    {
      *out = ProviderKind::kWorkflow;
      return true;
    }
    if (raw == "agent")
    {
      *out = ProviderKind::kAgent;
      return true;
    }
    return false;
  }

  std::string_view PersistenceModeToString(PersistenceMode value)
  {
    switch (value)
    {
    case PersistenceMode::kEphemeral:
      return "ephemeral";
    case PersistenceMode::kSession:
      return "session";
    case PersistenceMode::kPersistent:
      return "persistent";
    case PersistenceMode::kNone:
    default:
      return "none";
    }
  }

  bool TryParsePersistenceMode(std::string_view raw, PersistenceMode *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "none")
    {
      *out = PersistenceMode::kNone;
      return true;
    }
    if (raw == "ephemeral")
    {
      *out = PersistenceMode::kEphemeral;
      return true;
    }
    if (raw == "session")
    {
      *out = PersistenceMode::kSession;
      return true;
    }
    if (raw == "persistent")
    {
      *out = PersistenceMode::kPersistent;
      return true;
    }
    return false;
  }

  std::string_view QuotaScopeHintToString(QuotaScopeHint value)
  {
    switch (value)
    {
    case QuotaScopeHint::kWorkspace:
      return "workspace";
    case QuotaScopeHint::kEnv:
      return "env";
    case QuotaScopeHint::kPlugin:
      return "plugin";
    case QuotaScopeHint::kApp:
    default:
      return "app";
    }
  }

  bool TryParseQuotaScopeHint(std::string_view raw, QuotaScopeHint *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "app")
    {
      *out = QuotaScopeHint::kApp;
      return true;
    }
    if (raw == "workspace")
    {
      *out = QuotaScopeHint::kWorkspace;
      return true;
    }
    if (raw == "env")
    {
      *out = QuotaScopeHint::kEnv;
      return true;
    }
    if (raw == "plugin")
    {
      *out = QuotaScopeHint::kPlugin;
      return true;
    }
    return false;
  }

  std::string_view GcBehaviorToString(GcBehavior value)
  {
    switch (value)
    {
    case GcBehavior::kEligible:
      return "eligible";
    case GcBehavior::kProtected:
      return "protected";
    case GcBehavior::kPriority:
      return "priority";
    case GcBehavior::kNone:
    default:
      return "none";
    }
  }

  bool TryParseGcBehavior(std::string_view raw, GcBehavior *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "none")
    {
      *out = GcBehavior::kNone;
      return true;
    }
    if (raw == "eligible")
    {
      *out = GcBehavior::kEligible;
      return true;
    }
    if (raw == "protected")
    {
      *out = GcBehavior::kProtected;
      return true;
    }
    if (raw == "priority")
    {
      *out = GcBehavior::kPriority;
      return true;
    }
    return false;
  }

  std::string_view DeprecationStatusToString(DeprecationStatus value)
  {
    switch (value)
    {
    case DeprecationStatus::kDeprecated:
      return "deprecated";
    case DeprecationStatus::kDisabled:
      return "disabled";
    case DeprecationStatus::kActive:
    default:
      return "active";
    }
  }

  bool TryParseDeprecationStatus(std::string_view raw, DeprecationStatus *out)
  {
    if (!out)
    {
      return false;
    }
    if (raw == "active")
    {
      *out = DeprecationStatus::kActive;
      return true;
    }
    if (raw == "deprecated")
    {
      *out = DeprecationStatus::kDeprecated;
      return true;
    }
    if (raw == "disabled")
    {
      *out = DeprecationStatus::kDisabled;
      return true;
    }
    return false;
  }

  std::string CanonicalExecutionModeBucketKey(std::string_view raw)
  {
    return NormalizeBucketKey(raw);
  }

  std::string CanonicalSideEffectBucketKey(std::string_view raw)
  {
    return NormalizeBucketKey(raw);
  }

  bool ValidateCapabilityStorageProfile(const CapabilityStorageProfile &profile,
                                        std::string *error)
  {
    if (profile.persistence_mode != PersistenceMode::kNone && profile.allowed_classes.empty())
    {
      if (error)
      {
        *error = "storage_profile.allowed_classes required for non-none persistence_mode";
      }
      return false;
    }
    return true;
  }

  nlohmann::json CapabilityStorageProfileToJson(const CapabilityStorageProfile &profile)
  {
    return nlohmann::json{
        {"allowed_classes", profile.allowed_classes},
        {"persistence_mode", std::string(PersistenceModeToString(profile.persistence_mode))},
        {"expected_side_effects", profile.expected_side_effects},
        {"quota_scope_hint", std::string(QuotaScopeHintToString(profile.quota_scope_hint))},
        {"gc_behavior", std::string(GcBehaviorToString(profile.gc_behavior))},
    };
  }

  bool ParseCapabilityStorageProfile(const nlohmann::json &input,
                                     CapabilityStorageProfile *out,
                                     std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "storage profile output is null";
      }
      return false;
    }
    *out = CapabilityStorageProfile{};
    if (input.is_null())
    {
      return true;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "storage_profile must be an object";
      }
      return false;
    }
    out->allowed_classes = ParseStringArray(input, "allowed_classes", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "persistence_mode",
                              "storage_profile.persistence_mode",
                              false,
                              PersistenceMode::kNone,
                              TryParsePersistenceMode,
                              "none|ephemeral|session|persistent",
                              &out->persistence_mode,
                              error))
    {
      return false;
    }
    out->expected_side_effects = ParseStringArray(input, "expected_side_effects", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "quota_scope_hint",
                              "storage_profile.quota_scope_hint",
                              false,
                              QuotaScopeHint::kApp,
                              TryParseQuotaScopeHint,
                              "app|workspace|env|plugin",
                              &out->quota_scope_hint,
                              error))
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "gc_behavior",
                              "storage_profile.gc_behavior",
                              false,
                              GcBehavior::kNone,
                              TryParseGcBehavior,
                              "none|eligible|protected|priority",
                              &out->gc_behavior,
                              error))
    {
      return false;
    }
    return ValidateCapabilityStorageProfile(*out, error);
  }

  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error)
  {
    if (descriptor.capability_id.empty() ||
        descriptor.provider_id.empty() ||
        descriptor.display_name.empty())
    {
      if (error)
      {
        *error = "capability_id, provider_id, and display_name are required";
      }
      return false;
    }
    if (!ValidateCapabilityStorageProfile(descriptor.storage_profile, error))
    {
      return false;
    }
    if (!descriptor.ui_hints.is_object())
    {
      if (error)
      {
        *error = "ui_hints must be an object";
      }
      return false;
    }
    return true;
  }

  bool ParseCapabilityDescriptor(const nlohmann::json &input,
                                 CapabilityDescriptor *out,
                                 std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "output capability descriptor is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "capability descriptor must be an object";
      }
      return false;
    }

    CapabilityDescriptor descriptor;
    if (!ParseRequiredStringField(input, "capability_id", &descriptor.capability_id, error))
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "provider_kind",
                              "provider_kind",
                              true,
                              ProviderKind::kBuiltin,
                              TryParseProviderKind,
                              "builtin|plugin|external|workflow|agent",
                              &descriptor.provider_kind,
                              error))
    {
      return false;
    }
    if (!ParseRequiredStringField(input, "provider_id", &descriptor.provider_id, error))
    {
      return false;
    }
    if (!ParseRequiredStringField(input, "display_name", &descriptor.display_name, error))
    {
      return false;
    }
    descriptor.description = input.value("description", std::string());
    descriptor.category = input.value("category", std::string());
    descriptor.version = input.value("version", std::string("1.0"));
    descriptor.input_schema_ref = input.value("input_schema_ref", std::string());
    descriptor.output_schema_ref = input.value("output_schema_ref", std::string());
    descriptor.required_permissions = ParseStringArray(input, "required_permissions", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseEnumStringField(input,
                              "audit_level",
                              "audit_level",
                              false,
                              AuditLevel::kBasic,
                              TryParseAuditLevel,
                              "none|basic|normal|full|required",
                              &descriptor.audit_level,
                              error))
    {
      return false;
    }
    descriptor.policy_tags = ParseStringArray(input, "policy_tags", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.capability_refs = ParseStringArray(input, "capability_refs", error);
    if (error && !error->empty())
    {
      return false;
    }
    if (!ParseCapabilityStorageProfile(
            input.contains("storage_profile") ? input.at("storage_profile") : nlohmann::json::object(),
            &descriptor.storage_profile,
            error))
    {
      return false;
    }
    descriptor.side_effect_profile = ParseStringArray(input, "side_effect_profile", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.execution_modes = ParseStringArray(input, "execution_modes", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.env_requirements = ParseStringArray(input, "env_requirements", error);
    if (error && !error->empty())
    {
      return false;
    }
    descriptor.ui_hints = input.value("ui_hints", nlohmann::json::object());
    descriptor.documentation_ref = input.value("documentation_ref", std::string());
    descriptor.examples_ref = input.value("examples_ref", std::string());
    if (input.contains("source_manifest_ref") && input.at("source_manifest_ref").is_string())
    {
      descriptor.source_manifest_ref = input.at("source_manifest_ref").get<std::string>();
    }
    if (input.contains("source_builtin_metadata_ref") && input.at("source_builtin_metadata_ref").is_string())
    {
      descriptor.source_builtin_metadata_ref = input.at("source_builtin_metadata_ref").get<std::string>();
    }
    if (!ParseEnumStringField(input,
                              "deprecation_status",
                              "deprecation_status",
                              false,
                              DeprecationStatus::kActive,
                              TryParseDeprecationStatus,
                              "active|deprecated|disabled",
                              &descriptor.deprecation_status,
                              error))
    {
      return false;
    }

    *out = std::move(descriptor);
    return true;
  }

  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor)
  {
    return nlohmann::json{
        {"capability_id", descriptor.capability_id},
        {"provider_kind", std::string(ProviderKindToString(descriptor.provider_kind))},
        {"provider_id", descriptor.provider_id},
        {"display_name", descriptor.display_name},
        {"description", descriptor.description},
        {"category", descriptor.category},
        {"version", descriptor.version},
        {"input_schema_ref", descriptor.input_schema_ref},
        {"output_schema_ref", descriptor.output_schema_ref},
        {"required_permissions", descriptor.required_permissions},
        {"audit_level", std::string(AuditLevelToString(descriptor.audit_level))},
        {"policy_tags", descriptor.policy_tags},
        {"capability_refs", descriptor.capability_refs},
        {"storage_profile", CapabilityStorageProfileToJson(descriptor.storage_profile)},
        {"side_effect_profile", descriptor.side_effect_profile},
        {"execution_modes", descriptor.execution_modes},
        {"env_requirements", descriptor.env_requirements},
        {"ui_hints", descriptor.ui_hints},
        {"documentation_ref", descriptor.documentation_ref},
        {"examples_ref", descriptor.examples_ref},
        {"source_manifest_ref", descriptor.source_manifest_ref ? nlohmann::json(*descriptor.source_manifest_ref) : nlohmann::json(nullptr)},
        {"source_builtin_metadata_ref", descriptor.source_builtin_metadata_ref ? nlohmann::json(*descriptor.source_builtin_metadata_ref) : nlohmann::json(nullptr)},
        {"deprecation_status", std::string(DeprecationStatusToString(descriptor.deprecation_status))},
    };
  }

} // namespace aw::engine::contracts

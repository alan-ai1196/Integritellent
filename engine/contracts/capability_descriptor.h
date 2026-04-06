#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  enum class AuditLevel
  {
    kNone,
    kBasic,
    kFull,
    kRequired,
  };

  enum class ProviderKind
  {
    kBuiltin,
    kPlugin,
    kExternal,
    kWorkflow,
    kAgent,
  };

  enum class PersistenceMode
  {
    kNone,
    kEphemeral,
    kSession,
    kPersistent,
  };

  enum class QuotaScopeHint
  {
    kApp,
    kWorkspace,
    kEnv,
    kPlugin,
  };

  enum class GcBehavior
  {
    kNone,
    kEligible,
    kProtected,
    kPriority,
  };

  enum class DeprecationStatus
  {
    kActive,
    kDeprecated,
    kDisabled,
  };

  std::string_view AuditLevelToString(AuditLevel value);
  bool TryParseAuditLevel(std::string_view raw, AuditLevel *out);
  AuditLevel ParseAuditLevel(std::string_view raw,
                             AuditLevel fallback = AuditLevel::kBasic);

  std::string_view ProviderKindToString(ProviderKind value);
  bool TryParseProviderKind(std::string_view raw, ProviderKind *out);
  ProviderKind ParseProviderKind(std::string_view raw,
                                 ProviderKind fallback = ProviderKind::kBuiltin);

  std::string_view PersistenceModeToString(PersistenceMode value);
  bool TryParsePersistenceMode(std::string_view raw, PersistenceMode *out);
  PersistenceMode ParsePersistenceMode(std::string_view raw,
                                       PersistenceMode fallback = PersistenceMode::kNone);

  std::string_view QuotaScopeHintToString(QuotaScopeHint value);
  bool TryParseQuotaScopeHint(std::string_view raw, QuotaScopeHint *out);
  QuotaScopeHint ParseQuotaScopeHint(std::string_view raw,
                                     QuotaScopeHint fallback = QuotaScopeHint::kApp);

  std::string_view GcBehaviorToString(GcBehavior value);
  bool TryParseGcBehavior(std::string_view raw, GcBehavior *out);
  GcBehavior ParseGcBehavior(std::string_view raw,
                             GcBehavior fallback = GcBehavior::kNone);

  std::string_view DeprecationStatusToString(DeprecationStatus value);
  bool TryParseDeprecationStatus(std::string_view raw, DeprecationStatus *out);
  DeprecationStatus ParseDeprecationStatus(
      std::string_view raw,
      DeprecationStatus fallback = DeprecationStatus::kActive);

  std::string CanonicalExecutionModeBucketKey(std::string_view raw);
  std::string CanonicalSideEffectBucketKey(std::string_view raw);

  struct CapabilityStorageProfile
  {
    std::vector<std::string> allowed_classes;
    PersistenceMode persistence_mode = PersistenceMode::kNone;
    std::vector<std::string> expected_side_effects;
    QuotaScopeHint quota_scope_hint = QuotaScopeHint::kApp;
    GcBehavior gc_behavior = GcBehavior::kNone;
  };

  struct CapabilityDescriptor
  {
    std::string capability_id;
    ProviderKind provider_kind = ProviderKind::kBuiltin;
    std::string provider_id;
    std::string display_name;
    std::string description;
    std::string category;
    std::string version = "1.0";
    std::string input_schema_ref;
    std::string output_schema_ref;
    std::vector<std::string> required_permissions;
    AuditLevel audit_level = AuditLevel::kBasic;
    std::vector<std::string> policy_tags;
    std::vector<std::string> capability_refs;
    CapabilityStorageProfile storage_profile;
    std::vector<std::string> side_effect_profile;
    std::vector<std::string> execution_modes;
    std::vector<std::string> env_requirements;
    nlohmann::json ui_hints = nlohmann::json::object();
    std::string documentation_ref;
    std::string examples_ref;
    std::optional<std::string> source_manifest_ref;
    std::optional<std::string> source_builtin_metadata_ref;
    DeprecationStatus deprecation_status = DeprecationStatus::kActive;
  };

  bool ValidateCapabilityStorageProfile(const CapabilityStorageProfile &profile,
                                        std::string *error);
  nlohmann::json CapabilityStorageProfileToJson(const CapabilityStorageProfile &profile);
  bool ParseCapabilityStorageProfile(const nlohmann::json &input,
                                     CapabilityStorageProfile *out,
                                     std::string *error);
  bool ParseCapabilityDescriptor(const nlohmann::json &input,
                                 CapabilityDescriptor *out,
                                 std::string *error);
  bool ValidateCapabilityDescriptor(const CapabilityDescriptor &descriptor, std::string *error);
  nlohmann::json CapabilityDescriptorToJson(const CapabilityDescriptor &descriptor);

} // namespace aw::engine::contracts

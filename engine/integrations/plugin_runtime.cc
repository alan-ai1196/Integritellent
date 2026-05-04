#include "integrations/plugin_runtime.h"

#include "contracts/parse_semantics.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <unordered_set>

#include "util/fs.h"
#include "util/json.h"
#include "util/runtime_paths.h"

namespace aw::integrations
{
  namespace
  {

    bool IsValidPluginId(const std::string &plugin_id)
    {
      if (plugin_id.empty())
      {
        return false;
      }
      for (char ch : plugin_id)
      {
        const bool is_alpha = ch >= 'a' && ch <= 'z';
        const bool is_digit = ch >= '0' && ch <= '9';
        if (!(is_alpha || is_digit || ch == '.' || ch == '-'))
        {
          return false;
        }
      }
      return true;
    }

    bool IsValidRouteSegment(const std::string &value)
    {
      if (value.empty())
      {
        return false;
      }
      for (char ch : value)
      {
        const bool is_alpha = ch >= 'a' && ch <= 'z';
        const bool is_digit = ch >= '0' && ch <= '9';
        if (!(is_alpha || is_digit || ch == '-'))
        {
          return false;
        }
      }
      return true;
    }

    std::string NormalizeRoute(const std::string &raw)
    {
      if (raw.empty())
      {
        return "home";
      }
      std::string route;
      route.reserve(raw.size());
      for (char ch : raw)
      {
        if (ch >= 'A' && ch <= 'Z')
        {
          route.push_back(static_cast<char>(ch - 'A' + 'a'));
          continue;
        }
        route.push_back(ch);
      }
      while (!route.empty() && route.front() == '/')
      {
        route.erase(route.begin());
      }
      while (!route.empty() && route.back() == '/')
      {
        route.pop_back();
      }
      if (route.empty())
      {
        return "home";
      }
      size_t start = 0;
      while (start < route.size())
      {
        size_t slash = route.find('/', start);
        if (slash == std::string::npos)
        {
          slash = route.size();
        }
        const auto segment = route.substr(start, slash - start);
        if (segment.empty() || !IsValidRouteSegment(segment))
        {
          return "home";
        }
        if (slash == route.size())
        {
          break;
        }
        start = slash + 1;
      }
      return route;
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
      const auto state = engine::contracts::ReadContractStringField(input, key, &raw);
      if (state == engine::contracts::ContractStringFieldState::kMissing)
      {
        if (required)
        {
          engine::contracts::SetContractParseError(error, field_label, state, expected);
          return false;
        }
        *out = default_value;
        return true;
      }
      if (state != engine::contracts::ContractStringFieldState::kValid)
      {
        engine::contracts::SetContractParseError(error, field_label, state, expected);
        return false;
      }
      if (!try_parse(raw, out))
      {
        engine::contracts::SetContractParseError(
            error,
            field_label,
            engine::contracts::ContractStringFieldState::kInvalid,
            expected);
        return false;
      }
      return true;
    }

    bool ReadTextFile(const std::filesystem::path &path,
                      std::string *out,
                      std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "output buffer is null";
        }
        return false;
      }
      std::ifstream in(path, std::ios::in | std::ios::binary);
      if (!in.is_open())
      {
        if (error)
        {
          *error = "failed to open file: " + path.string();
        }
        return false;
      }
      in.seekg(0, std::ios::end);
      const auto end = in.tellg();
      if (end < 0)
      {
        if (error)
        {
          *error = "failed to read file size: " + path.string();
        }
        return false;
      }
      out->assign(static_cast<size_t>(end), '\0');
      in.seekg(0, std::ios::beg);
      in.read(out->data(), static_cast<std::streamsize>(out->size()));
      if (!in && !out->empty())
      {
        if (error)
        {
          *error = "failed to read file: " + path.string();
        }
        return false;
      }
      return true;
    }

    std::vector<std::string> ParseStringArray(const nlohmann::json &input,
                                              const char *key,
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

    struct NormalizedAuditProfile
    {
      bool required = false;
      std::string level = "basic";
    };

    bool ParseSettingsSchema(const nlohmann::json &settings_json,
                             const std::string &plugin_id,
                             const std::vector<std::string> &manifest_permissions,
                             const NormalizedAuditProfile &audit_profile,
                             const engine::contracts::CapabilityStorageProfile &storage_profile,
                             SettingsDescriptor *out,
                             std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "settings schema output is null";
        }
        return false;
      }
      out->settings_id.clear();
      out->plugin_id = plugin_id;
      out->schema_version = 1;
      out->fields.clear();
      out->defaults = nlohmann::json::object();
      out->migration_rules.clear();
      out->scopes_supported.clear();
      out->sensitive_fields.clear();
      out->required_permissions_read.clear();
      out->required_permissions_write.clear();
      out->audit_level_read = engine::contracts::AuditLevel::kBasic;
      out->audit_level_write = engine::contracts::AuditLevel::kBasic;
      out->storage_profile = storage_profile;
      out->export_policy = "manifest_only";
      out->policy_tags.clear();
      out->ui_hints = nlohmann::json::object();
      if (settings_json.is_null())
      {
        out->settings_id = plugin_id + ".settings";
        out->required_permissions_read = manifest_permissions;
        out->required_permissions_write = manifest_permissions;
        out->audit_level_read = engine::contracts::AuditLevel::kBasic;
        out->audit_level_write = audit_profile.required
                                     ? engine::contracts::AuditLevel::kRequired
                                     : engine::contracts::AuditLevel::kBasic;
        return true;
      }
      if (!settings_json.is_object())
      {
        if (error)
        {
          *error = "settings must be an object";
        }
        return false;
      }
      out->settings_id =
          settings_json.value("settings_id",
                              settings_json.value("schema_id", plugin_id + ".settings"));
      if (settings_json.contains("schema_version"))
      {
        if (!settings_json.at("schema_version").is_number_integer())
        {
          if (error)
          {
            *error = "settings.schema_version must be integer";
          }
          return false;
        }
        out->schema_version = std::max(1, settings_json.at("schema_version").get<int>());
      }
      out->defaults = settings_json.value("defaults", nlohmann::json::object());
      if (!out->defaults.is_object())
      {
        if (error)
        {
          *error = "settings.defaults must be an object";
        }
        return false;
      }
      out->ui_hints = settings_json.value("ui_hints", nlohmann::json::object());
      if (!out->ui_hints.is_object())
      {
        if (error)
        {
          *error = "settings.ui_hints must be an object";
        }
        return false;
      }
      out->migration_rules = ParseStringArray(settings_json, "migration_rules", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->scopes_supported = ParseStringArray(settings_json, "scopes_supported", error);
      if (error && !error->empty())
      {
        return false;
      }
      if (out->scopes_supported.empty())
      {
        out->scopes_supported = ParseStringArray(settings_json, "scope_support", error);
      }
      if (error && !error->empty())
      {
        return false;
      }
      out->sensitive_fields = ParseStringArray(settings_json, "sensitive_fields", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->required_permissions_read =
          ParseStringArray(settings_json, "required_permissions_read", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->required_permissions_write =
          ParseStringArray(settings_json, "required_permissions_write", error);
      if (error && !error->empty())
      {
        return false;
      }
      if (out->required_permissions_read.empty())
      {
        out->required_permissions_read = manifest_permissions;
      }
      if (out->required_permissions_write.empty())
      {
        out->required_permissions_write = manifest_permissions;
      }
      if (!ParseEnumStringField(settings_json,
                                "audit_level_read",
                                "settings.audit_level_read",
                                false,
                                engine::contracts::AuditLevel::kBasic,
                                engine::contracts::TryParseAuditLevel,
                                "none|basic|normal|full|required",
                                &out->audit_level_read,
                                error))
      {
        return false;
      }

      std::string audit_level_write_raw;
      const auto audit_level_write_state = engine::contracts::ReadContractStringField(
          settings_json,
          "audit_level_write",
          &audit_level_write_raw);
      if (audit_level_write_state == engine::contracts::ContractStringFieldState::kMissing)
      {
        out->audit_level_write = audit_profile.required || !out->sensitive_fields.empty()
                                     ? engine::contracts::AuditLevel::kRequired
                                     : engine::contracts::AuditLevel::kBasic;
      }
      else if (audit_level_write_state != engine::contracts::ContractStringFieldState::kValid)
      {
        engine::contracts::SetContractParseError(
            error,
            "settings.audit_level_write",
            audit_level_write_state,
            "none|basic|normal|full|required");
        return false;
      }
      else if (!engine::contracts::TryParseAuditLevel(audit_level_write_raw, &out->audit_level_write))
      {
        engine::contracts::SetContractParseError(
            error,
            "settings.audit_level_write",
            engine::contracts::ContractStringFieldState::kInvalid,
            "none|basic|normal|full|required");
        return false;
      }
      out->export_policy = settings_json.value("export_policy", std::string("manifest_only"));
      out->policy_tags = ParseStringArray(settings_json, "policy_tags", error);
      if (error && !error->empty())
      {
        return false;
      }
      const auto fields_json = settings_json.value("fields", nlohmann::json::object());
      if (!fields_json.is_object())
      {
        if (error)
        {
          *error = "settings.fields must be an object";
        }
        return false;
      }
      for (auto it = fields_json.begin(); it != fields_json.end(); ++it)
      {
        if (!it.value().is_object())
        {
          if (error)
          {
            *error = "settings field must be an object";
          }
          return false;
        }
        SettingFieldDescriptor field;
        field.value_type = it.value().value("type", std::string("string"));
        if (it.value().contains("default"))
        {
          field.default_value = it.value().at("default");
        }
        else if (out->defaults.contains(it.key()))
        {
          field.default_value = out->defaults.at(it.key());
        }
        field.ui_hints = it.value().value("ui_hints", nlohmann::json::object());
        if (!field.ui_hints.is_object())
        {
          field.ui_hints = nlohmann::json::object();
        }
        if (!engine::contracts::ValidateSettingFieldDescriptor(field, field.default_value))
        {
          field.default_value = std::string();
          if (field.value_type == "boolean")
          {
            field.default_value = false;
          }
          else if (field.value_type == "number" || field.value_type == "integer")
          {
            field.default_value = 0;
          }
          else if (field.value_type == "object")
          {
            field.default_value = nlohmann::json::object();
          }
          else if (field.value_type == "array")
          {
            field.default_value = nlohmann::json::array();
          }
        }
        out->fields[it.key()] = std::move(field);
      }
      return engine::contracts::ValidateSettingsDescriptor(*out, error);
    }

    bool ParseEntrypoints(const nlohmann::json &input,
                          engine::contracts::PluginEntrypoints *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "entrypoints output is null";
        }
        return false;
      }
      *out = engine::contracts::PluginEntrypoints{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "entrypoints must be an object";
        }
        return false;
      }
      out->commands = input.value("commands", false);
      out->panes = input.value("panes", false);
      out->settings = input.value("settings", false);
      out->capabilities = input.value("capabilities", false);
      out->context_actions = input.value("context_actions", false);
      return true;
    }

    bool ParsePaneArray(const nlohmann::json &panes_json,
                        std::vector<PluginPaneSpec> *out,
                        std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "panes output is null";
        }
        return false;
      }
      out->clear();
      if (panes_json.is_null())
      {
        return true;
      }
      if (!panes_json.is_array())
      {
        if (error)
        {
          *error = "panes must be an array";
        }
        return false;
      }
      for (const auto &pane : panes_json)
      {
        if (!pane.is_object())
        {
          if (error)
          {
            *error = "pane entry must be an object";
          }
          return false;
        }
        PluginPaneSpec spec;
        spec.route = NormalizeRoute(pane.value("route", std::string("home")));
        spec.title = pane.value("title", spec.route);
        spec.description = pane.value("description", std::string());
        spec.ui_surface_type = pane.value("ui_surface_type", std::string("pane"));
        spec.required_permissions = ParseStringArray(pane, "required_permissions", error);
        if (error && !error->empty())
        {
          return false;
        }
        spec.state_model_ref = pane.value("state_model_ref", std::string());
        spec.capability_refs = ParseStringArray(pane, "capability_refs", error);
        if (error && !error->empty())
        {
          return false;
        }
        spec.supports_minimize = pane.value("supports_minimize", true);
        spec.supports_snapshot = pane.value("supports_snapshot", true);
        spec.audit_visibility = pane.value("audit_visibility", std::string("visible"));
        out->push_back(std::move(spec));
      }
      return true;
    }

    bool ParseCommandArray(const nlohmann::json &commands_json,
                           std::vector<CommandDescriptor> *out,
                           const std::string &plugin_id,
                           const std::string &default_route,
                           std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "commands output is null";
        }
        return false;
      }
      out->clear();
      if (commands_json.is_null())
      {
        return true;
      }
      if (!commands_json.is_array())
      {
        if (error)
        {
          *error = "commands must be an array";
        }
        return false;
      }
      for (const auto &row : commands_json)
      {
        if (!row.is_object())
        {
          if (error)
          {
            *error = "command entry must be an object";
          }
          return false;
        }
        CommandDescriptor command;
        command.command_id = row.value("command_id", std::string());
        command.plugin_id = plugin_id;
        command.title = row.value("title", std::string());
        if (command.command_id.empty() || command.title.empty())
        {
          if (error)
          {
            *error = "command_id and title are required";
          }
          return false;
        }
        command.description = row.value("description", std::string());
        command.category = row.value("category", std::string());
        command.args_schema_ref = row.value("args_schema_ref", std::string());
        command.result_schema_ref = row.value("result_schema_ref", std::string());
        command.run_mode = engine::contracts::ParseCommandRunMode(
            row.value("run_mode", std::string("manual")));
        command.required_permissions = ParseStringArray(row, "required_permissions", error);
        if (error && !error->empty())
        {
          return false;
        }
        if (!ParseEnumStringField(row,
                                  "audit_level",
                                  "command.audit_level",
                                  false,
                                  engine::contracts::AuditLevel::kBasic,
                                  engine::contracts::TryParseAuditLevel,
                                  "none|basic|normal|full|required",
                                  &command.audit_level,
                                  error))
        {
          return false;
        }
        command.policy_tags = ParseStringArray(row, "policy_tags", error);
        if (error && !error->empty())
        {
          return false;
        }
        command.action = row.value("action", std::string("open_plugin_pane"));
        command.target_url = row.value("target_url", std::string());
        if (command.target_url.empty() && command.action == "open_plugin_pane")
        {
          command.target_url = "plugin://" + plugin_id + "/" + default_route;
        }
        const auto default_command_kind =
            command.action == "open_plugin_pane"
                ? engine::contracts::CommandKind::kOpenPane
                : engine::contracts::CommandKind::kShellAction;
        const auto command_kind_raw = row.value("command_kind", std::string());
        command.command_kind = command_kind_raw.empty()
                                   ? default_command_kind
                                   : engine::contracts::ParseCommandKind(
                                         command_kind_raw,
                                         default_command_kind);
        command.target_ref = row.value("target_ref", command.target_url);
        command.side_effect_profile = ParseStringArray(row, "side_effect_profile", error);
        if (error && !error->empty())
        {
          return false;
        }
        if (!engine::contracts::ParseCapabilityStorageProfile(
                row.contains("storage_profile") ? row.at("storage_profile") : nlohmann::json::object(),
                &command.storage_profile,
                error))
        {
          return false;
        }
        command.visibility_rules = ParseStringArray(row, "visibility_rules", error);
        if (error && !error->empty())
        {
          return false;
        }
        if (command.visibility_rules.empty())
        {
          const auto visibility = row.value("visibility", std::string("public"));
          command.visibility_rules.push_back(visibility);
        }
        command.match_text = row.value("match_text", util::ToLowerAscii(command.title));
        command.source_manifest_ref = row.value("source_manifest_ref", std::string());
        out->push_back(std::move(command));
      }
      return true;
    }

    bool ParseContextActionArray(const nlohmann::json &actions_json,
                                 std::vector<ContextActionDescriptor> *out,
                                 const std::string &plugin_id,
                                 const std::string &default_route,
                                 std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "context actions output is null";
        }
        return false;
      }
      out->clear();
      if (actions_json.is_null())
      {
        return true;
      }
      if (!actions_json.is_array())
      {
        if (error)
        {
          *error = "context_actions must be an array";
        }
        return false;
      }
      for (const auto &row : actions_json)
      {
        if (!row.is_object())
        {
          if (error)
          {
            *error = "context action entry must be an object";
          }
          return false;
        }
        ContextActionDescriptor action;
        action.action_id = row.value("action_id", std::string());
        action.plugin_id = plugin_id;
        action.surface = row.value("surface", std::string());
        action.title = row.value("title", std::string());
        if (action.action_id.empty() || action.surface.empty() || action.title.empty())
        {
          if (error)
          {
            *error = "context action requires action_id, surface, and title";
          }
          return false;
        }
        action.when = row.value("when", std::string());
        action.required_context = row.value("required_context", std::string());
        action.command_ref = row.value("command_ref", std::string());
        action.capability_ref = row.value("capability_ref", std::string());
        action.required_permissions = ParseStringArray(row, "required_permissions", error);
        if (error && !error->empty())
        {
          return false;
        }
        if (!ParseEnumStringField(row,
                                  "audit_level",
                                  "context_action.audit_level",
                                  false,
                                  engine::contracts::AuditLevel::kBasic,
                                  engine::contracts::TryParseAuditLevel,
                                  "none|basic|normal|full|required",
                                  &action.audit_level,
                                  error))
        {
          return false;
        }
        action.policy_tags = ParseStringArray(row, "policy_tags", error);
        if (error && !error->empty())
        {
          return false;
        }
        action.action = row.value("action", std::string("open_plugin_pane"));
        action.target_url = row.value("target_url", std::string());
        if (action.target_url.empty() && action.action == "open_plugin_pane")
        {
          action.target_url = "plugin://" + plugin_id + "/" + default_route;
        }
        action.target_ref = row.value(
            "target_ref",
            !action.command_ref.empty() ? action.command_ref
            : !action.capability_ref.empty() ? action.capability_ref
                                             : action.target_url);
        action.side_effect_profile = ParseStringArray(row, "side_effect_profile", error);
        if (error && !error->empty())
        {
          return false;
        }
        if (!engine::contracts::ParseCapabilityStorageProfile(
                row.contains("storage_profile") ? row.at("storage_profile") : nlohmann::json::object(),
                &action.storage_profile,
                error))
        {
          return false;
        }
        action.visibility_rules = ParseStringArray(row, "visibility_rules", error);
        if (error && !error->empty())
        {
          return false;
        }
        action.source_manifest_ref = row.value("source_manifest_ref", std::string());
        out->push_back(std::move(action));
      }
      return true;
    }

    bool ParseCapabilityArray(const nlohmann::json &capabilities_json,
                              const std::string &plugin_id,
                              const std::filesystem::path &manifest_path,
                              const NormalizedAuditProfile &audit_profile,
                              const engine::contracts::CapabilityStorageProfile &storage_profile,
                              std::vector<engine::contracts::CapabilityDescriptor> *out,
                              std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "capabilities output is null";
        }
        return false;
      }
      out->clear();
      if (capabilities_json.is_null())
      {
        return true;
      }
      if (!capabilities_json.is_array())
      {
        if (error)
        {
          *error = "capabilities must be an array";
        }
        return false;
      }
      for (const auto &row : capabilities_json)
      {
        engine::contracts::CapabilityDescriptor descriptor;
        if (!engine::contracts::ParseCapabilityDescriptor(row, &descriptor, error))
        {
          return false;
        }
        descriptor.provider_kind = engine::contracts::ProviderKind::kPlugin;
        descriptor.provider_id = plugin_id;
        if (descriptor.display_name.empty())
        {
          descriptor.display_name =
              row.value("display_name", row.value("name", descriptor.capability_id));
        }
        descriptor.source_manifest_ref = manifest_path.string();
        const bool capability_has_storage_profile =
            row.contains("storage_profile") && row.at("storage_profile").is_object();
        if (!capability_has_storage_profile)
        {
          descriptor.storage_profile.allowed_classes = storage_profile.allowed_classes;
          descriptor.storage_profile.persistence_mode = storage_profile.persistence_mode;
          descriptor.storage_profile.expected_side_effects = storage_profile.expected_side_effects;
          descriptor.storage_profile.quota_scope_hint = storage_profile.quota_scope_hint;
          descriptor.storage_profile.gc_behavior = storage_profile.gc_behavior;
        }
        const bool capability_has_audit_level =
            row.contains("audit_level") && row.at("audit_level").is_string();
        if (!capability_has_audit_level)
        {
          const auto has_side_effect = std::any_of(
              descriptor.side_effect_profile.begin(),
              descriptor.side_effect_profile.end(),
              [](const std::string &effect)
              {
                return effect != "read_only" && effect != "audit_optional";
              });
          const auto has_high_risk_side_effect = std::any_of(
              descriptor.side_effect_profile.begin(),
              descriptor.side_effect_profile.end(),
              [](const std::string &effect)
              {
                return effect == "env_state_write" ||
                       effect == "env_policy" ||
                       effect == "governance_sensitive" ||
                       effect == "audit_sensitive" ||
                       effect == "external_system_write" ||
                       effect == "policy_write";
              });
          if (audit_profile.required)
          {
            descriptor.audit_level = engine::contracts::AuditLevel::kRequired;
          }
          else if (!has_side_effect &&
                   descriptor.storage_profile.persistence_mode == engine::contracts::PersistenceMode::kNone)
          {
            descriptor.audit_level = engine::contracts::AuditLevel::kNone;
          }
          else if (has_high_risk_side_effect)
          {
            descriptor.audit_level = engine::contracts::AuditLevel::kFull;
          }
          else
          {
            descriptor.audit_level = engine::contracts::AuditLevel::kBasic;
          }
        }
        if (!engine::contracts::ValidateCapabilityDescriptor(descriptor, error))
        {
          return false;
        }
        out->push_back(std::move(descriptor));
      }
      return true;
    }

    bool ParseAuditProfile(const nlohmann::json &input,
                           NormalizedAuditProfile *out,
                           std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "audit profile output is null";
        }
        return false;
      }
      *out = NormalizedAuditProfile{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "audit_profile must be an object";
        }
        return false;
      }
      out->required = input.value("required", true);
      out->level = input.value("level", std::string("basic"));
      return true;
    }

    bool ParseDocumentation(const nlohmann::json &input,
                            engine::contracts::PluginDocumentation *out,
                            std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "documentation output is null";
        }
        return false;
      }
      *out = engine::contracts::PluginDocumentation{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "documentation must be an object";
        }
        return false;
      }
      out->overview = input.value("overview", std::string());
      out->agent_usage = input.value("agent_usage", std::string());
      out->capability_docs = ParseStringArray(input, "capability_docs", error);
      if (error && !error->empty())
      {
        return false;
      }
      return true;
    }

    bool ParseCompatibility(const nlohmann::json &input,
                            engine::contracts::PluginCompatibility *out,
                            std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "compatibility output is null";
        }
        return false;
      }
      *out = engine::contracts::PluginCompatibility{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "compatibility must be an object";
        }
        return false;
      }
      out->min_world_kernel_version = input.value("min_world_kernel_version", std::string());
      out->min_contract_version = input.value("min_contract_version", std::string());
      out->min_capability_plane_version =
          input.value("min_capability_plane_version", std::string());
      out->supported_shells = ParseStringArray(input, "supported_shells", error);
      if (error && !error->empty())
      {
        return false;
      }
      return true;
    }

    bool ParseDependencies(const nlohmann::json &input,
                           engine::contracts::PluginDependencies *out,
                           std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "dependencies output is null";
        }
        return false;
      }
      *out = engine::contracts::PluginDependencies{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "dependencies must be an object";
        }
        return false;
      }
      out->required_plugins = ParseStringArray(input, "required_plugins", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->optional_plugins = ParseStringArray(input, "optional_plugins", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->required_capabilities = ParseStringArray(input, "required_capabilities", error);
      if (error && !error->empty())
      {
        return false;
      }
      out->required_templates = ParseStringArray(input, "required_templates", error);
      if (error && !error->empty())
      {
        return false;
      }
      return true;
    }

    bool ParseDeprecation(const nlohmann::json &input,
                          engine::contracts::PluginDeprecation *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "deprecation output is null";
        }
        return false;
      }
      *out = engine::contracts::PluginDeprecation{};
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
        {
          *error = "deprecation must be an object";
        }
        return false;
      }
      if (!ParseEnumStringField(input,
                                "status",
                                "deprecation.status",
                                false,
                                engine::contracts::DeprecationStatus::kActive,
                                engine::contracts::TryParseDeprecationStatus,
                                "active|deprecated|disabled",
                                &out->status,
                                error))
      {
        return false;
      }
      out->note = input.value("note", std::string());
      return true;
    }

    bool ReferenceExists(const std::filesystem::path &manifest_dir, const std::string &ref)
    {
      if (ref.empty())
      {
        return true;
      }
      std::error_code ec;
      return std::filesystem::exists(manifest_dir / util::Utf8ToPath(ref), ec) && !ec;
    }

    bool ValidateManifestRefs(const PluginManifest &manifest, std::string *error)
    {
      const auto manifest_dir = manifest.manifest_path.parent_path();
      if (!ReferenceExists(manifest_dir, manifest.documentation.overview) ||
          !ReferenceExists(manifest_dir, manifest.documentation.agent_usage))
      {
        if (error)
        {
          *error = "required plugin documentation refs do not exist";
        }
        return false;
      }
      for (const auto &ref : manifest.documentation.capability_docs)
      {
        if (!ReferenceExists(manifest_dir, ref))
        {
          if (error)
          {
            *error = "capability documentation ref missing: " + ref;
          }
          return false;
        }
      }
      for (const auto &command : manifest.commands)
      {
        if (!ReferenceExists(manifest_dir, command.args_schema_ref) ||
            !ReferenceExists(manifest_dir, command.result_schema_ref))
        {
          if (error)
          {
            *error = "command schema ref missing for " + command.command_id;
          }
          return false;
        }
      }
      for (const auto &descriptor : manifest.capabilities)
      {
        if (!ReferenceExists(manifest_dir, descriptor.documentation_ref))
        {
          if (error)
          {
            *error = "capability documentation ref missing for " + descriptor.capability_id;
          }
          return false;
        }
        if (!ReferenceExists(manifest_dir, descriptor.input_schema_ref) ||
            !ReferenceExists(manifest_dir, descriptor.output_schema_ref))
        {
          if (error)
          {
            *error = "capability schema ref missing for " + descriptor.capability_id;
          }
          return false;
        }
      }
      return true;
    }

    std::vector<std::filesystem::path> BuildPluginSearchRoots()
    {
      std::vector<std::filesystem::path> roots;
      roots.push_back(util::GetAppDataDir() / "plugins");
      try
      {
        const auto exe_dir = std::filesystem::path(util::GetExeDir());
        roots.push_back(exe_dir / "plugins");
      }
      catch (...)
      {
      }
      try
      {
        roots.push_back(util::GetRepoRootDir() / "plugins");
      }
      catch (...)
      {
      }
      try
      {
        roots.push_back(std::filesystem::current_path() / "plugins");
      }
      catch (...)
      {
      }

      std::vector<std::filesystem::path> unique;
      std::unordered_set<std::string> seen;
      for (const auto &root : roots)
      {
        std::error_code ec;
        const auto normalized = std::filesystem::weakly_canonical(root, ec);
        const auto key =
            util::ToLowerAscii((ec ? root.lexically_normal() : normalized).generic_string());
        if (seen.insert(key).second)
        {
          unique.push_back(ec ? root.lexically_normal() : normalized);
        }
      }
      return unique;
    }

    void CollectManifestCandidates(const std::filesystem::path &root,
                                   std::vector<std::filesystem::path> *out)
    {
      if (!out)
      {
        return;
      }

      std::error_code ec;
      if (!std::filesystem::is_directory(root, ec) || ec)
      {
        return;
      }

      std::deque<std::filesystem::path> pending;
      pending.push_back(root);
      while (!pending.empty())
      {
        const auto dir = pending.front();
        pending.pop_front();

        std::error_code iter_ec;
        std::filesystem::directory_iterator it(
            dir,
            std::filesystem::directory_options::skip_permission_denied,
            iter_ec);
        const std::filesystem::directory_iterator end;
        if (iter_ec)
        {
          continue;
        }

        while (it != end)
        {
          const auto &entry = *it;
          std::error_code type_ec;
          const bool is_dir = entry.is_directory(type_ec);
          if (!type_ec && is_dir)
          {
            pending.push_back(entry.path());
          }

          type_ec.clear();
          const bool is_file = entry.is_regular_file(type_ec);
          if (!type_ec && is_file && entry.path().filename() == "manifest.json")
          {
            out->push_back(entry.path());
          }

          it.increment(iter_ec);
          if (iter_ec)
          {
            iter_ec.clear();
          }
        }
      }
    }

  } // namespace

  bool LoadPluginManifestFile(const std::filesystem::path &manifest_path,
                              PluginManifest *out,
                              std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin manifest output is null";
      }
      return false;
    }

    std::string text;
    if (!ReadTextFile(manifest_path, &text, error))
    {
      return false;
    }

    nlohmann::json parsed;
    try
    {
      parsed = util::ParseJsonOrThrow(text);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = std::string("invalid plugin manifest json: ") + e.what();
      }
      return false;
    }
    if (!parsed.is_object())
    {
      if (error)
      {
        *error = "plugin manifest must be object";
      }
      return false;
    }

    PluginManifest manifest;
    manifest.manifest_version = parsed.value("manifest_version", std::string());
    manifest.plugin_id = parsed.value("plugin_id", std::string());
    if (!IsValidPluginId(manifest.plugin_id))
    {
      if (error)
      {
        *error = "invalid plugin_id";
      }
      return false;
    }
    manifest.name = parsed.value("name", manifest.plugin_id);
    manifest.version = parsed.value("version", std::string());
    manifest.display_name = parsed.value("display_name", manifest.name);
    manifest.description = parsed.value("description", std::string());
    manifest.author = parsed.value("author", std::string());
    manifest.license = parsed.value("license", std::string());
    manifest.homepage = parsed.value("homepage", std::string());
    manifest.repository = parsed.value("repository", std::string());
    manifest.permissions = ParseStringArray(parsed, "permissions", error);
    if (error && !error->empty())
    {
      return false;
    }

    if (!ParseEntrypoints(parsed.value("entrypoints", nlohmann::json::object()),
                          &manifest.entrypoints, error))
    {
      return false;
    }
    NormalizedAuditProfile audit_profile;
    if (!ParseAuditProfile(parsed.value("audit_profile", nlohmann::json::object()),
                           &audit_profile, error))
    {
      return false;
    }
    engine::contracts::CapabilityStorageProfile storage_profile;
    if (!engine::contracts::ParseCapabilityStorageProfile(
            parsed.value("storage_profile", nlohmann::json::object()),
            &storage_profile,
            error))
    {
      return false;
    }
    if (!ParseSettingsSchema(parsed.value("settings", nlohmann::json::object()),
                             manifest.plugin_id,
                             manifest.permissions,
                             audit_profile,
                             storage_profile,
                             &manifest.settings,
                             error))
    {
      return false;
    }
    if (!ParsePaneArray(parsed.value("panes", nlohmann::json::array()),
                        &manifest.panes, error))
    {
      return false;
    }
    const std::string default_route =
        manifest.panes.empty() ? std::string("home") : manifest.panes.front().route;
    if (!ParseCommandArray(parsed.value("commands", nlohmann::json::array()),
                           &manifest.commands, manifest.plugin_id, default_route, error))
    {
      return false;
    }
    if (!ParseContextActionArray(parsed.value("context_actions", nlohmann::json::array()),
                                 &manifest.context_actions, manifest.plugin_id, default_route,
                                 error))
    {
      return false;
    }
    if (!ParseCapabilityArray(parsed.value("capabilities", nlohmann::json::array()),
                              manifest.plugin_id,
                              manifest_path,
                              audit_profile,
                              storage_profile,
                              &manifest.capabilities,
                              error))
    {
      return false;
    }
    if (!ParseDocumentation(parsed.value("documentation", nlohmann::json::object()),
                            &manifest.documentation, error))
    {
      return false;
    }
    if (!ParseCompatibility(parsed.value("compatibility", nlohmann::json::object()),
                            &manifest.compatibility, error))
    {
      return false;
    }
    if (!ParseDependencies(parsed.value("dependencies", nlohmann::json::object()),
                           &manifest.dependencies, error))
    {
      return false;
    }
    if (!ParseDeprecation(parsed.value("deprecation", nlohmann::json::object()),
                          &manifest.deprecation, error))
    {
      return false;
    }

    manifest.entrypoints.commands =
        manifest.entrypoints.commands || !manifest.commands.empty();
    manifest.entrypoints.panes =
        manifest.entrypoints.panes || !manifest.panes.empty();
    manifest.entrypoints.settings =
        manifest.entrypoints.settings || !manifest.settings.fields.empty();
    manifest.entrypoints.capabilities =
        manifest.entrypoints.capabilities || !manifest.capabilities.empty();
    manifest.entrypoints.context_actions =
        manifest.entrypoints.context_actions || !manifest.context_actions.empty();

    manifest.manifest_path = manifest_path;
    if (!engine::contracts::ValidatePluginManifest(manifest, error))
    {
      return false;
    }
    if (!ValidateManifestRefs(manifest, error))
    {
      return false;
    }

    *out = std::move(manifest);
    return true;
  }

  bool LoadPluginManifests(std::vector<PluginManifest> *out, std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin manifest output is null";
      }
      return false;
    }
    out->clear();

    std::vector<std::string> warnings;
    std::unordered_set<std::string> seen_ids;
    std::vector<std::filesystem::path> manifest_paths;
    for (const auto &root : BuildPluginSearchRoots())
    {
      CollectManifestCandidates(root, &manifest_paths);
    }

    std::sort(manifest_paths.begin(), manifest_paths.end());
    manifest_paths.erase(std::unique(manifest_paths.begin(), manifest_paths.end()),
                         manifest_paths.end());

    for (const auto &manifest_path : manifest_paths)
    {
      PluginManifest manifest;
      std::string parse_err;
      if (LoadPluginManifestFile(manifest_path, &manifest, &parse_err))
      {
        if (seen_ids.insert(manifest.plugin_id).second)
        {
          out->push_back(std::move(manifest));
        }
      }
      else if (!parse_err.empty())
      {
        warnings.push_back(manifest_path.string() + ": " + parse_err);
      }
    }

    std::sort(out->begin(), out->end(),
              [](const PluginManifest &a, const PluginManifest &b)
              { return a.plugin_id < b.plugin_id; });

    if (error)
    {
      std::string merged;
      for (size_t i = 0; i < warnings.size(); ++i)
      {
        if (i > 0)
        {
          merged.append("; ");
        }
        merged.append(warnings[i]);
      }
      *error = merged;
    }
    return true;
  }

  bool LoadPluginRegistrySnapshot(std::vector<PluginManifest> *out,
                                  std::string *error)
  {
    return LoadPluginManifests(out, error);
  }

  bool LoadCapabilityRegistry(engine::runtime::CapabilityRegistry *out,
                              std::string *error)
  {
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    return engine::runtime::BuildCapabilityRegistry(manifests, out, error);
  }

  bool LoadCommandRegistry(engine::runtime::CommandRegistry *out,
                           std::string *error)
  {
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    return engine::runtime::BuildCommandRegistry(manifests, out, error);
  }

  bool LoadContextActionRegistry(engine::runtime::ContextActionRegistry *out,
                                 std::string *error)
  {
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    return engine::runtime::BuildContextActionRegistry(manifests, out, error);
  }

  bool LoadSettingsRegistry(engine::runtime::SettingsRegistry *out,
                            std::string *error)
  {
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    return engine::runtime::BuildSettingsRegistry(manifests, out, error);
  }

  bool ResolvePluginDeclaredPermissions(const std::string &plugin_id,
                                        std::vector<std::string> *out,
                                        std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin permissions output is null";
      }
      return false;
    }
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    const auto plugin_it = std::find_if(
        manifests.begin(), manifests.end(),
        [&](const PluginManifest &manifest)
        { return manifest.plugin_id == plugin_id; });
    if (plugin_it == manifests.end())
    {
      if (error)
      {
        *error = "plugin not found";
      }
      return false;
    }
    *out = plugin_it->permissions;
    return true;
  }

  bool ResolvePluginCommandDescriptor(const std::string &plugin_id,
                                      const std::string &command_id,
                                      CommandDescriptor *out,
                                      std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin command descriptor output is null";
      }
      return false;
    }
    engine::runtime::CommandRegistry registry;
    if (!LoadCommandRegistry(&registry, error))
    {
      return false;
    }
    const auto found = registry.Find(plugin_id, command_id);
    if (!found)
    {
      if (error)
      {
        *error = "plugin command not found";
      }
      return false;
    }
    *out = *found;
    return true;
  }

  bool ResolvePluginContextActionDescriptor(const std::string &plugin_id,
                                            const std::string &action_id,
                                            ContextActionDescriptor *out,
                                            std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin context action descriptor output is null";
      }
      return false;
    }
    engine::runtime::ContextActionRegistry registry;
    if (!LoadContextActionRegistry(&registry, error))
    {
      return false;
    }
    const auto found = registry.Find(plugin_id, action_id);
    if (!found)
    {
      if (error)
      {
        *error = "plugin context action not found";
      }
      return false;
    }
    *out = *found;
    return true;
  }

  bool ResolvePluginContextActionInvocation(const std::string &plugin_id,
                                            const std::string &action_id,
                                            const nlohmann::json &input,
                                            nlohmann::json *out,
                                            std::string *error)
  {
    ContextActionDescriptor descriptor;
    if (!ResolvePluginContextActionDescriptor(plugin_id, action_id, &descriptor, error))
    {
      return false;
    }

    if (!descriptor.command_ref.empty())
    {
      return ResolvePluginCommandInvocation(plugin_id, descriptor.command_ref, input, out, error);
    }
    if (!descriptor.capability_ref.empty())
    {
      return ResolvePluginCapabilityInvocation(descriptor.capability_ref, input, out, error);
    }

    *out = nlohmann::json{
        {"plugin_id", descriptor.plugin_id},
        {"action_id", descriptor.action_id},
        {"title", descriptor.title},
        {"action", descriptor.action},
        {"target_url", descriptor.target_url},
    };
    return true;
  }

  bool ResolvePluginSettingsDescriptor(const std::string &plugin_id,
                                       SettingsDescriptor *out,
                                       std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin settings descriptor output is null";
      }
      return false;
    }
    engine::runtime::SettingsRegistry registry;
    if (!LoadSettingsRegistry(&registry, error))
    {
      return false;
    }
    const auto found = registry.Find(plugin_id);
    if (!found)
    {
      if (error)
      {
        *error = "plugin not found";
      }
      return false;
    }
    *out = *found;
    return true;
  }

  bool UpdatePluginSettingsFromManifest(
      const std::string &plugin_id,
      const nlohmann::json &values,
      std::function<nlohmann::json(bool *normalized_changed)> load_ui_settings,
      std::function<bool(const nlohmann::json &settings, std::string *error)> write_ui_settings,
      std::function<nlohmann::json(nlohmann::json *settings,
                                   const PluginManifest &manifest,
                                   bool *changed)> ensure_plugin_settings_values,
      nlohmann::json *out,
      std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin settings result output is null";
      }
      return false;
    }
    if (plugin_id.empty())
    {
      if (error)
      {
        *error = "plugin_id is required";
      }
      return false;
    }
    if (!values.is_object())
    {
      if (error)
      {
        *error = "values must be object";
      }
      return false;
    }

    engine::runtime::SettingsRegistry settings_registry;
    if (!LoadSettingsRegistry(&settings_registry, error))
    {
      return false;
    }
    const auto settings_descriptor = settings_registry.Find(plugin_id);
    if (!settings_descriptor)
    {
      if (error)
      {
        *error = "plugin not found";
      }
      return false;
    }

    std::vector<PluginManifest> manifests;
    if (!LoadPluginRegistrySnapshot(&manifests, error))
    {
      return false;
    }
    const auto plugin_it = std::find_if(
        manifests.begin(), manifests.end(),
        [&](const PluginManifest &manifest)
        { return manifest.plugin_id == plugin_id; });
    if (plugin_it == manifests.end())
    {
      if (error)
      {
        *error = "plugin not found";
      }
      return false;
    }

    auto settings = load_ui_settings ? load_ui_settings(nullptr) : nlohmann::json::object();
    auto merged = ensure_plugin_settings_values
                      ? ensure_plugin_settings_values(&settings, *plugin_it, nullptr)
                      : integrations::BuildPluginDefaultSettings(*plugin_it);
    for (auto it = values.begin(); it != values.end(); ++it)
    {
        const auto schema_it = settings_descriptor->fields.find(it.key());
        if (schema_it == settings_descriptor->fields.end())
      {
        if (error)
        {
          *error = "unknown key " + it.key();
        }
        return false;
      }
      if (!integrations::ValidatePluginSettingValue(schema_it->second, it.value()))
      {
        if (error)
        {
          *error = "invalid value type for " + it.key();
        }
        return false;
      }
      merged[it.key()] = it.value();
    }
    merged = integrations::NormalizePluginSettings(*plugin_it, merged);

    settings["plugin_settings"][plugin_it->plugin_id] = nlohmann::json{
        {"schema_version", settings_descriptor->schema_version},
        {"values", merged},
    };
    std::string write_err;
    if (!write_ui_settings || !write_ui_settings(settings, &write_err))
    {
      if (error)
      {
        *error = write_err.empty() ? "failed to persist plugin settings" : write_err;
      }
      return false;
    }

    *out = nlohmann::json{
        {"plugin_id", plugin_it->plugin_id},
        {"schema_version", settings_descriptor->schema_version},
        {"values", merged},
    };
    return true;
  }

  bool ResolvePluginCommandInvocation(const std::string &plugin_id,
                                      const std::string &command_id,
                                      const nlohmann::json &input,
                                      nlohmann::json *out,
                                      std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin command result output is null";
      }
      return false;
    }
    if (plugin_id.empty() || command_id.empty())
    {
      if (error)
      {
        *error = "plugin_id and command_id are required";
      }
      return false;
    }

    CommandDescriptor command_descriptor;
    if (!ResolvePluginCommandDescriptor(plugin_id, command_id, &command_descriptor, error))
    {
      return false;
    }
    auto target_url = command_descriptor.target_url;
    if (input.is_object() && input.contains("pane_id") && input.at("pane_id").is_string())
    {
      const auto encoded = input.at("pane_id").get<std::string>();
      size_t pos = 0;
      while ((pos = target_url.find("{pane_id}", pos)) != std::string::npos)
      {
        target_url.replace(pos, std::string("{pane_id}").size(), encoded);
        pos += encoded.size();
      }
    }
    if (input.is_object() && input.contains("tab_id") && input.at("tab_id").is_string())
    {
      const auto encoded = input.at("tab_id").get<std::string>();
      size_t pos = 0;
      while ((pos = target_url.find("{tab_id}", pos)) != std::string::npos)
      {
        target_url.replace(pos, std::string("{tab_id}").size(), encoded);
        pos += encoded.size();
      }
    }

        *out = nlohmann::json{
        {"plugin_id", command_descriptor.plugin_id},
        {"command_id", command_descriptor.command_id},
        {"title", command_descriptor.title},
        {"action", command_descriptor.action},
        {"target_url", target_url},
        {"required_permissions", command_descriptor.required_permissions},
        {"audit_level", std::string(engine::contracts::AuditLevelToString(command_descriptor.audit_level))},
      };
    return true;
  }

  bool ResolvePluginCapabilityInvocation(const std::string &capability_id,
                                         const nlohmann::json &input,
                                         nlohmann::json *out,
                                         std::string *error)
  {
    std::vector<PluginManifest> manifests;
    if (!LoadPluginManifests(&manifests, error))
    {
      return false;
    }
    return ResolvePluginCapabilityInvocation(manifests, capability_id, input, out, error);
  }

  bool ResolvePluginCapabilityInvocation(const std::vector<PluginManifest> &manifests,
                                         const std::string &capability_id,
                                         const nlohmann::json &input,
                                         nlohmann::json *out,
                                         std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "plugin capability invocation output is null";
      }
      return false;
    }
    for (const auto &manifest : manifests)
    {
      const auto descriptor_it = std::find_if(
          manifest.capabilities.begin(), manifest.capabilities.end(),
          [&](const engine::contracts::CapabilityDescriptor &descriptor)
          { return descriptor.capability_id == capability_id; });
      if (descriptor_it == manifest.capabilities.end())
      {
        continue;
      }

      std::string route = "home";
      std::string title = descriptor_it->display_name;
      const auto pane_it = std::find_if(
          manifest.panes.begin(), manifest.panes.end(),
          [&](const PluginPaneSpec &pane)
          {
            return std::find(pane.capability_refs.begin(),
                             pane.capability_refs.end(),
                             capability_id) != pane.capability_refs.end();
          });
      if (pane_it != manifest.panes.end())
      {
        route = pane_it->route.empty() ? std::string("home") : pane_it->route;
        if (!pane_it->title.empty())
        {
          title = pane_it->title;
        }
      }
      std::string target_url = "plugin://" + manifest.plugin_id + "/" + route;
      if (input.is_object() && input.contains("pane_id") && input.at("pane_id").is_string())
      {
        const auto encoded = input.at("pane_id").get<std::string>();
        size_t pos = 0;
        while ((pos = target_url.find("{pane_id}", pos)) != std::string::npos)
        {
          target_url.replace(pos, std::string("{pane_id}").size(), encoded);
          pos += encoded.size();
        }
      }
      if (input.is_object() && input.contains("tab_id") && input.at("tab_id").is_string())
      {
        const auto encoded = input.at("tab_id").get<std::string>();
        size_t pos = 0;
        while ((pos = target_url.find("{tab_id}", pos)) != std::string::npos)
        {
          target_url.replace(pos, std::string("{tab_id}").size(), encoded);
          pos += encoded.size();
        }
      }

      *out = nlohmann::json{
          {"plugin_id", manifest.plugin_id},
          {"capability_id", descriptor_it->capability_id},
          {"title", title},
          {"action", "open_plugin_pane"},
          {"target_url", target_url},
            {"provider_kind", std::string(engine::contracts::ProviderKindToString(descriptor_it->provider_kind))},
      };
      return true;
    }

    if (error)
    {
      *error = "plugin capability not found";
    }
    return false;
  }

} // namespace aw::integrations

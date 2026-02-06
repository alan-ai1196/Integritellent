#include "integrations/plugin_runtime.h"

#include <fstream>
#include <unordered_set>

#include "util/fs.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"

namespace aw::integrations {
namespace {

bool IsValidPluginId(const std::string& plugin_id) {
  if (plugin_id.empty()) {
    return false;
  }
  for (char ch : plugin_id) {
    const bool is_alpha = ch >= 'a' && ch <= 'z';
    const bool is_digit = ch >= '0' && ch <= '9';
    if (!(is_alpha || is_digit || ch == '.' || ch == '-')) {
      return false;
    }
  }
  return true;
}

bool IsValidRouteSegment(const std::string& value) {
  if (value.empty()) {
    return false;
  }
  for (char ch : value) {
    const bool is_alpha = ch >= 'a' && ch <= 'z';
    const bool is_digit = ch >= '0' && ch <= '9';
    if (!(is_alpha || is_digit || ch == '-')) {
      return false;
    }
  }
  return true;
}

std::string NormalizeRoute(const std::string& raw) {
  if (raw.empty()) {
    return "home";
  }
  std::string route;
  route.reserve(raw.size());
  for (char ch : raw) {
    if (ch >= 'A' && ch <= 'Z') {
      route.push_back(static_cast<char>(ch - 'A' + 'a'));
      continue;
    }
    route.push_back(ch);
  }
  while (!route.empty() && route.front() == '/') {
    route.erase(route.begin());
  }
  while (!route.empty() && route.back() == '/') {
    route.pop_back();
  }
  if (route.empty()) {
    return "home";
  }
  size_t start = 0;
  while (start < route.size()) {
    size_t slash = route.find('/', start);
    if (slash == std::string::npos) {
      slash = route.size();
    }
    const auto segment = route.substr(start, slash - start);
    if (segment.empty() || !IsValidRouteSegment(segment)) {
      return "home";
    }
    if (slash == route.size()) {
      break;
    }
    start = slash + 1;
  }
  return route;
}

nlohmann::json DefaultForType(const std::string& type) {
  if (type == "boolean") {
    return false;
  }
  if (type == "number" || type == "integer") {
    return 0;
  }
  if (type == "object") {
    return nlohmann::json::object();
  }
  if (type == "array") {
    return nlohmann::json::array();
  }
  return "";
}

bool ReadTextFile(const std::filesystem::path& path,
                  std::string* out,
                  std::string* error) {
  if (!out) {
    if (error) {
      *error = "output buffer is null";
    }
    return false;
  }
  std::ifstream in(path, std::ios::in | std::ios::binary);
  if (!in.is_open()) {
    if (error) {
      *error = "failed to open file: " + path.string();
    }
    return false;
  }
  in.seekg(0, std::ios::end);
  const auto end = in.tellg();
  if (end < 0) {
    if (error) {
      *error = "failed to read file size: " + path.string();
    }
    return false;
  }
  out->assign(static_cast<size_t>(end), '\0');
  in.seekg(0, std::ios::beg);
  in.read(out->data(), static_cast<std::streamsize>(out->size()));
  if (!in && !out->empty()) {
    if (error) {
      *error = "failed to read file: " + path.string();
    }
    return false;
  }
  return true;
}

bool ParseSettingsSchema(const nlohmann::json& schema_json,
                         PluginSettingsSchemaSpec* out,
                         std::string* error) {
  if (!out) {
    if (error) {
      *error = "settings schema output is null";
    }
    return false;
  }
  out->version = 1;
  out->properties.clear();
  if (!schema_json.is_object()) {
    return true;
  }
  if (schema_json.contains("version")) {
    if (!schema_json.at("version").is_number_integer()) {
      if (error) {
        *error = "settings_schema.version must be integer";
      }
      return false;
    }
    out->version = std::max(1, schema_json.at("version").get<int>());
  }
  if (!schema_json.contains("properties")) {
    return true;
  }
  if (!schema_json.at("properties").is_object()) {
    if (error) {
      *error = "settings_schema.properties must be object";
    }
    return false;
  }
  for (auto it = schema_json.at("properties").begin();
       it != schema_json.at("properties").end();
       ++it) {
    const auto& key = it.key();
    if (!it.value().is_object()) {
      continue;
    }
    const std::string type = it.value().value("type", "string");
    PluginSettingFieldSpec field;
    field.value_type = type;
    if (it.value().contains("default")) {
      field.default_value = it.value().at("default");
    } else {
      field.default_value = DefaultForType(type);
    }
    if (!ValidatePluginSettingValue(field, field.default_value)) {
      field.default_value = DefaultForType(type);
    }
    out->properties[key] = std::move(field);
  }
  return true;
}

void ParsePaneArray(const nlohmann::json& panes_json,
                    std::vector<PluginPaneSpec>* out) {
  if (!out) {
    return;
  }
  out->clear();
  if (!panes_json.is_array()) {
    return;
  }
  for (const auto& pane : panes_json) {
    if (!pane.is_object()) {
      continue;
    }
    const auto route = NormalizeRoute(pane.value("route", "home"));
    PluginPaneSpec spec;
    spec.route = route;
    spec.title = pane.value("title", route);
    out->push_back(std::move(spec));
  }
}

void ParseMenuItems(const nlohmann::json& menu_json,
                    std::vector<PluginMenuItemSpec>* out,
                    const std::string& plugin_id,
                    const std::string& default_route) {
  if (!out) {
    return;
  }
  out->clear();
  if (!menu_json.is_array()) {
    return;
  }
  for (const auto& row : menu_json) {
    if (!row.is_object()) {
      continue;
    }
    const auto item_id = row.value("id", "");
    const auto label = row.value("label", "");
    if (item_id.empty() || label.empty()) {
      continue;
    }
    PluginMenuItemSpec item;
    item.item_id = item_id;
    item.label = label;
    item.action = row.value("action", "open_plugin_pane");
    item.target_url = row.value("target_url", row.value("target", ""));
    if (item.target_url.empty() && item.action == "open_plugin_pane") {
      item.target_url = "plugin://" + plugin_id + "/" + default_route;
    }
    out->push_back(std::move(item));
  }
}

void ParseCommandArray(const nlohmann::json& commands_json,
                       std::vector<PluginCommandSpec>* out,
                       const std::string& plugin_id,
                       const std::string& default_route) {
  if (!out) {
    return;
  }
  out->clear();
  if (!commands_json.is_array()) {
    return;
  }
  for (const auto& row : commands_json) {
    if (!row.is_object()) {
      continue;
    }
    const auto command_id = row.value("id", "");
    const auto label = row.value("label", "");
    if (command_id.empty() || label.empty()) {
      continue;
    }
    PluginCommandSpec command;
    command.command_id = command_id;
    command.label = label;
    command.match_text = row.value("match_text", util::ToLowerAscii(label));
    command.action = row.value("action", "open_plugin_pane");
    command.target_url = row.value("target_url", row.value("target", ""));
    if (command.target_url.empty() && command.action == "open_plugin_pane") {
      command.target_url = "plugin://" + plugin_id + "/" + default_route;
    }
    out->push_back(std::move(command));
  }
}

std::vector<std::filesystem::path> BuildPluginSearchRoots() {
  std::vector<std::filesystem::path> roots;
  roots.push_back(util::GetAppDataDir() / "plugins");
  try {
    const auto exe_dir = std::filesystem::path(util::GetExeDir());
    roots.push_back(exe_dir / "plugins");
  } catch (...) {
  }
  try {
    roots.push_back(util::GetRepoRootDir() / "plugins");
  } catch (...) {
  }
  try {
    roots.push_back(std::filesystem::current_path() / "plugins");
  } catch (...) {
  }

  std::vector<std::filesystem::path> unique;
  std::unordered_set<std::string> seen;
  for (const auto& root : roots) {
    std::error_code ec;
    const auto normalized = std::filesystem::weakly_canonical(root, ec);
    const auto key =
        util::ToLowerAscii((ec ? root.lexically_normal() : normalized).generic_string());
    if (seen.insert(key).second) {
      unique.push_back(ec ? root.lexically_normal() : normalized);
    }
  }
  return unique;
}

}  // namespace

bool ValidatePluginSettingValue(const PluginSettingFieldSpec& spec,
                                const nlohmann::json& value) {
  const auto type = spec.value_type;
  if (type == "boolean") {
    return value.is_boolean();
  }
  if (type == "number") {
    return value.is_number();
  }
  if (type == "integer") {
    return value.is_number_integer();
  }
  if (type == "object") {
    return value.is_object();
  }
  if (type == "array") {
    return value.is_array();
  }
  return value.is_string();
}

nlohmann::json BuildPluginDefaultSettings(const PluginManifest& manifest) {
  nlohmann::json out = nlohmann::json::object();
  for (const auto& [key, field] : manifest.settings_schema.properties) {
    out[key] = field.default_value;
  }
  return out;
}

nlohmann::json NormalizePluginSettings(const PluginManifest& manifest,
                                       const nlohmann::json& values) {
  nlohmann::json out = nlohmann::json::object();
  const auto input = values.is_object() ? values : nlohmann::json::object();
  for (const auto& [key, field] : manifest.settings_schema.properties) {
    if (input.contains(key) && ValidatePluginSettingValue(field, input.at(key))) {
      out[key] = input.at(key);
      continue;
    }
    out[key] = field.default_value;
  }
  return out;
}

bool LoadPluginManifestFile(const std::filesystem::path& manifest_path,
                            PluginManifest* out,
                            std::string* error) {
  if (!out) {
    if (error) {
      *error = "plugin manifest output is null";
    }
    return false;
  }

  std::string text;
  if (!ReadTextFile(manifest_path, &text, error)) {
    return false;
  }

  nlohmann::json parsed;
  try {
    parsed = util::ParseJsonStrict(text);
  } catch (const std::exception& e) {
    if (error) {
      *error = std::string("invalid plugin manifest json: ") + e.what();
    }
    return false;
  }
  if (!parsed.is_object()) {
    if (error) {
      *error = "plugin manifest must be object";
    }
    return false;
  }

  PluginManifest manifest;
  manifest.plugin_id = parsed.value("plugin_id", "");
  if (!IsValidPluginId(manifest.plugin_id)) {
    if (error) {
      *error = "invalid plugin_id";
    }
    return false;
  }
  manifest.name = parsed.value("name", manifest.plugin_id);
  manifest.version = parsed.value("version", "0.0.1");

  ParsePaneArray(parsed.value("panes", nlohmann::json::array()), &manifest.panes);
  const std::string default_route =
      manifest.panes.empty() ? std::string("home") : manifest.panes.front().route;
  ParseCommandArray(parsed.value("commands", nlohmann::json::array()),
                    &manifest.commands, manifest.plugin_id, default_route);
  ParseMenuItems(parsed.value("context_menu", nlohmann::json::array()),
                 &manifest.context_menu, manifest.plugin_id, default_route);
  ParseMenuItems(parsed.value("toolbar", nlohmann::json::array()),
                 &manifest.toolbar, manifest.plugin_id, default_route);
  if (!ParseSettingsSchema(parsed.value("settings_schema", nlohmann::json::object()),
                           &manifest.settings_schema, error)) {
    return false;
  }

  if (manifest.commands.empty() && !manifest.panes.empty()) {
    PluginCommandSpec command;
    command.command_id = manifest.plugin_id + ".open";
    command.label = "Open " + manifest.name;
    command.match_text = util::ToLowerAscii(command.label);
    command.target_url = "plugin://" + manifest.plugin_id + "/" + manifest.panes.front().route;
    manifest.commands.push_back(std::move(command));
  }
  if (manifest.toolbar.empty() && !manifest.panes.empty()) {
    PluginMenuItemSpec toolbar_item;
    toolbar_item.item_id = manifest.plugin_id + ".toolbar";
    toolbar_item.label = "Open " + manifest.name;
    toolbar_item.target_url = "plugin://" + manifest.plugin_id + "/" + manifest.panes.front().route;
    manifest.toolbar.push_back(std::move(toolbar_item));
  }
  if (manifest.context_menu.empty() && !manifest.panes.empty()) {
    PluginMenuItemSpec menu_item;
    menu_item.item_id = manifest.plugin_id + ".context";
    menu_item.label = "Open " + manifest.name;
    menu_item.target_url = "plugin://" + manifest.plugin_id + "/" + manifest.panes.front().route;
    manifest.context_menu.push_back(std::move(menu_item));
  }

  manifest.manifest_path = manifest_path;
  *out = std::move(manifest);
  return true;
}

bool LoadPluginManifests(std::vector<PluginManifest>* out, std::string* error) {
  if (!out) {
    if (error) {
      *error = "plugin manifest output is null";
    }
    return false;
  }
  out->clear();

  std::vector<std::string> warnings;
  std::unordered_set<std::string> seen_ids;
  for (const auto& root : BuildPluginSearchRoots()) {
    std::error_code root_ec;
    if (!std::filesystem::exists(root, root_ec) || root_ec) {
      continue;
    }
    std::error_code walk_ec;
    for (const auto& entry :
         std::filesystem::recursive_directory_iterator(root, walk_ec)) {
      if (walk_ec) {
        break;
      }
      if (!entry.is_regular_file()) {
        continue;
      }
      if (entry.path().filename() != "plugin.json") {
        continue;
      }
      PluginManifest manifest;
      std::string parse_err;
      if (LoadPluginManifestFile(entry.path(), &manifest, &parse_err)) {
        if (seen_ids.insert(manifest.plugin_id).second) {
          out->push_back(std::move(manifest));
        }
      } else if (!parse_err.empty()) {
        warnings.push_back(entry.path().string() + ": " + parse_err);
      }
    }
  }

  std::sort(out->begin(), out->end(),
            [](const PluginManifest& a, const PluginManifest& b) {
              return a.plugin_id < b.plugin_id;
            });

  if (error) {
    std::string merged;
    for (size_t i = 0; i < warnings.size(); ++i) {
      if (i > 0) {
        merged.append("; ");
      }
      merged.append(warnings[i]);
    }
    *error = merged;
  }
  return true;
}

nlohmann::json PluginManifestToJson(const PluginManifest& manifest) {
  nlohmann::json out = nlohmann::json::object();
  out["plugin_id"] = manifest.plugin_id;
  out["name"] = manifest.name;
  out["version"] = manifest.version;
  out["manifest_path"] = manifest.manifest_path.string();

  nlohmann::json panes = nlohmann::json::array();
  for (const auto& pane : manifest.panes) {
    panes.push_back(nlohmann::json{
        {"route", pane.route},
        {"title", pane.title},
    });
  }
  out["panes"] = panes;

  nlohmann::json commands = nlohmann::json::array();
  for (const auto& command : manifest.commands) {
    commands.push_back(nlohmann::json{
        {"id", command.command_id},
        {"label", command.label},
        {"match_text", command.match_text},
        {"action", command.action},
        {"target_url", command.target_url},
    });
  }
  out["commands"] = commands;

  auto menu_to_json = [](const std::vector<PluginMenuItemSpec>& items) {
    nlohmann::json out_items = nlohmann::json::array();
    for (const auto& item : items) {
      out_items.push_back(nlohmann::json{
          {"id", item.item_id},
          {"label", item.label},
          {"action", item.action},
          {"target_url", item.target_url},
      });
    }
    return out_items;
  };
  out["context_menu"] = menu_to_json(manifest.context_menu);
  out["toolbar"] = menu_to_json(manifest.toolbar);

  nlohmann::json schema = nlohmann::json::object();
  schema["version"] = manifest.settings_schema.version;
  nlohmann::json props = nlohmann::json::object();
  for (const auto& [key, field] : manifest.settings_schema.properties) {
    props[key] = nlohmann::json{
        {"type", field.value_type},
        {"default", field.default_value},
    };
  }
  schema["properties"] = props;
  out["settings_schema"] = schema;
  return out;
}

}  // namespace aw::integrations

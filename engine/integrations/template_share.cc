#include "integrations/template_share.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "integrations/workspace_snapshot.h"
#include "contracts/asset_manifest.h"
#include "contracts/template_release_manifest.h"
#include "nlohmann/json.hpp"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/app_paths.h"
#include "util/archive_zip.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"
#include "util/time_utils.h"

namespace aw::integrations
{
  namespace
  {
    using nlohmann::json;

    constexpr const char *kTemplateVersion = "0.2";
    constexpr const char *kShareSchemaVersion = "integrishare.v1";
    constexpr const char *kLayoutVersion = "workbench_v0";

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    std::string NowIsoUtcForPath()
    {
      const auto now = std::chrono::system_clock::now();
      const auto now_t = std::chrono::system_clock::to_time_t(now);
      std::tm tm{};
      aw::util::UtcTime(now_t, &tm);
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);
      return std::string(buf) + "Z";
    }

    std::string NowIsoUtcForLog()
    {
      const auto now = std::chrono::system_clock::now();
      const auto now_t = std::chrono::system_clock::to_time_t(now);
      std::tm tm{};
      aw::util::UtcTime(now_t, &tm);
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);
      return std::string(buf) + "Z";
    }

    bool WriteTextFile(const std::filesystem::path &path, const std::string &data,
                       std::string *error)
    {
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
          *error = "failed to write: " + path.string();
        return false;
      }
      out.write(data.data(), static_cast<std::streamsize>(data.size()));
      if (!out)
      {
        if (error)
          *error = "failed to write: " + path.string();
        return false;
      }
      return true;
    }

    std::string SanitizeUrl(std::string url)
    {
      const auto q = url.find('?');
      const auto h = url.find('#');
      size_t cut = std::string::npos;
      if (q != std::string::npos)
        cut = q;
      if (h != std::string::npos)
        cut = (cut == std::string::npos) ? h : std::min(cut, h);
      if (cut != std::string::npos)
      {
        url.resize(cut);
      }
      return url;
    }

    std::string SanitizeFileName(const std::string &input)
    {
      std::string out;
      out.reserve(input.size());
      for (unsigned char c : input)
      {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
        {
          out.push_back(static_cast<char>(c));
        }
        else if (c == ' ' || c == '\t')
        {
          out.push_back('_');
        }
      }
      if (out.empty())
      {
        return "template";
      }
      return out;
    }

    bool EndsWith(const std::string &value, const std::string &suffix)
    {
      if (value.size() < suffix.size())
      {
        return false;
      }
      return std::equal(suffix.rbegin(), suffix.rend(), value.rbegin());
    }

    std::string TemplateIdFromZip(const std::filesystem::path &zip_path)
    {
      std::string stem = zip_path.stem().string();
      const std::string suffix = ".integritellent-template";
      if (EndsWith(stem, suffix))
      {
        stem = stem.substr(0, stem.size() - suffix.size());
      }
      return stem.empty() ? zip_path.filename().string() : stem;
    }

    std::optional<json> ParseJsonMaybe(const std::optional<std::string> &value)
    {
      if (!value || value->empty())
      {
        return std::nullopt;
      }
      try
      {
        return aw::util::ParseJsonStrict(*value);
      }
      catch (...)
      {
        return std::nullopt;
      }
    }

    std::string DumpJsonOrEmpty(const json &value, std::string *error)
    {
      try
      {
        return aw::util::DumpCanonical(value);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return std::string();
      }
    }

    bool ReadJsonFile(const std::filesystem::path &path, json *out,
                      std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "json output is null";
        return false;
      }
      auto bytes = aw::util::ReadFileBytes(path);
      if (!bytes)
      {
        if (error)
          *error = "failed to read: " + path.string();
        return false;
      }
      try
      {
        const std::string text(reinterpret_cast<const char *>(bytes->data()), bytes->size());
        *out = aw::util::ParseJsonStrict(text);
      }
      catch (const std::exception &e)
      {
        if (error)
          *error = e.what();
        return false;
      }
      return true;
    }

    std::optional<std::string> ReadPropText(const store::PropertyMap &props,
                                            const std::string &key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::nullopt;
      }
      try
      {
        const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
        if (parsed.is_string())
        {
          return parsed.get<std::string>();
        }
      }
      catch (...)
      {
      }
      return std::nullopt;
    }

    bool ReadPropBool(const store::PropertyMap &props,
                      const std::string &key,
                      bool fallback)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return fallback;
      }
      try
      {
        const auto parsed = aw::util::ParseJsonStrict(it->second.value_json);
        if (parsed.is_boolean())
        {
          return parsed.get<bool>();
        }
      }
      catch (...)
      {
      }
      return fallback;
    }

    bool IsSafeRelPath(const std::filesystem::path &rel)
    {
      if (rel.is_absolute())
        return false;
      for (const auto &part : rel)
      {
        if (part == "..")
          return false;
      }
      return true;
    }

    bool StartsWith(const std::string &value, const std::string &prefix)
    {
      if (value.size() < prefix.size())
        return false;
      return std::equal(prefix.begin(), prefix.end(), value.begin());
    }

    bool CopyFileIfPresent(const std::filesystem::path &src,
                           const std::filesystem::path &dst,
                           std::string *error)
    {
      std::error_code ec;
      if (!std::filesystem::exists(src, ec) || ec)
      {
        return false;
      }
      aw::util::EnsureDir(dst.parent_path());
      std::filesystem::copy_file(src, dst,
                                 std::filesystem::copy_options::overwrite_existing, ec);
      if (ec)
      {
        if (error)
          *error = ec.message();
        return false;
      }
      return true;
    }

    std::string BuildReadmeText(const std::string &name,
                                const std::string &description,
                                bool include_urls,
                                bool include_scroll,
                                bool include_screenshot,
                                bool include_mhtml)
    {
      std::string out;
      out.append("# Integritellent Workbench Template\n\n");
      out.append("Name: ");
      out.append(name.empty() ? "Template" : name);
      out.append("\n");
      if (!description.empty())
      {
        out.append("Description: ");
        out.append(description);
        out.append("\n");
      }
      out.append("\nIncludes:\n");
      out.append("- Canvas layout (panes + tabs)\n");
      out.append(std::string("- URLs: ") + (include_urls ? "yes" : "no") + "\n");
      out.append(std::string("- Scroll: ") + (include_scroll ? "yes" : "no") + "\n");
      out.append(std::string("- Screenshot: ") + (include_screenshot ? "yes" : "no") + "\n");
      out.append(std::string("- MHTML: ") + (include_mhtml ? "yes" : "no") + "\n\n");
      out.append("Privacy: URLs/scroll/screenshots/MHTML are opt-in on export.\n");
      out.append("Import: Settings -> Share Defaults -> Import Template...\n");
      return out;
    }

    std::string BuildShareCardText(const std::string &name)
    {
      std::string out;
      out.append("Integritellent Workbench template: ");
      out.append(name.empty() ? "Template" : name);
      out.append("\n");
      out.append("Canvas layout + tabs. Privacy-safe defaults (URLs/content off).\n");
      out.append("Import: Settings -> Share Defaults -> Import Template...\n");
      return out;
    }

    bool ValidateManifest(const json &manifest, std::string *error)
    {
      if (!manifest.is_object())
      {
        if (error)
          *error = "manifest is not an object";
        return false;
      }
      const std::string schema_version = manifest.value("schema_version", "");
      const std::string version = manifest.value("template_version", "");
      if (!schema_version.empty())
      {
        if (schema_version != kShareSchemaVersion)
        {
          if (error)
            *error = "manifest schema_version mismatch";
          return false;
        }
        if (!manifest.contains("contents") || !manifest.at("contents").is_array())
        {
          if (error)
            *error = "manifest contents must be an array";
          return false;
        }
        if (!manifest.contains("hashes") || !manifest.at("hashes").is_object())
        {
          if (error)
            *error = "manifest hashes must be an object";
          return false;
        }
      }
      else
      {
        if (version != kTemplateVersion)
        {
          if (error)
            *error = "manifest template_version mismatch";
          return false;
        }

        aw::engine::contracts::TemplateReleaseManifest release_manifest;
        return aw::engine::contracts::ParseTemplateReleaseManifest(manifest, &release_manifest, error);
      }
      return true;
    }

    std::optional<std::string> FileSha256Hex(const std::filesystem::path &path,
                                             std::string *error)
    {
      auto bytes = aw::util::ReadFileBytes(path);
      if (!bytes)
      {
        if (error)
          *error = "failed to read: " + path.string();
        return std::nullopt;
      }
      const std::string text(reinterpret_cast<const char *>(bytes->data()), bytes->size());
      return aw::util::Sha256Hex(text);
    }

    std::string NormalizePolicy(const std::string &value)
    {
      const auto lower = aw::util::ToLowerAscii(value);
      if (lower == "overwrite")
      {
        return "overwrite";
      }
      return "copy";
    }

    bool IsContentSelected(const std::unordered_set<std::string> &selected,
                           const std::string &content_type)
    {
      return selected.empty() || selected.count(content_type) > 0;
    }

    std::filesystem::path ResolveAppDataDir(const std::filesystem::path &param)
    {
      if (!param.empty())
      {
        return param;
      }
      return util::GetAppDataDir();
    }

    struct TemplateTab
    {
      std::string template_id;
      std::string title;
      std::string url;
      std::string color;
      std::string resume_state;
      std::optional<json> last_scroll;
      std::optional<json> offline_artifacts;
      int64_t position = 0;
    };

    struct TemplatePane
    {
      std::string template_id;
      std::string tab_id;
      std::string env_id;
      double x = 0.0;
      double y = 0.0;
      double w = 420.0;
      double h = 280.0;
      int64_t z_index = 0;
      bool is_focused = false;
    };

    bool ParseTemplateTabs(const json &layout,
                           std::vector<TemplateTab> *tabs,
                           std::string *error)
    {
      if (!tabs)
      {
        if (error)
          *error = "tabs output is null";
        return false;
      }
      tabs->clear();
      if (!layout.contains("tabs") || !layout.at("tabs").is_array())
      {
        if (error)
          *error = "layout missing tabs";
        return false;
      }
      int64_t idx = 0;
      for (const auto &entry : layout.at("tabs"))
      {
        if (!entry.is_object())
        {
          if (error)
            *error = "tab entry must be object";
          return false;
        }
        TemplateTab tab;
        tab.template_id = entry.value("tab_id", "");
        if (tab.template_id.empty())
        {
          if (error)
            *error = "tab_id missing";
          return false;
        }
        tab.title = entry.value("title_last", "");
        tab.url = entry.value("url_last", "");
        tab.color = entry.value("color", "#94a3b8");
        tab.resume_state = entry.value("resume_state", "unloaded");
        if (entry.contains("last_scroll") && entry.at("last_scroll").is_object())
        {
          tab.last_scroll = entry.at("last_scroll");
        }
        if (entry.contains("offline_artifacts") && entry.at("offline_artifacts").is_object())
        {
          tab.offline_artifacts = entry.at("offline_artifacts");
        }
        if (entry.contains("position") && entry.at("position").is_number_integer())
        {
          tab.position = entry.at("position").get<int64_t>();
        }
        else
        {
          tab.position = idx;
        }
        tabs->push_back(std::move(tab));
        idx++;
      }
      std::sort(tabs->begin(), tabs->end(), [](const TemplateTab &a, const TemplateTab &b)
                { return a.position < b.position; });
      return true;
    }

    bool ParseTemplatePanes(const json &layout,
                            std::vector<TemplatePane> *panes,
                            std::string *error)
    {
      if (!panes)
      {
        if (error)
          *error = "panes output is null";
        return false;
      }
      panes->clear();
      if (!layout.contains("panes") || !layout.at("panes").is_array())
      {
        if (error)
          *error = "layout missing panes";
        return false;
      }
      int64_t idx = 0;
      for (const auto &entry : layout.at("panes"))
      {
        if (!entry.is_object())
        {
          if (error)
            *error = "pane entry must be object";
          return false;
        }
        TemplatePane pane;
        pane.template_id = entry.value("pane_id", "");
        pane.tab_id = entry.value("tab_id", "");
        pane.env_id = entry.value("env_id", "");
        if (pane.tab_id.empty())
        {
          if (error)
            *error = "pane tab_id missing";
          return false;
        }
        pane.x = entry.value("x", 0.0);
        pane.y = entry.value("y", 0.0);
        pane.w = entry.value("w", 420.0);
        pane.h = entry.value("h", 280.0);
        pane.z_index = entry.value("z_index", static_cast<int64_t>(idx));
        pane.is_focused = entry.value("is_focused", false);
        panes->push_back(std::move(pane));
        idx++;
      }
      std::sort(panes->begin(), panes->end(), [](const TemplatePane &a, const TemplatePane &b)
                { return a.z_index < b.z_index; });
      return true;
    }

    void BuildTemplateLayoutProjection(const std::vector<store::DesktopNodeRow> &nodes,
                                       std::vector<TemplateTab> *tabs,
                                       std::vector<TemplatePane> *panes)
    {
      if (!tabs || !panes)
      {
        return;
      }
      tabs->clear();
      panes->clear();

      std::vector<const store::DesktopNodeRow *> pane_nodes;
      for (const auto &node : nodes)
      {
        if (node.node_type == "pane")
        {
          pane_nodes.push_back(&node);
        }
      }

      std::sort(pane_nodes.begin(), pane_nodes.end(), [](const auto *a, const auto *b)
                {
                  if (a->z_index != b->z_index)
                  {
                    return a->z_index < b->z_index;
                  }
                  return a->node_id < b->node_id;
                });

      for (const auto *node : pane_nodes)
      {
        TemplatePane pane;
        pane.template_id = node->node_id;
        pane.tab_id = node->source_tab_id.value_or(node->node_id);
        pane.x = node->x;
        pane.y = node->y;
        pane.w = node->w;
        pane.h = node->h;
        pane.z_index = node->z_index;
        pane.is_focused = node->is_focused;
        panes->push_back(std::move(pane));
      }

      std::vector<const store::DesktopNodeRow *> tab_source_nodes = pane_nodes;
      std::sort(tab_source_nodes.begin(), tab_source_nodes.end(), [](const auto *a, const auto *b)
                {
                  const int a_rank = a->state == "open" ? 0 : 1;
                  const int b_rank = b->state == "open" ? 0 : 1;
                  if (a_rank != b_rank)
                  {
                    return a_rank < b_rank;
                  }
                  if (a->z_index != b->z_index)
                  {
                    return a->z_index < b->z_index;
                  }
                  return a->node_id < b->node_id;
                });

      std::unordered_set<std::string> seen_tabs;
      int64_t position = 0;
      for (const auto *node : tab_source_nodes)
      {
        const std::string tab_id = node->source_tab_id.value_or(node->node_id);
        if (!seen_tabs.insert(tab_id).second)
        {
          continue;
        }

        TemplateTab tab;
        tab.template_id = tab_id;
        tab.title = node->title.value_or("");
        tab.url = node->url.value_or("");
        tab.color = node->color.value_or("#94a3b8");
        tab.resume_state = node->resume_state.value_or("unloaded");
        if (auto scroll = ParseJsonMaybe(node->last_scroll_json); scroll && scroll->is_object())
        {
          tab.last_scroll = *scroll;
        }
        if (auto artifacts = ParseJsonMaybe(node->offline_artifacts_json); artifacts && artifacts->is_object())
        {
          tab.offline_artifacts = *artifacts;
        }
        tab.position = position++;
        tabs->push_back(std::move(tab));
      }
    }

  } // namespace

  TemplateExportResult ExportTemplateSafe(const TemplateExportParams &params)
  {
    TemplateExportResult result;
    try
    {
      if (params.workspace_id.empty())
      {
        result.error = "workspace_id is required";
        return result;
      }

      store::StoreDbConfig db_config;
      if (params.workspace_db_path)
      {
        db_config.db_path = *params.workspace_db_path;
      }
      store::StoreDb db(db_config);
      auto open = db.Open();
      if (!open.ok)
      {
        result.error = open.error.empty() ? "failed to open workspace db" : open.error;
        return result;
      }
      store::StoreApi api(&db);
      std::string err;
      auto workspace = api.GetWorkspace(params.workspace_id, &err);
      if (!workspace)
      {
        result.error = err.empty() ? "workspace not found" : err;
        return result;
      }

      std::vector<store::DesktopNodeRow> nodes;
      if (!api.ListDesktopNodes(params.workspace_id, &nodes, &err))
      {
        result.error = err.empty() ? "failed to list desktop nodes" : err;
        return result;
      }
      std::vector<TemplateTab> tabs;
      std::vector<TemplatePane> panes;
      BuildTemplateLayoutProjection(nodes, &tabs, &panes);
      std::vector<store::EnvironmentRow> environments;
      if (!api.ListEnvironments(&environments, &err))
      {
        result.error = err.empty() ? "failed to list environments" : err;
        return result;
      }
      std::vector<store::PaneEnvBindingRow> pane_env_bindings;
      if (!api.ListPaneEnvironmentBindings(&pane_env_bindings, &err))
      {
        result.error = err.empty() ? "failed to list pane env bindings" : err;
        return result;
      }

      struct SnapshotExportItem
      {
        std::string snapshot_id;
        std::string scope;
        std::string scope_id;
        std::string title;
        std::string kind;
        std::string reason;
        bool pinned = false;
        int64_t created_at_ms = 0;
        std::string payload_ref;
      };
      std::vector<SnapshotExportItem> snapshot_items;
      std::unordered_set<std::string> seen_snapshot_ids;
      auto collect_snapshots = [&](const std::string &scope,
                                   const std::string &scope_id,
                                   const std::string &relation_type) -> bool
      {
        std::vector<store::RelationRow> rels;
        if (!api.ListRelationsFrom(scope_id, relation_type, &rels, &err))
        {
          result.error = err.empty() ? "failed to list snapshot relations" : err;
          return false;
        }
        for (const auto &rel : rels)
        {
          if (!seen_snapshot_ids.insert(rel.to_id).second)
          {
            continue;
          }
          const auto block = api.GetBlock(rel.to_id, &err);
          if (!block || block->block.type != "snapshot")
          {
            continue;
          }
          SnapshotExportItem item;
          item.snapshot_id = block->block.id;
          item.scope = scope;
          item.scope_id = scope_id;
          item.title = ReadPropText(block->properties, "_title").value_or("");
          item.kind = ReadPropText(block->properties, "_kind").value_or("manual");
          item.reason = ReadPropText(block->properties, "_reason").value_or("manual_freeze");
          item.pinned = ReadPropBool(block->properties, "_pinned", false);
          item.created_at_ms = block->block.created_at_ms;
          item.payload_ref = ReadPropText(block->properties, "_payload_ref").value_or("");
          if (item.payload_ref.empty())
          {
            continue;
          }
          snapshot_items.push_back(std::move(item));
        }
        return true;
      };
      if (!collect_snapshots("workspace",
                             integrations::kWorkspaceRootBlockId,
                             integrations::kWorkspaceSnapshotRelation))
      {
        return result;
      }
      for (const auto &pane : panes)
      {
        if (!collect_snapshots("pane", pane.template_id, integrations::kPaneSnapshotRelation))
        {
          return result;
        }
      }

      json layout = json::object();
      layout["layout_version"] = kLayoutVersion;
      layout["exported_at_ms"] = NowUnixMs();

      json workspace_json = json::object();
      workspace_json["name"] = workspace->name;
      if (workspace->layout_version)
      {
        workspace_json["layout_version"] = *workspace->layout_version;
      }
      if (auto prefs = ParseJsonMaybe(workspace->ui_prefs_json))
      {
        if (prefs->is_object())
        {
          workspace_json["ui_prefs"] = *prefs;
        }
      }
      layout["workspace"] = workspace_json;
      layout["env"] = json::object();
      layout["env"]["environments"] = json::array();
      std::string default_env_id;
      for (const auto &env : environments)
      {
        json row = json::object();
        row["env_id"] = env.env_id;
        row["name"] = env.name;
        row["is_default"] = env.is_default;
        if (env.metadata_json)
        {
          if (auto meta = ParseJsonMaybe(env.metadata_json); meta && meta->is_object())
          {
            row["metadata"] = *meta;
          }
        }
        layout["env"]["environments"].push_back(std::move(row));
        if (default_env_id.empty() && env.is_default)
        {
          default_env_id = env.env_id;
        }
      }
      if (default_env_id.empty() && !environments.empty())
      {
        default_env_id = environments.front().env_id;
      }
      layout["env"]["default_env_id"] =
          default_env_id.empty() ? json(nullptr) : json(default_env_id);

      const auto workspace_root = util::GetWorkspaceRootPath(params.workspace_id);
      const bool include_offline = params.include_mhtml || params.include_screenshot;

      layout["tabs"] = json::array();
      for (const auto &tab : tabs)
      {
        json item = json::object();
        item["tab_id"] = tab.template_id;
        item["title_last"] = tab.title;
        item["color"] = tab.color;
        item["position"] = tab.position;
        if (params.include_urls && !tab.url.empty())
        {
          item["url_last"] = SanitizeUrl(tab.url);
        }
        if (params.include_scroll)
        {
          if (tab.last_scroll.has_value())
          {
            item["last_scroll"] = tab.last_scroll.value();
          }
        }

        bool mhtml_present = false;
        bool screenshot_present = false;
        if (include_offline)
        {
          if (tab.offline_artifacts.has_value() && tab.offline_artifacts->is_object())
          {
            auto artifacts = tab.offline_artifacts.value();
            auto mhtml = artifacts.value("mhtml_relpath", "");
            auto screenshot = artifacts.value("screenshot_relpath", "");
            if (!params.include_mhtml)
            {
              artifacts["mhtml_relpath"] = nullptr;
            }
            if (!params.include_screenshot)
            {
              artifacts["screenshot_relpath"] = nullptr;
            }
            if (params.include_mhtml && !mhtml.empty())
            {
              mhtml_present = true;
            }
            if (params.include_screenshot && !screenshot.empty())
            {
              screenshot_present = true;
            }
            if ((params.include_mhtml && mhtml_present) ||
                (params.include_screenshot && screenshot_present))
            {
              item["offline_artifacts"] = std::move(artifacts);
            }
          }
        }

        std::string resume_state = "unloaded";
        if (mhtml_present)
        {
          resume_state = "offline_ready";
        }
        else if (params.include_mhtml || screenshot_present)
        {
          resume_state = "offline_unavailable";
        }
        item["resume_state"] = resume_state;
        layout["tabs"].push_back(std::move(item));
      }

      layout["panes"] = json::array();
      for (const auto &pane : panes)
      {
        json item = json::object();
        item["pane_id"] = pane.template_id;
        item["tab_id"] = pane.tab_id;
        item["x"] = pane.x;
        item["y"] = pane.y;
        item["w"] = pane.w;
        item["h"] = pane.h;
        item["z_index"] = pane.z_index;
        item["is_focused"] = pane.is_focused;
        const auto binding_it = std::find_if(
            pane_env_bindings.begin(), pane_env_bindings.end(),
            [&](const store::PaneEnvBindingRow &row)
            { return row.pane_id == pane.template_id; });
        if (binding_it != pane_env_bindings.end())
        {
          item["env_id"] = binding_it->env_id;
        }
        layout["panes"].push_back(std::move(item));
      }

      json manifest = json::object();
      manifest["template_version"] = kTemplateVersion;
      manifest["schema_version"] = kShareSchemaVersion;
      manifest["layout_version"] = kLayoutVersion;
      manifest["created_at_ms"] = NowUnixMs();
      manifest["created_at"] = NowIsoUtcForLog();
      manifest["app_version"] = util::GetAppVersion();
      manifest["commit"] = util::GetGitCommitShort();
      manifest["created_by"] = json{
          {"app", "Integritellent"},
          {"version", util::GetAppVersion()},
          {"commit", util::GetGitCommitShort()},
      };
      const std::string manifest_name =
          params.name.empty() ? workspace->name : params.name;
      manifest["name"] = manifest_name;
      if (!params.description.empty())
      {
        manifest["description"] = params.description;
      }
      manifest["workspace_name"] = workspace->name;
      manifest["template_kind"] = "template_release_projection";
      manifest["template_promotion_state"] =
          std::string(aw::engine::contracts::TemplatePromotionStateToString(params.template_promotion_state));
      manifest["source_workspace_ref"] =
          params.source_workspace_ref ? json(*params.source_workspace_ref) : json(workspace->workspace_id);
      manifest["source_asset_ref"] =
          params.source_asset_ref ? json(*params.source_asset_ref) : json(nullptr);
      manifest["source_revision_ref"] =
          params.source_revision_ref ? json(*params.source_revision_ref) : json(nullptr);
      manifest["narrative_refs"] = json::array({"README_share.md", "share_card.txt"});
      manifest["readme_ref"] = "README_share.md";
      manifest["share_card_ref"] = "share_card.txt";
      manifest["tab_count"] = static_cast<int>(tabs.size());
      manifest["pane_count"] = static_cast<int>(panes.size());
      manifest["included"] = json{
          {"urls", params.include_urls},
          {"scroll", params.include_scroll},
          {"screenshot", params.include_screenshot},
          {"mhtml", params.include_mhtml},
      };
      manifest["safety"] = json{
          {"url_sanitized", params.include_urls},
          {"query_hash_removed", params.include_urls},
      };
      manifest["env_metadata"] = json{
          {"default_env_id", layout["env"].value("default_env_id", json(nullptr))},
          {"environment_count", static_cast<int>(environments.size())},
          {"session_blob_encrypted", false},
      };
      manifest["contents"] = json::array();
      manifest["hashes"] = json::object();

      const auto appdata_dir = params.appdata_dir.value_or(util::GetAppDataDir());

      std::filesystem::path out_dir = params.out_dir;
      if (out_dir.empty())
      {
        if (params.target_user_template_library)
        {
          out_dir = appdata_dir / "templates" / SanitizeFileName(manifest_name);
        }
        else
        {
          out_dir = appdata_dir / "share_exports" / NowIsoUtcForPath();
        }
      }
      util::EnsureDir(out_dir);

      const std::string base = SanitizeFileName(manifest_name);
      const auto zip_path = out_dir / (base + ".integritellent-template.zip");
      const auto readme_path = out_dir / "README_share.md";
      const auto share_card_path = out_dir / "share_card.txt";

      const auto staging_dir = out_dir / "share_staging";
      const auto contents_dir = staging_dir / "contents";
      const auto workspace_contents_dir = contents_dir / "workspace";
      const auto env_contents_dir = contents_dir / "env";
      const auto offline_contents_dir = contents_dir / "offline";
      const auto snapshots_contents_dir = contents_dir / "snapshots";
      util::EnsureDir(staging_dir);
      util::EnsureDir(workspace_contents_dir);
      util::EnsureDir(env_contents_dir);

      std::string json_err;
      const std::string layout_text = DumpJsonOrEmpty(layout, &json_err);
      if (layout_text.empty())
      {
        result.error = json_err.empty() ? "failed to serialize layout" : json_err;
        return result;
      }
      const json env_metadata = layout.value("env", json::object());
      const std::string env_text = DumpJsonOrEmpty(env_metadata, &json_err);
      if (env_text.empty())
      {
        result.error = json_err.empty() ? "failed to serialize env metadata" : json_err;
        return result;
      }

      const std::filesystem::path layout_rel = std::filesystem::path("contents") / "workspace" / "layout.json";
      const std::filesystem::path env_rel = std::filesystem::path("contents") / "env" / "metadata.json";
      if (!WriteTextFile(staging_dir / layout_rel, layout_text, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(out_dir / "layout.json", layout_text, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(staging_dir / env_rel, env_text, &result.error))
      {
        return result;
      }

      const auto layout_hash = aw::util::Sha256Hex(layout_text);
      const auto env_hash = aw::util::Sha256Hex(env_text);
      manifest["hashes"][layout_rel.generic_string()] = "sha256:" + layout_hash;
      manifest["hashes"][env_rel.generic_string()] = "sha256:" + env_hash;
      manifest["contents"].push_back(json{
          {"type", "workspace_layout"},
          {"path", layout_rel.generic_string()},
          {"hash", "sha256:" + layout_hash},
      });
      manifest["contents"].push_back(json{
          {"type", "env_metadata"},
          {"path", env_rel.generic_string()},
          {"hash", "sha256:" + env_hash},
      });

      bool copied_offline = false;
      std::unordered_set<std::string> offline_manifest_paths;
      if (include_offline)
      {
        util::EnsureDir(offline_contents_dir);
        for (const auto &tab : tabs)
        {
          if (!tab.offline_artifacts.has_value() || !tab.offline_artifacts->is_object())
          {
            continue;
          }
          json artifacts = tab.offline_artifacts.value();
          const std::string mhtml_rel = artifacts.value("mhtml_relpath", "");
          const std::string screenshot_rel = artifacts.value("screenshot_relpath", "");
          auto copy_offline = [&](const std::string &rel_utf8)
          {
            const auto rel_path = std::filesystem::path(aw::util::Utf8ToPath(rel_utf8));
            if (!IsSafeRelPath(rel_path) || !StartsWith(rel_utf8, "offline/"))
            {
              return;
            }
            std::string copy_err;
            const auto src = workspace_root / rel_path;
            const auto dst = contents_dir / rel_path;
            if (!CopyFileIfPresent(src, dst, &copy_err))
            {
              return;
            }
            copied_offline = true;
            const auto manifest_path = (std::filesystem::path("contents") / rel_path).generic_string();
            if (offline_manifest_paths.insert(manifest_path).second)
            {
              std::string hash_err;
              const auto file_hash = FileSha256Hex(dst, &hash_err);
              if (file_hash)
              {
                manifest["hashes"][manifest_path] = "sha256:" + *file_hash;
              }
            }
          };
          if (params.include_mhtml && !mhtml_rel.empty())
          {
            copy_offline(mhtml_rel);
          }
          if (params.include_screenshot && !screenshot_rel.empty())
          {
            copy_offline(screenshot_rel);
          }
        }
      }
      if (copied_offline)
      {
        manifest["contents"].push_back(json{
            {"type", "offline_assets"},
            {"path", "contents/offline/"},
            {"files", static_cast<int>(offline_manifest_paths.size())},
        });
      }

      size_t workspace_snapshot_count = 0;
      size_t pane_snapshot_count = 0;
      if (!snapshot_items.empty())
      {
        util::EnsureDir(snapshots_contents_dir);
        json snapshot_index = json::array();
        std::unordered_set<std::string> snapshot_manifest_paths;
        for (const auto &item : snapshot_items)
        {
          if (item.payload_ref.empty())
          {
            continue;
          }
          const auto payload_rel = std::filesystem::path("contents") / "snapshots" /
                                   (item.snapshot_id + ".json");
          const auto src = appdata_dir / "workspace" / aw::util::Utf8ToPath(item.payload_ref);
          const auto dst = staging_dir / payload_rel;
          std::string copy_err;
          if (!CopyFileIfPresent(src, dst, &copy_err))
          {
            continue;
          }
          json row = json::object();
          row["snapshot_id"] = item.snapshot_id;
          row["scope"] = item.scope;
          row["scope_id"] = item.scope_id;
          row["title"] = item.title;
          row["kind"] = item.kind;
          row["reason"] = item.reason;
          row["pinned"] = item.pinned;
          row["created_at_ms"] = item.created_at_ms;
          row["path"] = payload_rel.generic_string();
          snapshot_index.push_back(std::move(row));

          const auto payload_manifest_path = payload_rel.generic_string();
          if (snapshot_manifest_paths.insert(payload_manifest_path).second)
          {
            std::string hash_err;
            const auto file_hash = FileSha256Hex(dst, &hash_err);
            if (file_hash)
            {
              manifest["hashes"][payload_manifest_path] = "sha256:" + *file_hash;
            }
          }
          if (item.scope == "workspace")
          {
            workspace_snapshot_count++;
          }
          else if (item.scope == "pane")
          {
            pane_snapshot_count++;
          }
        }

        if (!snapshot_index.empty())
        {
          const auto index_rel = std::filesystem::path("contents") / "snapshots" / "index.json";
          const std::string index_text = DumpJsonOrEmpty(snapshot_index, &json_err);
          if (index_text.empty())
          {
            result.error = json_err.empty() ? "failed to serialize snapshots index" : json_err;
            return result;
          }
          if (!WriteTextFile(staging_dir / index_rel, index_text, &result.error))
          {
            return result;
          }
          const auto index_hash = aw::util::Sha256Hex(index_text);
          manifest["hashes"][index_rel.generic_string()] = "sha256:" + index_hash;
          if (workspace_snapshot_count > 0)
          {
            manifest["contents"].push_back(json{
                {"type", "snapshots_workspace"},
                {"path", index_rel.generic_string()},
                {"hash", "sha256:" + index_hash},
                {"count", static_cast<int>(workspace_snapshot_count)},
            });
          }
          if (pane_snapshot_count > 0)
          {
            manifest["contents"].push_back(json{
                {"type", "snapshots_pane"},
                {"path", index_rel.generic_string()},
                {"hash", "sha256:" + index_hash},
                {"count", static_cast<int>(pane_snapshot_count)},
            });
          }
        }
      }

      const std::string manifest_text = DumpJsonOrEmpty(manifest, &json_err);
      if (manifest_text.empty())
      {
        result.error = json_err.empty() ? "failed to serialize manifest" : json_err;
        return result;
      }
      if (!WriteTextFile(staging_dir / "manifest.json", manifest_text, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(out_dir / "manifest.json", manifest_text, &result.error))
      {
        return result;
      }

      const std::string readme = BuildReadmeText(manifest_name, params.description,
                                                 params.include_urls,
                                                 params.include_scroll,
                                                 params.include_screenshot,
                                                 params.include_mhtml);
      if (!WriteTextFile(readme_path, readme, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(staging_dir / "README_share.md", readme, &result.error))
      {
        return result;
      }

      const std::string share_card = BuildShareCardText(manifest_name);
      if (!WriteTextFile(share_card_path, share_card, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(staging_dir / "share_card.txt", share_card, &result.error))
      {
        return result;
      }

      if (!util::CreateZipArchiveFromDirectory(staging_dir, zip_path, &result.error))
      {
        return result;
      }

      result.ok = true;
      result.output_dir = out_dir;
      result.zip_path = zip_path;
      result.readme_path = readme_path;
      result.share_card_path = share_card_path;
      result.share_card_text = share_card;
      result.template_kind = "template_release_projection";
      result.template_promotion_state =
          std::string(aw::engine::contracts::TemplatePromotionStateToString(params.template_promotion_state));
      result.source_asset_ref = params.source_asset_ref;
      result.source_revision_ref = params.source_revision_ref;
      result.source_workspace_ref =
          params.source_workspace_ref ? params.source_workspace_ref : std::optional<std::string>(workspace->workspace_id);
      result.narrative_refs = {"README_share.md", "share_card.txt"};
      result.readme_ref = "README_share.md";
      result.share_card_ref = "share_card.txt";
      result.manifest = std::move(manifest);
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
  }

  bool ReadTemplateReleaseManifestFile(const std::filesystem::path &manifest_path,
                                       engine::contracts::TemplateReleaseManifest *out,
                                       std::string *error)
  {
    json manifest;
    if (!ReadJsonFile(manifest_path, &manifest, error))
    {
      return false;
    }
    return engine::contracts::ParseTemplateReleaseManifest(manifest, out, error);
  }

  engine::contracts::TemplateRegistryEntry BuildTemplateRegistryEntry(
      const std::string &template_id,
      const engine::contracts::TemplateReleaseManifest &manifest,
      const std::filesystem::path &zip_path,
      const std::string &source)
  {
    const auto folder = zip_path.parent_path();
    engine::contracts::TemplateRegistryEntry entry;
    entry.id = template_id;
    entry.name = manifest.name;
    entry.description = manifest.description;
    entry.tab_count = manifest.tab_count;
    entry.pane_count = manifest.pane_count;
    entry.template_kind = manifest.template_kind;
    entry.template_promotion_state = manifest.template_promotion_state;
    entry.source_asset_ref = manifest.source_asset_ref;
    entry.source_revision_ref = manifest.source_revision_ref;
    entry.source_workspace_ref = manifest.source_workspace_ref;
    entry.narrative_refs = manifest.narrative_refs;
    entry.included = manifest.included;
    entry.zip_path = zip_path.string();
    entry.folder_path = folder.string();
    if (manifest.readme_ref)
    {
      entry.readme_path = (folder / aw::util::Utf8ToPath(*manifest.readme_ref)).string();
    }
    if (manifest.share_card_ref)
    {
      entry.share_card_path = (folder / aw::util::Utf8ToPath(*manifest.share_card_ref)).string();
    }
    entry.source = source;
    return entry;
  }

  nlohmann::json BuildTemplateRegistryEntryJson(
      const std::string &template_id,
      const engine::contracts::TemplateReleaseManifest &manifest,
      const std::filesystem::path &zip_path,
      const std::string &source)
  {
    return engine::contracts::TemplateRegistryEntryToJson(
        BuildTemplateRegistryEntry(template_id, manifest, zip_path, source));
  }

  std::vector<nlohmann::json> CollectTemplateRegistryEntries(const std::filesystem::path &root,
                                                             const std::string &source)
  {
    std::vector<engine::contracts::TemplateRegistryEntry> entries;
    std::error_code ec;
    if (root.empty() || !std::filesystem::exists(root, ec) || ec)
    {
      return {};
    }

    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         it != std::filesystem::recursive_directory_iterator();
         it.increment(ec))
    {
      if (ec || !it->is_regular_file())
      {
        continue;
      }

      const auto path = it->path();
      const auto filename = path.filename().string();
      if (!EndsWith(filename, ".integritellent-template.zip"))
      {
        continue;
      }

      const auto manifest_path = path.parent_path() / "manifest.json";
      engine::contracts::TemplateReleaseManifest manifest;
      std::string error;
      if (!ReadTemplateReleaseManifestFile(manifest_path, &manifest, &error))
      {
        continue;
      }
      entries.push_back(BuildTemplateRegistryEntry(
          TemplateIdFromZip(path),
          manifest,
          path,
          source));
    }

    std::sort(entries.begin(), entries.end(), [](const auto &lhs, const auto &rhs)
              {
                if (lhs.name != rhs.name)
                {
                  return lhs.name < rhs.name;
                }
                return lhs.id < rhs.id;
              });

    std::vector<nlohmann::json> out;
    out.reserve(entries.size());
    for (const auto &entry : entries)
    {
      out.push_back(engine::contracts::TemplateRegistryEntryToJson(entry));
    }
    return out;
  }

  TemplateImportResult ImportTemplateSafe(const TemplateImportParams &params)
  {
    TemplateImportResult result;
    try
    {
      if (params.zip_path.empty())
      {
        result.error = "zip_path is required";
        return result;
      }

      const auto appdata_dir = ResolveAppDataDir(params.appdata_dir);
      const auto temp_dir = appdata_dir / "imports" / ("tmp_" + NowIsoUtcForPath());
      util::EnsureDir(temp_dir);
      if (!util::ExtractZipArchive(params.zip_path, temp_dir, &result.error))
      {
        return result;
      }

      const auto manifest_path = temp_dir / "manifest.json";
      const auto layout_v2_path = temp_dir / "contents" / "workspace" / "layout.json";
      const auto layout_legacy_path = temp_dir / "layout.json";
      const auto env_v2_path = temp_dir / "contents" / "env" / "metadata.json";
      const auto snapshots_index_v2_path = temp_dir / "contents" / "snapshots" / "index.json";
      std::error_code ec;
      if (!std::filesystem::exists(manifest_path, ec))
      {
        result.error = "manifest.json missing from template zip";
        return result;
      }

      json manifest;
      if (!ReadJsonFile(manifest_path, &manifest, &result.error))
      {
        return result;
      }
      if (!ValidateManifest(manifest, &result.error))
      {
        return result;
      }

      if (manifest.contains("source_asset_ref") && manifest.at("source_asset_ref").is_string())
      {
        result.source_asset_ref = manifest.at("source_asset_ref").get<std::string>();
      }
      if (manifest.contains("source_revision_ref") && manifest.at("source_revision_ref").is_string())
      {
        result.source_revision_ref = manifest.at("source_revision_ref").get<std::string>();
      }
      if (manifest.contains("source_workspace_ref") && manifest.at("source_workspace_ref").is_string())
      {
        result.source_workspace_ref = manifest.at("source_workspace_ref").get<std::string>();
      }
      if (manifest.contains("template_promotion_state") && manifest.at("template_promotion_state").is_string())
      {
        result.template_promotion_state = manifest.at("template_promotion_state").get<std::string>();
      }
      if (manifest.contains("narrative_refs") && manifest.at("narrative_refs").is_array())
      {
        for (const auto &entry : manifest.at("narrative_refs"))
        {
          if (entry.is_string())
          {
            result.narrative_refs.push_back(entry.get<std::string>());
          }
        }
      }
      if (manifest.contains("readme_ref") && manifest.at("readme_ref").is_string())
      {
        result.readme_ref = manifest.at("readme_ref").get<std::string>();
        const auto readme_path = temp_dir / aw::util::Utf8ToPath(*result.readme_ref);
        std::error_code ref_ec;
        if (std::filesystem::exists(readme_path, ref_ec) && !ref_ec)
        {
          result.readme_path = readme_path.string();
        }
      }
      if (manifest.contains("share_card_ref") && manifest.at("share_card_ref").is_string())
      {
        result.share_card_ref = manifest.at("share_card_ref").get<std::string>();
        const auto share_card_path = temp_dir / aw::util::Utf8ToPath(*result.share_card_ref);
        std::error_code ref_ec;
        if (std::filesystem::exists(share_card_path, ref_ec) && !ref_ec)
        {
          result.share_card_path = share_card_path.string();
        }
      }

      std::filesystem::path layout_path;
      if (std::filesystem::exists(layout_v2_path, ec))
      {
        layout_path = layout_v2_path;
      }
      else if (std::filesystem::exists(layout_legacy_path, ec))
      {
        layout_path = layout_legacy_path;
      }
      else
      {
        result.error = "workspace layout missing from share zip";
        return result;
      }

      json layout;
      if (!ReadJsonFile(layout_path, &layout, &result.error))
      {
        return result;
      }
      if (!layout.is_object())
      {
        result.error = "layout is not an object";
        return result;
      }

      json env_metadata = json::object();
      if (std::filesystem::exists(env_v2_path, ec))
      {
        if (!ReadJsonFile(env_v2_path, &env_metadata, &result.error))
        {
          return result;
        }
        if (!env_metadata.is_object())
        {
          result.error = "env metadata is not an object";
          return result;
        }
      }
      else if (layout.contains("env") && layout.at("env").is_object())
      {
        env_metadata = layout.at("env");
      }

      json snapshots_index = json::array();
      if (std::filesystem::exists(snapshots_index_v2_path, ec))
      {
        if (!ReadJsonFile(snapshots_index_v2_path, &snapshots_index, &result.error))
        {
          return result;
        }
        if (!snapshots_index.is_array())
        {
          result.error = "snapshots index is not an array";
          return result;
        }
      }

      auto path_exists = [&](const std::filesystem::path &path) -> bool
      {
        std::error_code exists_ec;
        return std::filesystem::exists(path, exists_ec) && !exists_ec;
      };

      std::unordered_set<std::string> available_content_types;
      if (manifest.contains("contents") && manifest.at("contents").is_array())
      {
        for (const auto &entry : manifest.at("contents"))
        {
          if (!entry.is_object())
          {
            continue;
          }
          const auto type = aw::util::ToLowerAscii(entry.value("type", ""));
          if (!type.empty())
          {
            available_content_types.insert(type);
          }
        }
      }
      if (path_exists(layout_path))
      {
        available_content_types.insert("workspace_layout");
      }
      if (path_exists(env_v2_path) || (layout.contains("env") && layout.at("env").is_object()))
      {
        available_content_types.insert("env_metadata");
      }
      if (path_exists(temp_dir / "contents" / "offline") || path_exists(temp_dir / "offline"))
      {
        available_content_types.insert("offline_assets");
      }
      if (path_exists(snapshots_index_v2_path))
      {
        bool has_workspace = false;
        bool has_pane = false;
        for (const auto &entry : snapshots_index)
        {
          if (!entry.is_object())
          {
            continue;
          }
          const auto scope = aw::util::ToLowerAscii(entry.value("scope", ""));
          if (scope == "pane")
          {
            has_pane = true;
          }
          else
          {
            has_workspace = true;
          }
        }
        if (has_workspace)
        {
          available_content_types.insert("snapshots_workspace");
        }
        if (has_pane)
        {
          available_content_types.insert("snapshots_pane");
        }
      }

      std::unordered_set<std::string> selected_content_types;
      for (const auto &entry : params.selected_content_types)
      {
        const auto type = aw::util::ToLowerAscii(entry);
        if (!type.empty())
        {
          selected_content_types.insert(type);
        }
      }
      if (selected_content_types.empty())
      {
        selected_content_types = available_content_types;
      }

      const bool import_workspace_layout =
          IsContentSelected(selected_content_types, "workspace_layout") &&
          available_content_types.count("workspace_layout") > 0;
      const bool import_env_metadata =
          IsContentSelected(selected_content_types, "env_metadata") &&
          available_content_types.count("env_metadata") > 0;
      bool import_offline_assets =
          IsContentSelected(selected_content_types, "offline_assets") &&
          available_content_types.count("offline_assets") > 0;
      bool import_snapshots_workspace =
          IsContentSelected(selected_content_types, "snapshots_workspace") &&
          available_content_types.count("snapshots_workspace") > 0;
      bool import_snapshots_pane =
          IsContentSelected(selected_content_types, "snapshots_pane") &&
          available_content_types.count("snapshots_pane") > 0;

      if (import_offline_assets && !import_workspace_layout)
      {
        result.error = "offline_assets import requires workspace_layout import";
        return result;
      }
      if ((import_snapshots_workspace || import_snapshots_pane) && !import_workspace_layout)
      {
        result.error = "snapshot import requires workspace_layout import";
        return result;
      }
      if (!import_workspace_layout)
      {
        import_offline_assets = false;
        import_snapshots_workspace = false;
        import_snapshots_pane = false;
      }

      std::vector<TemplateTab> tabs;
      std::vector<TemplatePane> panes;
      if (import_workspace_layout)
      {
        if (!ParseTemplateTabs(layout, &tabs, &result.error))
        {
          return result;
        }
        if (!ParseTemplatePanes(layout, &panes, &result.error))
        {
          return result;
        }
      }

      store::StoreDbConfig cfg;
      cfg.db_path = params.workspace_db_path.value_or(appdata_dir / "workspace" / "integritellent.db");
      store::StoreDb db(cfg);
      auto open = db.Open();
      if (!open.ok)
      {
        result.error = open.error.empty() ? "failed to open workspace db" : open.error;
        return result;
      }
      store::StoreApi api(&db);

      std::string workspace_id;
      std::unordered_map<std::string, std::string> tab_id_map;
      std::unordered_map<std::string, std::string> pane_id_map;
      auto unique_copy_name = [](const std::string &base,
                                 const std::unordered_set<std::string> &taken) -> std::string
      {
        std::string seed = base.empty() ? "Imported Template" : base;
        if (taken.count(seed) == 0)
        {
          return seed;
        }
        std::string candidate = seed + " (imported)";
        if (taken.count(candidate) == 0)
        {
          return candidate;
        }
        for (int i = 2; i < 10000; i++)
        {
          candidate = seed + " (imported " + std::to_string(i) + ")";
          if (taken.count(candidate) == 0)
          {
            return candidate;
          }
        }
        return seed + " (imported x)";
      };

      auto add_imported_type = [&](const std::string &type)
      {
        if (std::find(result.imported_content_types.begin(),
                      result.imported_content_types.end(),
                      type) == result.imported_content_types.end())
        {
          result.imported_content_types.push_back(type);
        }
      };

      const std::string workspace_conflict_policy =
          NormalizePolicy(params.workspace_conflict_policy);
      const std::string requested_env_conflict_policy =
          NormalizePolicy(params.env_conflict_policy);
      // v1 env import policy: conflicts always create a new environment copy.
      const std::string env_conflict_policy = "copy";
      (void)requested_env_conflict_policy;

      std::unordered_map<std::string, std::string> env_id_map;
      std::string imported_default_env_id;

      if (import_env_metadata && env_metadata.is_object())
      {
        struct ImportEnvRow
        {
          std::string env_id;
          std::string name;
          bool is_default = false;
          std::optional<std::string> metadata_json;
        };
        std::vector<ImportEnvRow> source_envs;
        const std::string source_default_env_id = env_metadata.value("default_env_id", "");
        if (env_metadata.contains("environments") && env_metadata.at("environments").is_array())
        {
          for (const auto &entry : env_metadata.at("environments"))
          {
            if (!entry.is_object())
            {
              continue;
            }
            ImportEnvRow row;
            row.env_id = entry.value("env_id", "");
            row.name = entry.value("name", "");
            row.is_default = entry.value("is_default", false);
            if (entry.contains("metadata") && entry.at("metadata").is_object())
            {
              row.metadata_json = aw::util::DumpCanonical(entry.at("metadata"));
            }
            if (row.name.empty())
            {
              row.name = "Environment";
            }
            if (row.is_default || (!source_default_env_id.empty() &&
                                   !row.env_id.empty() &&
                                   row.env_id == source_default_env_id))
            {
              row.is_default = true;
            }
            source_envs.push_back(std::move(row));
          }
        }

        std::string env_err;
        std::vector<store::EnvironmentRow> existing_envs;
        if (!api.ListEnvironments(&existing_envs, &env_err))
        {
          result.error = env_err.empty() ? "failed to list environments" : env_err;
          return result;
        }
        std::unordered_set<std::string> taken_env_names;
        for (const auto &env : existing_envs)
        {
          taken_env_names.insert(env.name);
        }

        for (const auto &src_env : source_envs)
        {
          std::string target_env_id;
          if (env_conflict_policy == "overwrite")
          {
            std::optional<store::EnvironmentRow> target_env;
            if (!src_env.env_id.empty())
            {
              target_env = api.GetEnvironment(src_env.env_id, &env_err);
              if (!env_err.empty())
              {
                result.error = env_err;
                return result;
              }
            }
            if (!target_env)
            {
              auto it = std::find_if(existing_envs.begin(), existing_envs.end(),
                                     [&](const store::EnvironmentRow &entry)
                                     { return entry.name == src_env.name; });
              if (it != existing_envs.end())
              {
                target_env = *it;
              }
            }

            if (target_env)
            {
              target_env_id = target_env->env_id;
              store::EnvironmentRow upsert = *target_env;
              upsert.name = src_env.name;
              upsert.metadata_json = src_env.metadata_json;
              upsert.is_default = false;
              upsert.updated_at_ms = NowUnixMs();
              if (!api.UpsertEnvironmentRow(upsert, &env_err))
              {
                result.error = env_err.empty() ? "failed to update environment" : env_err;
                return result;
              }
            }
          }

          if (target_env_id.empty())
          {
            std::string create_name = src_env.name;
            if (env_conflict_policy != "overwrite")
            {
              create_name = unique_copy_name(create_name, taken_env_names);
            }
            store::EnvironmentRow created_env;
            if (!api.CreateEnvironment(create_name, false, &created_env, &env_err))
            {
              result.error = env_err.empty() ? "failed to create environment" : env_err;
              return result;
            }
            if (src_env.metadata_json)
            {
              created_env.metadata_json = src_env.metadata_json;
              created_env.updated_at_ms = NowUnixMs();
              if (!api.UpsertEnvironmentRow(created_env, &env_err))
              {
                result.error = env_err.empty() ? "failed to update environment metadata"
                                               : env_err;
                return result;
              }
            }
            target_env_id = created_env.env_id;
            taken_env_names.insert(created_env.name);
          }

          if (!src_env.env_id.empty())
          {
            env_id_map[src_env.env_id] = target_env_id;
          }
          if (src_env.is_default && imported_default_env_id.empty())
          {
            imported_default_env_id = target_env_id;
          }
        }
        if (!imported_default_env_id.empty())
        {
          if (!api.SetDefaultEnvironment(imported_default_env_id, &env_err))
          {
            result.error = env_err.empty() ? "failed to set default environment" : env_err;
            return result;
          }
        }
        add_imported_type("env_metadata");
      }

      std::string fallback_default_env_id;
      {
        std::string env_err;
        std::vector<store::EnvironmentRow> env_rows;
        if (!api.ListEnvironments(&env_rows, &env_err))
        {
          result.error = env_err.empty() ? "failed to list environments" : env_err;
          return result;
        }
        for (const auto &row : env_rows)
        {
          if (row.is_default)
          {
            fallback_default_env_id = row.env_id;
            break;
          }
        }
        if (fallback_default_env_id.empty() && !env_rows.empty())
        {
          fallback_default_env_id = env_rows.front().env_id;
        }
      }

      if (import_workspace_layout)
      {
        std::string desired_workspace_name = manifest.value("workspace_name", "");
        if (desired_workspace_name.empty())
        {
          desired_workspace_name = manifest.value("name", "");
        }
        if (desired_workspace_name.empty() &&
            layout.contains("workspace") && layout.at("workspace").is_object())
        {
          desired_workspace_name = layout.at("workspace").value("name", "");
        }
        if (desired_workspace_name.empty())
        {
          desired_workspace_name = "Imported Template";
        }

        std::string workspace_name = desired_workspace_name;
        std::string ws_err;
        std::vector<store::WorkspaceRow> existing_workspaces;
        if (!api.ListWorkspaces(&existing_workspaces, &ws_err))
        {
          result.error = ws_err.empty() ? "failed to list workspaces" : ws_err;
          return result;
        }
        auto existing_it = std::find_if(
            existing_workspaces.begin(), existing_workspaces.end(),
            [&](const store::WorkspaceRow &row)
            { return row.name == desired_workspace_name; });
        if (existing_it != existing_workspaces.end())
        {
          if (workspace_conflict_policy == "overwrite")
          {
            if (!api.DeleteWorkspace(existing_it->workspace_id, &ws_err))
            {
              result.error = ws_err.empty() ? "failed to overwrite workspace" : ws_err;
              return result;
            }
          }
          else
          {
            std::unordered_set<std::string> taken_workspace_names;
            for (const auto &row : existing_workspaces)
            {
              taken_workspace_names.insert(row.name);
            }
            workspace_name = unique_copy_name(desired_workspace_name, taken_workspace_names);
          }
        }

        std::optional<std::string> layout_version;
        if (layout.contains("layout_version") && layout.at("layout_version").is_string())
        {
          layout_version = layout.at("layout_version").get<std::string>();
        }
        std::optional<std::string> ui_prefs_json;
        if (layout.contains("workspace") && layout.at("workspace").is_object())
        {
          const auto &ws = layout.at("workspace");
          if (ws.contains("ui_prefs") && ws.at("ui_prefs").is_object())
          {
            ui_prefs_json = aw::util::DumpCanonical(ws.at("ui_prefs"));
          }
        }

        std::string txn_err;
        auto ok = api.RunInTransaction([&](store::StoreApi &tx)
                                       {
          store::WorkspaceRow workspace;
          std::string err;
          if (!tx.CreateWorkspace(workspace_name, layout_version, ui_prefs_json, false,
                                  &workspace, &err))
          {
            if (result.error.empty())
            {
              result.error = err.empty() ? "failed to create workspace" : err;
            }
            return false;
          }
          workspace_id = workspace.workspace_id;

          std::unordered_map<std::string, TemplateTab> tab_template_by_id;
          for (const auto &tab : tabs)
          {
            tab_template_by_id[tab.template_id] = tab;
            tab_id_map[tab.template_id] =
                "tab_" + aw::util::StableHashHex(workspace.workspace_id + ":" + tab.template_id);
          }

          for (const auto &pane : panes)
          {
            auto it = tab_id_map.find(pane.tab_id);
            if (it == tab_id_map.end())
            {
              continue;
            }
            const auto tab_it = tab_template_by_id.find(pane.tab_id);
            if (tab_it == tab_template_by_id.end())
            {
              if (result.error.empty())
              {
                result.error = "missing tab projection for pane";
              }
              return false;
            }
            const auto &tab = tab_it->second;
            const std::string url = tab.url.empty() ? "" : SanitizeUrl(tab.url);
            const std::string resume_state =
                tab.resume_state.empty() ? "unloaded" : tab.resume_state;
            std::optional<std::string> scroll_json;
            if (tab.last_scroll.has_value())
            {
              scroll_json = aw::util::DumpCanonical(tab.last_scroll.value());
            }
            store::DesktopNodeRow row;
            if (!tx.CreateDesktopNode(workspace.workspace_id,
                                      "pane",
                                      "open",
                                      tab.title.empty() ? std::nullopt
                                                        : std::optional<std::string>(tab.title),
                                      url.empty() ? std::nullopt
                                                  : std::optional<std::string>(url),
                                      std::nullopt,
                                      tab.color.empty() ? std::nullopt
                                                        : std::optional<std::string>(tab.color),
                                      false,
                                      std::optional<std::string>(resume_state),
                                      scroll_json,
                                      std::nullopt,
                                      std::nullopt,
                                      pane.x,
                                      pane.y,
                                      pane.w,
                                      pane.h,
                                      std::optional<int64_t>(pane.z_index),
                                      pane.is_focused,
                                      std::optional<std::string>(it->second),
                                      &row,
                                      &err))
            {
              if (result.error.empty())
              {
                result.error = err.empty() ? "failed to create pane node" : err;
              }
              return false;
            }
            if (!pane.template_id.empty())
            {
              pane_id_map[pane.template_id] = row.node_id;
            }

            std::string target_env_id;
            if (!pane.env_id.empty())
            {
              const auto mapped_env = env_id_map.find(pane.env_id);
              if (mapped_env != env_id_map.end())
              {
                target_env_id = mapped_env->second;
              }
              else
              {
                const auto existing_env = tx.GetEnvironment(pane.env_id, &err);
                if (!err.empty())
                {
                  if (result.error.empty())
                  {
                    result.error = err;
                  }
                  return false;
                }
                if (existing_env)
                {
                  target_env_id = existing_env->env_id;
                }
              }
            }
            if (target_env_id.empty())
            {
              target_env_id = fallback_default_env_id;
            }
            if (!target_env_id.empty())
            {
              store::PaneEnvBindingRow binding;
              if (!tx.BindPaneToEnvironment(row.node_id, target_env_id, &binding, &err))
              {
                if (result.error.empty())
                {
                  result.error = err.empty() ? "failed to bind pane environment" : err;
                }
                return false;
              }
            }
          }
          return true;
        },
                                       &txn_err);

        if (!ok)
        {
          if (result.error.empty())
          {
            result.error = txn_err.empty() ? "import transaction failed" : txn_err;
          }
          return result;
        }
        add_imported_type("workspace_layout");
      }

      if (!workspace_id.empty() && import_offline_assets)
      {
        const auto workspace_root = appdata_dir / "workspaces" / workspace_id;
        const auto offline_root = workspace_root / "offline";
        util::EnsureDir(offline_root);

        auto resolve_offline_source = [&](const std::string &rel_utf8) -> std::filesystem::path
        {
          if (rel_utf8.empty())
          {
            return {};
          }
          const auto rel = std::filesystem::path(aw::util::Utf8ToPath(rel_utf8));
          if (!IsSafeRelPath(rel) || !StartsWith(rel_utf8, "offline/"))
          {
            return {};
          }
          const auto legacy_path = temp_dir / rel;
          if (path_exists(legacy_path))
          {
            return legacy_path;
          }
          const auto v2_path = (temp_dir / "contents") / rel;
          if (path_exists(v2_path))
          {
            return v2_path;
          }
          return {};
        };

        bool copied_any_offline = false;
        for (const auto &tab : tabs)
        {
          auto it = tab_id_map.find(tab.template_id);
          if (it == tab_id_map.end())
          {
            continue;
          }
          const std::string &new_tab_id = it->second;
          bool mhtml_copied = false;
          bool screenshot_copied = false;
          json artifacts = json::object();
          if (tab.offline_artifacts.has_value() && tab.offline_artifacts->is_object())
          {
            artifacts = tab.offline_artifacts.value();
            const std::string mhtml_rel = artifacts.value("mhtml_relpath", "");
            if (!mhtml_rel.empty())
            {
              const auto src = resolve_offline_source(mhtml_rel);
              const auto dst = offline_root / (new_tab_id + ".mhtml");
              std::string copy_err;
              if (!src.empty() && CopyFileIfPresent(src, dst, &copy_err))
              {
                artifacts["mhtml_relpath"] = std::string("offline/") + new_tab_id + ".mhtml";
                mhtml_copied = true;
              }
            }
            const std::string screenshot_rel = artifacts.value("screenshot_relpath", "");
            if (!screenshot_rel.empty())
            {
              const auto src = resolve_offline_source(screenshot_rel);
              const auto dst = offline_root / (new_tab_id + ".png");
              std::string copy_err;
              if (!src.empty() && CopyFileIfPresent(src, dst, &copy_err))
              {
                artifacts["screenshot_relpath"] =
                    std::string("offline/") + new_tab_id + ".png";
                screenshot_copied = true;
              }
            }
          }

          copied_any_offline = copied_any_offline || mhtml_copied || screenshot_copied;
          const std::string resume_state = mhtml_copied
                                               ? "offline_ready"
                                               : (screenshot_copied ? "offline_unavailable"
                                                                    : "unloaded");
          std::optional<std::string> artifacts_json;
          if (mhtml_copied || screenshot_copied)
          {
            artifacts_json = aw::util::DumpCanonical(artifacts);
          }

          std::string update_err;
          auto update = api.RunInTransaction([&](store::StoreApi &tx)
                                             {
            std::string err;
            std::vector<store::DesktopNodeRow> nodes;
            if (!tx.ListDesktopNodes(workspace_id, &nodes, &err))
            {
              return false;
            }
            for (auto &node : nodes)
            {
              if (node.node_type != "pane")
              {
                continue;
              }
              const auto node_tab_id = node.source_tab_id.value_or(node.node_id);
              if (node_tab_id != new_tab_id)
              {
                continue;
              }
              node.resume_state = resume_state;
              node.offline_artifacts_json = artifacts_json;
              if (!tx.UpsertDesktopNodeRow(node, &err))
              {
                return false;
              }
            }
            return true;
          },
                                             &update_err);
          if (!update)
          {
            // Best-effort; keep going.
          }
        }
        if (copied_any_offline)
        {
          add_imported_type("offline_assets");
        }
      }

      if (!workspace_id.empty() && (import_snapshots_workspace || import_snapshots_pane) &&
          snapshots_index.is_array())
      {
        bool imported_workspace_snapshots = false;
        bool imported_pane_snapshots = false;
        for (const auto &entry : snapshots_index)
        {
          if (!entry.is_object())
          {
            continue;
          }
          const auto scope = aw::util::ToLowerAscii(entry.value("scope", "workspace"));
          if (scope == "pane" && !import_snapshots_pane)
          {
            continue;
          }
          if (scope != "pane" && !import_snapshots_workspace)
          {
            continue;
          }
          const auto path_utf8 = entry.value("path", "");
          if (path_utf8.empty())
          {
            continue;
          }
          const auto rel = std::filesystem::path(aw::util::Utf8ToPath(path_utf8));
          if (!IsSafeRelPath(rel))
          {
            continue;
          }
          const auto payload_path = temp_dir / rel;
          if (!path_exists(payload_path))
          {
            continue;
          }
          json payload;
          std::string payload_err;
          if (!ReadJsonFile(payload_path, &payload, &payload_err))
          {
            continue;
          }

          integrations::SnapshotCreateParams create_params;
          create_params.title = entry.value("title", "Imported Snapshot");
          create_params.kind = entry.value("kind", "manual");
          create_params.reason = entry.value("reason", "manual_freeze");
          create_params.pinned = entry.value("pinned", false);
          create_params.payload = std::move(payload);

          if (scope == "pane")
          {
            std::string target_pane_id;
            const auto source_scope_id = entry.value("scope_id", "");
            if (!source_scope_id.empty())
            {
              const auto it = pane_id_map.find(source_scope_id);
              if (it != pane_id_map.end())
              {
                target_pane_id = it->second;
              }
            }
            if (target_pane_id.empty())
            {
              continue;
            }
            create_params.scope = "pane";
            create_params.scope_id = target_pane_id;
          }
          else
          {
            create_params.scope = "workspace";
            create_params.scope_id = integrations::kWorkspaceRootBlockId;
          }

          integrations::SnapshotRecord snapshot_record;
          std::string create_err;
          if (!integrations::CreateSnapshotBlock(api, create_params, &snapshot_record, &create_err))
          {
            result.error = create_err.empty() ? "failed to import snapshot" : create_err;
            return result;
          }
          if (scope == "pane")
          {
            imported_pane_snapshots = true;
          }
          else
          {
            imported_workspace_snapshots = true;
          }
        }
        if (imported_workspace_snapshots)
        {
          add_imported_type("snapshots_workspace");
        }
        if (imported_pane_snapshots)
        {
          add_imported_type("snapshots_pane");
        }
      }

      result.ok = true;
      result.workspace_id = workspace_id;
      if (!workspace_id.empty())
      {
        result.workspace_root = appdata_dir / "workspaces" / workspace_id;
      }
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
  }

} // namespace aw::integrations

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

#include "include/cef_file_util.h"
#include "include/cef_stream.h"
#include "include/cef_zip_reader.h"
#include "nlohmann/json.hpp"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/app_paths.h"
#include "util/build_info.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw::integrations
{
  namespace
  {
    using nlohmann::json;

    constexpr const char *kTemplateVersion = "0.2";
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
      gmtime_s(&tm, &now_t);
      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H-%M-%S", &tm);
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

    bool IsSafeZipEntry(const std::filesystem::path &rel_path)
    {
      if (rel_path.is_absolute())
        return false;
      for (const auto &part : rel_path)
      {
        if (part == "..")
        {
          return false;
        }
      }
      return true;
    }

    bool ExtractZip(const std::filesystem::path &zip_path,
                    const std::filesystem::path &out_dir,
                    std::string *error)
    {
      CefRefPtr<CefStreamReader> stream =
          CefStreamReader::CreateForFile(zip_path.wstring());
      if (!stream)
      {
        if (error)
          *error = "failed to open zip stream";
        return false;
      }
      CefRefPtr<CefZipReader> reader = CefZipReader::Create(stream);
      if (!reader)
      {
        if (error)
          *error = "failed to open zip";
        return false;
      }
      bool has_file = reader->MoveToFirstFile();
      if (!has_file)
      {
        return true;
      }
      do
      {
        const std::string name = reader->GetFileName();
        if (name.empty())
        {
          continue;
        }
        std::filesystem::path rel = std::filesystem::path(name);
        if (!IsSafeZipEntry(rel))
        {
          if (error)
            *error = "zip entry path is unsafe";
          return false;
        }
        const bool is_dir =
            (!name.empty() && (name.back() == '/' || name.back() == '\\'));
        const auto target = out_dir / rel;
        if (is_dir)
        {
          try
          {
            aw::util::EnsureDir(target);
          }
          catch (const std::exception &e)
          {
            if (error)
              *error = e.what();
            return false;
          }
          continue;
        }
        try
        {
          aw::util::EnsureDir(target.parent_path());
        }
        catch (const std::exception &e)
        {
          if (error)
            *error = e.what();
          return false;
        }
        if (!reader->OpenFile(CefString()))
        {
          if (error)
            *error = "zip entry open failed";
          return false;
        }
        std::ofstream out(target, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
          reader->CloseFile();
          if (error)
            *error = "failed to write: " + target.string();
          return false;
        }
        char buffer[8192];
        int bytes = 0;
        while ((bytes = reader->ReadFile(buffer, sizeof(buffer))) > 0)
        {
          out.write(buffer, bytes);
        }
        reader->CloseFile();
      } while (reader->MoveToNextFile());
      return true;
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
      const std::string version = manifest.value("template_version", "");
      if (version != kTemplateVersion)
      {
        if (error)
          *error = "manifest template_version mismatch";
        return false;
      }
      if (manifest.contains("included") && !manifest.at("included").is_object())
      {
        if (error)
          *error = "manifest included must be an object";
        return false;
      }
      return true;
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

      store::StoreDb db(store::StoreDbConfig{});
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

      std::vector<store::TabRow> tabs;
      if (!api.ListTabs(params.workspace_id, &tabs, &err))
      {
        result.error = err.empty() ? "failed to list tabs" : err;
        return result;
      }
      std::vector<store::PaneRow> panes;
      if (!api.ListPanes(params.workspace_id, &panes, &err))
      {
        result.error = err.empty() ? "failed to list panes" : err;
        return result;
      }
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

      std::sort(tabs.begin(), tabs.end(), [](const store::TabRow &a, const store::TabRow &b)
                { return a.position < b.position; });
      std::sort(panes.begin(), panes.end(), [](const store::PaneRow &a, const store::PaneRow &b)
                { return a.z_index < b.z_index; });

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
        item["tab_id"] = tab.tab_id;
        item["title_last"] = tab.title_last;
        item["color"] = tab.color;
        item["position"] = tab.position;
        if (params.include_urls && !tab.url_last.empty())
        {
          item["url_last"] = SanitizeUrl(tab.url_last);
        }
        if (params.include_scroll)
        {
          if (auto scroll = ParseJsonMaybe(tab.last_scroll_json))
          {
            item["last_scroll"] = *scroll;
          }
        }

        bool mhtml_present = false;
        bool screenshot_present = false;
        if (include_offline)
        {
          if (auto artifacts = ParseJsonMaybe(tab.offline_artifacts_json))
          {
            if (artifacts->is_object())
            {
              auto mhtml = artifacts->value("mhtml_relpath", "");
              auto screenshot = artifacts->value("screenshot_relpath", "");
              if (!params.include_mhtml)
              {
                (*artifacts)["mhtml_relpath"] = nullptr;
              }
              if (!params.include_screenshot)
              {
                (*artifacts)["screenshot_relpath"] = nullptr;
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
                item["offline_artifacts"] = *artifacts;
              }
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
        item["pane_id"] = pane.pane_id;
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
            { return row.pane_id == pane.pane_id; });
        if (binding_it != pane_env_bindings.end())
        {
          item["env_id"] = binding_it->env_id;
        }
        layout["panes"].push_back(std::move(item));
      }

      json manifest = json::object();
      manifest["template_version"] = kTemplateVersion;
      manifest["layout_version"] = kLayoutVersion;
      manifest["created_at_ms"] = NowUnixMs();
      manifest["app_version"] = util::GetAppVersion();
      manifest["commit"] = util::GetGitCommitShort();
      const std::string manifest_name =
          params.name.empty() ? workspace->name : params.name;
      manifest["name"] = manifest_name;
      if (!params.description.empty())
      {
        manifest["description"] = params.description;
      }
      manifest["workspace_name"] = workspace->name;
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

      std::filesystem::path out_dir = params.out_dir;
      if (out_dir.empty())
      {
        out_dir = util::GetAppDataDir() / "share_exports" / NowIsoUtcForPath();
      }
      util::EnsureDir(out_dir);

      const std::string base = SanitizeFileName(manifest_name);
      const auto zip_path = out_dir / (base + ".integritellent-template.zip");
      const auto readme_path = out_dir / "README_share.md";
      const auto share_card_path = out_dir / "share_card.txt";

      const auto staging_dir = out_dir / "template_staging";
      util::EnsureDir(staging_dir);

      std::string json_err;
      const std::string manifest_text = DumpJsonOrEmpty(manifest, &json_err);
      if (manifest_text.empty())
      {
        result.error = json_err.empty() ? "failed to serialize manifest" : json_err;
        return result;
      }
      const std::string layout_text = DumpJsonOrEmpty(layout, &json_err);
      if (layout_text.empty())
      {
        result.error = json_err.empty() ? "failed to serialize layout" : json_err;
        return result;
      }

      if (!WriteTextFile(staging_dir / "manifest.json", manifest_text, &result.error))
      {
        return result;
      }
      if (!WriteTextFile(staging_dir / "layout.json", layout_text, &result.error))
      {
        return result;
      }

      if (include_offline)
      {
        const auto staging_offline = staging_dir / "offline";
        for (const auto &tab : tabs)
        {
          if (!tab.offline_artifacts_json)
          {
            continue;
          }
          json artifacts;
          try
          {
            artifacts = aw::util::ParseJsonStrict(*tab.offline_artifacts_json);
          }
          catch (...)
          {
            continue;
          }
          if (!artifacts.is_object())
          {
            continue;
          }
          const std::string mhtml_rel = artifacts.value("mhtml_relpath", "");
          const std::string screenshot_rel = artifacts.value("screenshot_relpath", "");
          if (params.include_mhtml && !mhtml_rel.empty())
          {
            const auto rel_path = std::filesystem::path(aw::util::Utf8ToPath(mhtml_rel));
            if (IsSafeRelPath(rel_path) && StartsWith(mhtml_rel, "offline/"))
            {
              std::string copy_err;
              const auto src = workspace_root / rel_path;
              const auto dst = staging_dir / rel_path;
              if (!CopyFileIfPresent(src, dst, &copy_err) && copy_err.empty())
              {
                // missing source is tolerated
              }
            }
          }
          if (params.include_screenshot && !screenshot_rel.empty())
          {
            const auto rel_path = std::filesystem::path(aw::util::Utf8ToPath(screenshot_rel));
            if (IsSafeRelPath(rel_path) && StartsWith(screenshot_rel, "offline/"))
            {
              std::string copy_err;
              const auto src = workspace_root / rel_path;
              const auto dst = staging_dir / rel_path;
              if (!CopyFileIfPresent(src, dst, &copy_err) && copy_err.empty())
              {
                // missing source is tolerated
              }
            }
          }
        }
        util::EnsureDir(staging_offline);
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

      const std::string share_card = BuildShareCardText(manifest_name);
      if (!WriteTextFile(share_card_path, share_card, &result.error))
      {
        return result;
      }

      if (!CefZipDirectory(staging_dir.wstring(), zip_path.wstring(), false))
      {
        result.error = "failed to zip template";
        return result;
      }

      result.ok = true;
      result.output_dir = out_dir;
      result.zip_path = zip_path;
      result.readme_path = readme_path;
      result.share_card_path = share_card_path;
      result.share_card_text = share_card;
      result.manifest = std::move(manifest);
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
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
      if (!ExtractZip(params.zip_path, temp_dir, &result.error))
      {
        return result;
      }

      const auto manifest_path = temp_dir / "manifest.json";
      const auto layout_path = temp_dir / "layout.json";
      std::error_code ec;
      if (!std::filesystem::exists(manifest_path, ec))
      {
        result.error = "manifest.json missing from template zip";
        return result;
      }
      if (!std::filesystem::exists(layout_path, ec))
      {
        result.error = "layout.json missing from template zip";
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

      std::vector<TemplateTab> tabs;
      if (!ParseTemplateTabs(layout, &tabs, &result.error))
      {
        return result;
      }
      std::vector<TemplatePane> panes;
      if (!ParseTemplatePanes(layout, &panes, &result.error))
      {
        return result;
      }

      store::StoreDbConfig cfg;
      cfg.db_path = appdata_dir / "workspace" / "integritellent.db";
      store::StoreDb db(cfg);
      auto open = db.Open();
      if (!open.ok)
      {
        result.error = open.error.empty() ? "failed to open workspace db" : open.error;
        return result;
      }
      store::StoreApi api(&db);

      const auto workspace_name = manifest.value("name", "Imported Template");
      std::string workspace_id;
      std::unordered_map<std::string, std::string> tab_id_map;

      std::string txn_err;
      auto ok = api.RunInTransaction([&](store::StoreApi &tx)
                                     {
        store::WorkspaceRow workspace;
        std::string err;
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

        for (const auto &tab : tabs)
        {
          store::TabRow row;
          const std::string url = tab.url.empty() ? "" : SanitizeUrl(tab.url);
          const std::string resume_state =
              tab.resume_state.empty() ? "unloaded" : tab.resume_state;
          std::optional<std::string> scroll_json;
          if (tab.last_scroll.has_value())
          {
            scroll_json = aw::util::DumpCanonical(tab.last_scroll.value());
          }
          if (!tx.CreateTab(workspace.workspace_id, tab.title, url, tab.color,
                            resume_state, scroll_json, std::nullopt, &row, &err))
          {
            if (result.error.empty())
            {
              result.error = err.empty() ? "failed to create tab" : err;
            }
            return false;
          }
          tab_id_map[tab.template_id] = row.tab_id;
        }

        for (const auto &pane : panes)
        {
          auto it = tab_id_map.find(pane.tab_id);
          if (it == tab_id_map.end())
          {
            continue;
          }
          store::PaneRow row;
          if (!tx.CreatePane(workspace.workspace_id, it->second,
                             pane.x, pane.y, pane.w, pane.h,
                             pane.z_index, pane.is_focused, &row, &err))
          {
            if (result.error.empty())
            {
              result.error = err.empty() ? "failed to create pane" : err;
            }
            return false;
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

      const auto workspace_root = appdata_dir / "workspaces" / workspace_id;
      const auto offline_root = workspace_root / "offline";
      util::EnsureDir(offline_root);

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
            const auto rel = std::filesystem::path(aw::util::Utf8ToPath(mhtml_rel));
            if (IsSafeRelPath(rel) && StartsWith(mhtml_rel, "offline/"))
            {
              const auto src = temp_dir / rel;
              const auto dst = offline_root / (new_tab_id + ".mhtml");
              std::string copy_err;
              if (CopyFileIfPresent(src, dst, &copy_err))
              {
                artifacts["mhtml_relpath"] = std::string("offline/") + new_tab_id + ".mhtml";
                mhtml_copied = true;
              }
            }
          }
          const std::string screenshot_rel = artifacts.value("screenshot_relpath", "");
          if (!screenshot_rel.empty())
          {
            const auto rel = std::filesystem::path(aw::util::Utf8ToPath(screenshot_rel));
            if (IsSafeRelPath(rel) && StartsWith(screenshot_rel, "offline/"))
            {
              const auto src = temp_dir / rel;
              const auto dst = offline_root / (new_tab_id + ".png");
              std::string copy_err;
              if (CopyFileIfPresent(src, dst, &copy_err))
              {
                artifacts["screenshot_relpath"] =
                    std::string("offline/") + new_tab_id + ".png";
                screenshot_copied = true;
              }
            }
          }
        }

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
          auto row = tx.GetTab(new_tab_id, &err);
          if (!row)
          {
            return false;
          }
          row->resume_state = resume_state;
          if (artifacts_json)
          {
            row->offline_artifacts_json = artifacts_json;
          }
          return tx.UpsertTabRow(*row, &err);
        },
                                           &update_err);
        if (!update)
        {
          // Best-effort; keep going.
        }
      }

      result.ok = true;
      result.workspace_id = workspace_id;
      result.workspace_root = workspace_root;
      return result;
    }
    catch (const std::exception &e)
    {
      result.error = e.what();
      return result;
    }
  }

} // namespace aw::integrations

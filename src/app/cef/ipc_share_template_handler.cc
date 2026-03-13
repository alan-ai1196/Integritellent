#include "app/cef/ipc_share_template_handler.h"

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "app/cef/ipc_handler_support.h"
#include "app/win/main_window.h"
#include "integrations/template_share.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"

namespace aw
{
  namespace
  {

    std::string PathToUtf8(const std::filesystem::path &path)
    {
      const auto u8 = path.u8string();
      std::string out;
      out.reserve(u8.size());
      for (char8_t c : u8)
      {
        out.push_back(static_cast<char>(c));
      }
      return out;
    }

    std::optional<std::string> ReadTextFile(const std::filesystem::path &path)
    {
      const auto bytes = util::ReadFileBytes(path);
      if (!bytes)
      {
        return std::nullopt;
      }
      return std::string(reinterpret_cast<const char *>(bytes->data()), bytes->size());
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

    nlohmann::json BuildTemplateEntry(const std::filesystem::path &zip_path,
                                      const std::string &source)
    {
      const auto folder = zip_path.parent_path();
      std::string name = TemplateIdFromZip(zip_path);
      std::string description;
      int tab_count = 0;
      int pane_count = 0;
      bool include_urls = false;
      bool include_scroll = false;
      bool include_screenshot = false;
      bool include_mhtml = false;

      const auto manifest_path = folder / "manifest.json";
      if (auto manifest_text = ReadTextFile(manifest_path))
      {
        try
        {
          auto manifest = util::ParseJsonStrict(*manifest_text);
          if (manifest.is_object())
          {
            name = manifest.value("name", name);
            description = manifest.value("description", "");
            tab_count = manifest.value("tab_count", 0);
            pane_count = manifest.value("pane_count", 0);
            if (manifest.contains("included") && manifest.at("included").is_object())
            {
              const auto &included = manifest.at("included");
              include_urls = included.value("urls", false);
              include_scroll = included.value("scroll", false);
              include_screenshot = included.value("screenshot", false);
              include_mhtml = included.value("mhtml", false);
            }
          }
        }
        catch (...)
        {
        }
      }

      nlohmann::json entry;
      entry["id"] = TemplateIdFromZip(zip_path);
      entry["name"] = name;
      if (!description.empty())
      {
        entry["description"] = description;
      }
      entry["tab_count"] = tab_count;
      entry["pane_count"] = pane_count;
      entry["included"] = nlohmann::json{
          {"urls", include_urls},
          {"scroll", include_scroll},
          {"screenshot", include_screenshot},
          {"mhtml", include_mhtml},
      };
      entry["zip_path"] = PathToUtf8(zip_path);
      entry["folder_path"] = PathToUtf8(folder);
      const auto readme_path = folder / "README_share.md";
      std::error_code ec;
      if (std::filesystem::exists(readme_path, ec) && !ec)
      {
        entry["readme_path"] = PathToUtf8(readme_path);
      }
      const auto share_card_path = folder / "share_card.txt";
      if (std::filesystem::exists(share_card_path, ec) && !ec)
      {
        entry["share_card_path"] = PathToUtf8(share_card_path);
      }
      entry["source"] = source;
      return entry;
    }

    std::vector<nlohmann::json> CollectTemplates(const std::filesystem::path &root,
                                                 const std::string &source)
    {
      std::vector<nlohmann::json> out;
      std::error_code ec;
      if (root.empty() || !std::filesystem::exists(root, ec) || ec)
      {
        return out;
      }
      for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
           it != std::filesystem::recursive_directory_iterator(); it.increment(ec))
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
        out.push_back(BuildTemplateEntry(path, source));
      }
      return out;
    }

  } // namespace

  bool HandleShareTemplateQuery(const std::string &method,
                                const nlohmann::json &params,
                                CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                                const ShareTemplateHandlerDeps &deps)
  {
    if (method == "share.exportTemplate" || method == "share.exportTemplateSafe")
    {
      integrations::TemplateExportParams opts;
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Failure(400, "share.exportTemplate: missing workspace_id");
        return true;
      }
      opts.workspace_id = workspace_id;
      const auto out_dir = params.value("out_dir", "");
      if (!out_dir.empty())
      {
        opts.out_dir = util::Utf8ToPath(out_dir);
      }
      opts.name = params.value("name", "");
      opts.description = params.value("description", "");
      opts.include_urls = params.value("include_urls", false);
      opts.include_scroll = params.value("include_scroll", false);
      opts.include_screenshot = params.value("include_screenshot", false);
      opts.include_mhtml = params.value("include_mhtml", false);
      auto future = std::async(std::launch::async, [opts]()
                               {
        auto result = integrations::ExportTemplateSafe(opts);
        if (!result.ok) {
          return ErrorResponse(500, result.error.empty() ? "export failed" : result.error);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["output_dir"] = result.output_dir.string();
        resp["zip_path"] = result.zip_path.string();
        resp["path"] = result.zip_path.string();
        resp["readme_path"] = result.readme_path.string();
        resp["share_card_path"] = result.share_card_path.string();
        resp["share_card_text"] = result.share_card_text;
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future), IpcAsyncDeps{});
      return true;
    }

    if (method == "share.importTemplate" || method == "share.importTemplateSafe")
    {
      const auto zip_path = params.value("zip_path", "");
      if (zip_path.empty())
      {
        callback->Failure(400, "share.importTemplate: missing zip_path");
        return true;
      }
      if (deps.main_window)
      {
        deps.main_window->StopStoreWorker();
      }
      integrations::TemplateImportParams opts;
      opts.zip_path = util::Utf8ToPath(zip_path);
      opts.appdata_dir = util::GetAppDataDir();
      if (params.contains("selected_content_types") &&
          params.at("selected_content_types").is_array())
      {
        for (const auto &entry : params.at("selected_content_types"))
        {
          if (entry.is_string())
          {
            opts.selected_content_types.push_back(entry.get<std::string>());
          }
        }
      }
      opts.workspace_conflict_policy = params.value("workspace_conflict_policy", "copy");
      const auto requested_env_policy = params.value("env_conflict_policy", "copy");
      opts.env_conflict_policy = "copy";
      if (requested_env_policy == "overwrite")
      {
        spdlog::warn("share.importTemplate: env overwrite policy requested but v1 forces copy");
      }
      std::thread([callback, opts, deps]() mutable
                  {
        auto result = integrations::ImportTemplateSafe(opts);
        deps.post_to_ui([callback, main_window = deps.main_window, result = std::move(result)]() mutable {
          if (main_window) {
            main_window->RestartStoreWorker();
            main_window->PrimeLogIndexStateToEnd();
          }
          if (!result.ok) {
            callback->Failure(500, result.error.empty() ? "import failed" : result.error);
            return;
          }
          nlohmann::json resp;
          resp["ok"] = true;
          resp["workspace_id"] = result.workspace_id;
          resp["workspace_root"] = result.workspace_root.string();
          resp["imported_content_types"] = result.imported_content_types;
          resp["env_conflict_policy_applied"] = "copy";
          callback->Success(resp.dump());
        }); })
          .detach();
      return true;
    }

    if (method == "templates.list")
    {
      auto future = std::async(std::launch::async, []()
                               {
        const auto exe_dir = std::filesystem::path(util::GetExeDir());
        auto built_in_root = exe_dir / "templates";
        const auto templates_resolution = util::GetTemplatesDirResolution();
        if (templates_resolution.priority == util::UiRootPriority::kP1) {
          built_in_root = templates_resolution.path;
        }
        const auto user_root = std::filesystem::path(util::GetAppDataRoot()) / "templates";

        std::vector<nlohmann::json> built_in = CollectTemplates(built_in_root, "built_in");
        std::vector<nlohmann::json> user;
        std::error_code ec;
        if (!std::filesystem::equivalent(built_in_root, user_root, ec)) {
          user = CollectTemplates(user_root, "user");
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["built_in"] = built_in;
        resp["user"] = user;
        return OkResponse(resp); });
      StartAsyncResponse(callback, std::move(future), IpcAsyncDeps{});
      return true;
    }

    return false;
  }

} // namespace aw

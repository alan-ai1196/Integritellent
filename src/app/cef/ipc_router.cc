#include "app/cef/ipc_router.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <shellapi.h>
#include <string>
#include <thread>
#include <utility>
#include <unordered_map>
#include <vector>

#include <commdlg.h>
#include <shlobj.h>

#include "app/win/main_window.h"
#include "app/workspace_layout.h"
#include "adapters/adapter_runtime.h"
#include "adapters/adapter_store.h"
#include "audit/action_log.h"
#include "bridge/devtools_client.h"
#include "bridge/snapshot.h"
#include "include/cef_task.h"
#include "include/cef_command_line.h"
#include "integrations/log_indexer.h"
#include "integrations/log_indexer_service.h"
#include "integrations/agent_runtime.h"
#include "integrations/collab_runtime.h"
#include "integrations/plugin_runtime.h"
#include "integrations/ui_settings_schema.h"
#include "integrations/snapshot_payload.h"
#include "integrations/storage_governance.h"
#include "integrations/support_bundle.h"
#include "integrations/template_share.h"
#include "integrations/workspace_snapshot.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/build_info.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/hash.h"
#include "util/json.h"
#include "util/json_canon.h"
#include "util/runtime_paths.h"
#include <atomic>
#include <unordered_set>



namespace aw
{
  namespace
  {

    std::string NowIsoUtc()
    {
      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);

      std::tm tm{};
      gmtime_s(&tm, &now_t);

      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
    }

    int64_t NowUnixMs()
    {
      using namespace std::chrono;
      return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    }

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

    void PostToUi(std::function<void()> fn)
    {
      CefPostTask(TID_UI, new LambdaTask(std::move(fn)));
    }

    void PostDelayedToUi(int delay_ms, std::function<void()> fn)
    {
      CefPostDelayedTask(TID_UI, new LambdaTask(std::move(fn)), delay_ms);
    }

    void PostSuccess(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                     std::string payload)
    {
      PostToUi([callback, payload = std::move(payload)]() mutable
               { callback->Success(payload); });
    }

    void PostFailure(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                     int code,
                     std::string message)
    {
      PostToUi([callback, code, message = std::move(message)]() mutable
               { callback->Failure(code, message.c_str()); });
    }

    struct IpcResponse
    {
      bool ok = false;
      int error_code = 500;
      std::string payload;
      std::string error;
    };

    std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params);
    CefRefPtr<CefBrowser> GetLiveBrowser(MainWindow *main_window, const std::string &pane_id);
    CefRefPtr<bridge::DevToolsClient> GetLiveDevTools(MainWindow *main_window,
                                                      const std::string &pane_id);

    bool IsHttpUrl(const std::string &url)
    {
      std::string lower = url;
      for (auto &c : lower)
      {
        if (c >= 'A' && c <= 'Z')
        {
          c = static_cast<char>(c - 'A' + 'a');
        }
      }
      return lower.rfind("http://", 0) == 0 || lower.rfind("https://", 0) == 0;
    }

    std::string ExtractOriginFromUrl(const std::string &url)
    {
      const auto scheme_pos = url.find("://");
      if (scheme_pos == std::string::npos)
      {
        return "";
      }
      const auto rest = url.substr(scheme_pos + 3);
      const auto slash_pos = rest.find('/');
      const auto hostport = (slash_pos == std::string::npos) ? rest : rest.substr(0, slash_pos);
      return url.substr(0, scheme_pos + 3) + hostport;
    }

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

    std::string TrimWhitespace(std::string value)
    {
      auto is_space = [](unsigned char c)
      { return std::isspace(c) != 0; };
      size_t start = 0;
      while (start < value.size() && is_space(static_cast<unsigned char>(value[start])))
      {
        start++;
      }
      size_t end = value.size();
      while (end > start && is_space(static_cast<unsigned char>(value[end - 1])))
      {
        end--;
      }
      return value.substr(start, end - start);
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

    std::string ReadVersionString(const std::filesystem::path &exe_dir)
    {
      const auto version_path = exe_dir / "VERSION";
      auto text = ReadTextFile(version_path);
      if (!text)
      {
        return "";
      }
      return TrimWhitespace(*text);
    }

    std::filesystem::path GetUiSettingsPath()
    {
      return util::GetAppDataDir() / "ui_settings.json";
    }

    nlohmann::json LoadUiSettings(bool *normalized_changed = nullptr)
    {
      bool changed = false;
      nlohmann::json out = nlohmann::json::object();
      auto text = ReadTextFile(GetUiSettingsPath());
      if (!text)
      {
        integrations::NormalizeUiSettings(&out, &changed, nullptr);
        if (normalized_changed)
        {
          *normalized_changed = changed;
        }
        return out;
      }
      try
      {
        out = util::ParseJsonStrict(*text);
      }
      catch (...)
      {
        out = nlohmann::json::object();
      }
      integrations::NormalizeUiSettings(&out, &changed, nullptr);
      if (normalized_changed)
      {
        *normalized_changed = changed;
      }
      return out;
    }

    bool WriteUiSettings(const nlohmann::json &settings, std::string *error)
    {
      const auto path = GetUiSettingsPath();
      util::EnsureDir(path.parent_path());
      std::ofstream out(path, std::ios::out | std::ios::binary | std::ios::trunc);
      if (!out.is_open())
      {
        if (error)
        {
          *error = "failed to open ui_settings.json";
        }
        return false;
      }
      out << util::DumpCanonical(settings);
      return static_cast<bool>(out);
    }

    nlohmann::json BuildStorageGovernanceJson(const nlohmann::json& settings)
    {
      const auto parsed = integrations::ParseStorageQuotaConfig(settings);
      return integrations::SerializeStorageQuotaConfig(parsed);
    }

    bool IsStorageDegradedMode(const nlohmann::json& settings)
    {
      return integrations::ShouldBlockNewPersistentAssets(
          integrations::ParseStorageQuotaConfig(settings));
    }

    nlohmann::json BuildStorageUsageJson(const std::filesystem::path& appdata_dir)
    {
      const auto usage = integrations::ComputeStorageUsage(appdata_dir);
      nlohmann::json out = nlohmann::json::object();
      out["total_bytes"] = static_cast<int64_t>(usage.total_bytes);
      out["categories"] = nlohmann::json::object();
      for (const auto& category : integrations::StorageCategories())
      {
        const auto it = usage.by_category_bytes.find(category);
        const uint64_t bytes = it == usage.by_category_bytes.end() ? 0 : it->second;
        out["categories"][category] = static_cast<int64_t>(bytes);
      }
      return out;
    }

    nlohmann::json EnsurePluginSettingsValues(nlohmann::json* settings,
                                              const integrations::PluginManifest& manifest,
                                              bool* changed)
    {
      if (!settings || !settings->is_object())
      {
        return integrations::BuildPluginDefaultSettings(manifest);
      }
      auto& root = *settings;
      if (!root.contains("plugin_settings") || !root.at("plugin_settings").is_object())
      {
        root["plugin_settings"] = nlohmann::json::object();
        if (changed)
        {
          *changed = true;
        }
      }
      auto& plugins = root["plugin_settings"];
      if (!plugins.contains(manifest.plugin_id) || !plugins.at(manifest.plugin_id).is_object())
      {
        plugins[manifest.plugin_id] = nlohmann::json::object();
        if (changed)
        {
          *changed = true;
        }
      }
      auto& entry = plugins[manifest.plugin_id];
      nlohmann::json current_values = nlohmann::json::object();
      if (entry.contains("values") && entry.at("values").is_object())
      {
        current_values = entry.at("values");
      }
      const auto normalized =
          integrations::NormalizePluginSettings(manifest, current_values);
      const int schema_version =
          std::max(1, entry.value("schema_version", manifest.settings_schema.version));
      if (schema_version != manifest.settings_schema.version ||
          current_values != normalized ||
          !entry.contains("values") ||
          !entry.at("values").is_object())
      {
        entry["schema_version"] = manifest.settings_schema.version;
        entry["values"] = normalized;
        if (changed)
        {
          *changed = true;
        }
      }
      return entry.value("values", nlohmann::json::object());
    }

    std::optional<integrations::PluginManifest> FindPluginManifest(
        const std::vector<integrations::PluginManifest>& manifests,
        const std::string& plugin_id)
    {
      for (const auto& manifest : manifests)
      {
        if (manifest.plugin_id == plugin_id)
        {
          return manifest;
        }
      }
      return std::nullopt;
    }

    // ---------------- Render backend settings ----------------

    std::string NormalizeRenderBackend(std::string v)
    {
      v = util::ToLowerAscii(std::move(v));
      v = TrimWhitespace(std::move(v));
      return v;
    }

    bool IsValidRenderBackend(const std::string& v)
    {
      // Supported values exposed to UI.
      return v == "auto" || v == "d3d11on12" || v == "gl" || v == "safe";
    }

    std::string GetEffectiveRenderBackendFromCommandLine()
    {
      auto cmd = CefCommandLine::GetGlobalCommandLine();
      if (!cmd)
      {
        return "unknown";
      }
      // Safe mode has priority.
      if (cmd->HasSwitch("disable-gpu") || cmd->HasSwitch("disable-gpu-compositing"))
      {
        return "safe";
      }
      if (cmd->HasSwitch("use-angle"))
      {
        auto v = cmd->GetSwitchValue("use-angle").ToString();
        v = NormalizeRenderBackend(std::move(v));
        if (v.empty())
        {
          return "default";
        }
        return v;
      }
      return "default";
    }

    bool Dx12RuntimePresent()
    {
#ifdef _WIN32
      // Lightweight check: DX12 runtime DLL + entrypoint present.
      HMODULE mod = ::LoadLibraryW(L"d3d12.dll");
      if (!mod)
      {
        return false;
      }
      const auto proc = ::GetProcAddress(mod, "D3D12CreateDevice");
      ::FreeLibrary(mod);
      return proc != nullptr;
#else
      return false;
#endif
    }

    std::string GetRecommendedRenderBackend()
    {
      // Based on your empirical results:
      // - d3d11 is bad
      // - gl is good
      // - d3d11on12 is good (when DX12 runtime exists)
      return Dx12RuntimePresent() ? "d3d11on12" : "gl";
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
        if (ec)
        {
          break;
        }
        if (!it->is_regular_file(ec))
        {
          continue;
        }
        const auto &path = it->path();
        const std::string filename = path.filename().string();
        if (!EndsWith(filename, ".integritellent-template.zip"))
        {
          continue;
        }
        out.push_back(BuildTemplateEntry(path, source));
      }
      return out;
    }

    void LogSnapshotRestore(const std::string &level,
                            const std::string &kind,
                            const std::string &url,
                            nlohmann::json payload)
    {
      nlohmann::json entry;
      entry["ts"] = NowIsoUtc();
      entry["level"] = level;
      entry["kind"] = kind;
      entry["run_id"] = "snapshot_restore";
      entry["origin"] = ExtractOriginFromUrl(url);
      entry["url"] = url;
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload.is_null() ? nlohmann::json::object() : payload;
      audit::GlobalActionLog().Append(entry);
    }

    IpcResponse OkResponse(const nlohmann::json &resp)
    {
      IpcResponse out;
      try
      {
        out.ok = true;
        out.payload = aw::util::DumpCanonical(resp);
        return out;
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error_code = 500;
        out.error = e.what();
        return out;
      }
    }

    IpcResponse ErrorResponse(int code, std::string message)
    {
      IpcResponse out;
      out.ok = false;
      out.error_code = code;
      out.error = std::move(message);
      return out;
    }

    void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                            std::future<IpcResponse> future)
    {
      std::thread([callback, future = std::move(future)]() mutable
                  {
    IpcResponse resp;
    try {
      // Never wait indefinitely for a worker callback.
      const auto status = future.wait_for(std::chrono::seconds(60));
      if (status != std::future_status::ready) {
        resp = ErrorResponse(504, "timeout waiting for async operation");
      } else {
        resp = future.get();
      }
    } catch (const std::exception& e) {
      resp = ErrorResponse(500, e.what());
    }
    if (resp.ok) {
      PostSuccess(callback, std::move(resp.payload));
    } else {
      PostFailure(callback, resp.error_code, std::move(resp.error));
    } })
          .detach();
    }

    struct SnapshotCaptureContext : public std::enable_shared_from_this<SnapshotCaptureContext>
    {
      MainWindow *main_window = nullptr;
      std::shared_ptr<store::StoreWorker> worker;
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback;
      std::string note;

      int total_budget_ms = 1500;
      int per_panel_budget_ms = 250;
      bool finished = false;
      bool panel_pending = false;

      nlohmann::json payload = nlohmann::json::object();
      nlohmann::json web_state = nlohmann::json::object();

      void Start()
      {
        // IMPORTANT: This context must stay alive until it calls Finish() and
        // schedules the async DB work. Otherwise the UI promise never resolves
        // and the UI appears "hung".
        const auto self = shared_from_this();
        if (!main_window)
        {
          PostFailure(callback, 500, "snapshot: main_window missing");
          return;
        }
        if (!worker)
        {
          PostFailure(callback, 409, "snapshot: store worker unavailable");
          return;
        }

        payload["snapshot_version"] = "0.1";
        payload["created_at_ms"] = NowUnixMs();
        payload["kind"] = "manual";
        payload["reason"] = "manual_freeze";
        payload["workspace_id"] = integrations::kWorkspaceRootBlockId;
        payload["layout"] = BuildWorkspaceLayoutState(*main_window);

        web_state["block_id"] = kWorkspaceWebPanelId;

        const auto pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        const auto web = GetLiveBrowser(main_window, pane_id);
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        const std::string url =
            web ? web->GetMainFrame()->GetURL().ToString() : std::string();
        web_state["url"] = url;

        PostDelayedToUi(total_budget_ms, [self]()
                        { self->OnTotalTimeout(); });

        if (!web || !devtools)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"web_panel_unavailable"});
          Finish();
          return;
        }
        if (!IsHttpUrl(url))
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"scheme_disallowed"});
          Finish();
          return;
        }

        panel_pending = true;
        PostDelayedToUi(per_panel_budget_ms, [self]()
                        { self->OnPanelTimeout(); });

        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight, t: document.title})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        devtools->Execute(
            "Runtime.evaluate", p,
            [self](bool ok, const nlohmann::json &eval_payload, const std::string &error)
            { self->OnPanelResult(ok, eval_payload, error); });
      }

      void OnTotalTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"capture_timeout"});
        Finish();
      }

      void OnPanelTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"evaluate_timeout"});
        Finish();
      }

      void OnPanelResult(bool ok, const nlohmann::json &eval_payload,
                         const std::string &error)
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["captured_at_ms"] = NowUnixMs();
        if (!ok)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({error});
          Finish();
          return;
        }

        const auto value =
            eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
        if (!value.is_object())
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({"invalid_eval_result"});
          Finish();
          return;
        }

        const double y = value.value("y", 0.0);
        const double h = value.value("h", 0.0);
        const double vh = value.value("vh", 0.0);
        const std::string title = value.value("t", "");
        if (!title.empty())
        {
          web_state["title"] = title;
        }
        if (vh > 0.0)
        {
          web_state["viewport_h"] = vh;
        }
        if (h > 0.0)
        {
          web_state["content_h"] = h;
        }

        const double denom = std::max(1.0, h - vh);
        const double ratio = std::clamp(y / denom, 0.0, 1.0);
        web_state["scroll_ratio"] = ratio;
        web_state["scroll_y"] = y;
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;

        payload["web_states"] = nlohmann::json::array({web_state});

        integrations::SnapshotCreateParams params;
        params.title = "Manual Snapshot";
        params.kind = "manual";
        params.reason = "manual_freeze";
        if (!note.empty())
        {
          params.note = note;
        }
        params.pinned = false;
        params.payload = payload;

        auto future = worker->Post([params](store::StoreApi &api)
                                   {
      integrations::SnapshotRecord record;
      std::string err;
      if (!integrations::CreateSnapshotBlock(api, params, &record, &err)) {
        return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
      }
      nlohmann::json resp;
      resp["ok"] = true;
      resp["snapshot_id"] = record.snapshot_id;
      return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
      }
    };

    struct FreezeNowContext : public std::enable_shared_from_this<FreezeNowContext>
    {
      MainWindow *main_window = nullptr;
      std::shared_ptr<store::StoreWorker> worker;
      std::string op_id;
      std::string note;

      int total_budget_ms = 10 * 1000;
      int per_panel_budget_ms = 10 * 1000;
      int write_budget_ms = 10 * 1000;
      bool finished = false;
      bool panel_pending = false;

      nlohmann::json payload = nlohmann::json::object();
      nlohmann::json web_state = nlohmann::json::object();

      void Start()
      {
        const auto self = shared_from_this();
        if (!main_window)
        {
          return;
        }
        if (!worker)
        {
          main_window->op_manager().Fail(op_id, 409, "store worker unavailable",
                                         "Freeze failed");
          return;
        }

        main_window->op_manager().UpdateMessage(op_id, "Capturing workspace state...");

        payload["snapshot_version"] = "0.1";
        payload["created_at_ms"] = NowUnixMs();
        payload["kind"] = "manual";
        payload["reason"] = "manual_freeze";
        payload["workspace_id"] = integrations::kWorkspaceRootBlockId;
        payload["layout"] = BuildWorkspaceLayoutState(*main_window);

        web_state["block_id"] = kWorkspaceWebPanelId;

        const auto pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        const auto web = GetLiveBrowser(main_window, pane_id);
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        const std::string url =
            web ? web->GetMainFrame()->GetURL().ToString() : std::string();
        web_state["url"] = url;

        if (!web || !devtools)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"web_panel_unavailable"});
          Finish();
          return;
        }
        if (!IsHttpUrl(url))
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["captured_at_ms"] = NowUnixMs();
          web_state["errors"] = nlohmann::json::array({"scheme_disallowed"});
          Finish();
          return;
        }

        panel_pending = true;
        main_window->op_manager().UpdateMessage(op_id, "Capturing WebPanel scroll...");

        // Only schedule watchdog timers when we're actually waiting on DevTools.
        PostDelayedToUi(total_budget_ms, [self]()
                        { self->OnTotalTimeout(); });
        PostDelayedToUi(per_panel_budget_ms, [self]()
                        { self->OnPanelTimeout(); });

        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight, t: document.title})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        devtools->Execute(
            "Runtime.evaluate", p,
            [self](bool ok, const nlohmann::json &eval_payload,
                   const std::string &error)
            {
              self->OnPanelResult(ok, eval_payload, error);
            });
      }

      void OnTotalTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"capture_timeout"});
        Finish();
      }

      void OnPanelTimeout()
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["scroll_ratio"] = 0.0;
        web_state["captured_at_ms"] = NowUnixMs();
        web_state["errors"] = nlohmann::json::array({"evaluate_timeout"});
        Finish();
      }

      void OnPanelResult(bool ok, const nlohmann::json &eval_payload,
                         const std::string &error)
      {
        if (finished || !panel_pending)
        {
          return;
        }
        panel_pending = false;
        web_state["captured_at_ms"] = NowUnixMs();
        if (!ok)
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({error});
          Finish();
          return;
        }

        const auto value =
            eval_payload.value("result", nlohmann::json::object())
                .value("value", nlohmann::json());
        if (!value.is_object())
        {
          web_state["scroll_ratio"] = 0.0;
          web_state["errors"] = nlohmann::json::array({"invalid_eval_result"});
          Finish();
          return;
        }

        const double y = value.value("y", 0.0);
        const double h = value.value("h", 0.0);
        const double vh = value.value("vh", 0.0);
        const std::string title = value.value("t", "");
        if (!title.empty())
        {
          web_state["title"] = title;
        }
        if (vh > 0.0)
        {
          web_state["viewport_h"] = vh;
        }
        if (h > 0.0)
        {
          web_state["content_h"] = h;
        }

        const double denom = std::max(1.0, h - vh);
        const double ratio = std::clamp(y / denom, 0.0, 1.0);
        web_state["scroll_ratio"] = ratio;
        web_state["scroll_y"] = y;
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;
        payload["web_states"] = nlohmann::json::array({web_state});

        integrations::SnapshotCreateParams params;
        params.title = "Manual Snapshot";
        params.kind = "manual";
        params.reason = "manual_freeze";
        if (!note.empty())
        {
          params.note = note;
        }
        params.pinned = false;
        params.payload = payload;

        main_window->op_manager().UpdateMessage(op_id, "Writing snapshot...");

        auto future = worker->Post([params](store::StoreApi &api)
                                   {
          integrations::SnapshotRecord record;
          std::string err;
          if (!integrations::CreateSnapshotBlock(api, params, &record, &err))
          {
            return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
          }
          nlohmann::json resp;
          resp["snapshot_id"] = record.snapshot_id;
          resp["created_at_ms"] = record.created_at_ms;
            resp["payload"] = {
              {"payload_ref", record.payload_info.payload_ref},
              {"payload_digest", record.payload_info.payload_digest},
              {"payload_size", record.payload_info.payload_size}};
          return OkResponse(resp); });

        std::thread([self = shared_from_this(), future = std::move(future)]() mutable
                    {
          IpcResponse resp;
          try
          {
            const auto status =
                future.wait_for(std::chrono::milliseconds(self->write_budget_ms));
            if (status != std::future_status::ready)
            {
              resp = ErrorResponse(504, "timeout writing snapshot");
            }
            else
            {
              resp = future.get();
            }
          }
          catch (const std::exception &e)
          {
            resp = ErrorResponse(500, e.what());
          }

          if (resp.ok)
          {
            nlohmann::json details;
            try
            {
              details = util::ParseJsonStrict(resp.payload);
            }
            catch (...)
            {
              details = nlohmann::json::object();
            }
            spdlog::info("FreezeSnapshot completed op_id={} snapshot_id={}",
                         self->op_id,
                         details.value("snapshot_id", std::string("")));
            self->main_window->op_manager().Succeed(self->op_id, "Freeze complete", details);
          }
          else
          {
            spdlog::error("FreezeSnapshot failed op_id={} code={} error={}", self->op_id,
                          resp.error_code, resp.error);
            nlohmann::json d;
            d["stage"] = "write_snapshot";
            d["web_state"] = self->web_state;
            self->main_window->op_manager().Fail(self->op_id, resp.error_code,
                                                 resp.error, "Freeze failed", d);
          } })
            .detach();
      }
    };

    struct SnapshotLoadResult
    {
      bool ok = false;
      std::string error;
      std::string snapshot_id;
      nlohmann::json payload;
      bool digest_mismatch = false;
    };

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
        const auto parsed = util::ParseJsonStrict(it->second.value_json);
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

    SnapshotLoadResult LoadSnapshotPayload(store::StoreApi &api,
                                           const std::string &snapshot_id)
    {
      SnapshotLoadResult out;
      out.snapshot_id = snapshot_id;
      std::string err;
      const auto block = api.GetBlock(snapshot_id, &err);
      if (!block)
      {
        out.error = err.empty() ? "snapshot not found" : err;
        return out;
      }
      const auto payload_ref = ReadPropText(block->properties, "_payload_ref");
      if (!payload_ref || payload_ref->empty())
      {
        out.error = "snapshot missing _payload_ref";
        return out;
      }
      const auto payload_digest = ReadPropText(block->properties, "_payload_digest");

      std::string payload_raw;
      if (!integrations::ReadSnapshotPayloadFile(*payload_ref, &payload_raw, &err))
      {
        out.error = err.empty() ? "failed to read snapshot payload" : err;
        return out;
      }

      try
      {
        out.payload = util::ParseJsonStrict(payload_raw);
      }
      catch (const std::exception &e)
      {
        out.error = e.what();
        return out;
      }

      if (payload_digest && !payload_digest->empty())
      {
        const auto actual = util::Sha256Hex(payload_raw);
        if (!actual.empty() && actual != *payload_digest)
        {
          out.digest_mismatch = true;
        }
      }

      out.ok = true;
      return out;
    }

    struct RestoreWebState
    {
      std::string block_id;
      std::string url;
      std::optional<double> scroll_ratio;
      std::optional<double> scroll_y;
    };

    struct RestoreWebResult
    {
      std::string block_id;
      std::string url;
      bool navigated_ok = false;
      bool wait_ok = false;
      bool scrolled_ok = false;
      std::vector<std::string> errors;
    };

    struct SnapshotRestoreContext : public std::enable_shared_from_this<SnapshotRestoreContext>
    {
      MainWindow *main_window = nullptr;
      CefRefPtr<CefMessageRouterBrowserSide::Callback> callback;
      std::string snapshot_id;
      nlohmann::json payload;
      bool digest_mismatch = false;

      RestoreWebState target;
      RestoreWebResult result;
      bool layout_ok = true;
      std::vector<std::string> layout_errors;
      std::string pane_id;

      bool finished = false;
      int64_t restore_started_at_ms = 0;
      bool ready_ok = false;
      bool stable_ok = false;
      int stable_count = 0;
      double last_scroll_height = -1.0;
      std::chrono::steady_clock::time_point deadline;
      std::chrono::steady_clock::time_point ready_deadline;
      std::chrono::steady_clock::time_point stable_deadline;
      std::chrono::steady_clock::time_point web_start;

      void Start()
      {
        if (!main_window)
        {
          PostFailure(callback, 500, "restore: main_window missing");
          return;
        }
        pane_id = SelectLivePaneId(main_window, nlohmann::json::object());

        restore_started_at_ms = NowUnixMs();
        deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
        LogSnapshotRestore("info", "snapshot_restore_start", "",
                           {{"snapshot_id", snapshot_id},
                            {"digest_mismatch", digest_mismatch}});

        ApplyLayout();
        if (!SelectWebTarget())
        {
          const std::string reason =
              layout_errors.empty() ? "web_states_missing" : layout_errors.back();
          FinishWithoutTarget(reason);
          return;
        }
        StartWebRestore();
      }

      void ApplyLayout()
      {
        const auto layout = payload.value("layout", nlohmann::json());
        if (!layout.is_object())
        {
          layout_ok = false;
          layout_errors.push_back("layout_missing");
        }
        if (digest_mismatch)
        {
          layout_errors.push_back("payload_digest_mismatch");
        }
      }

      bool SelectWebTarget()
      {
        const auto states = payload.value("web_states", nlohmann::json::array());
        if (!states.is_array() || states.empty())
        {
          layout_errors.push_back("web_states_missing");
          return false;
        }
        std::optional<nlohmann::json> chosen;
        for (const auto &item : states)
        {
          if (!item.is_object())
            continue;
          const std::string block_id = item.value("block_id", "");
          if (block_id == kWorkspaceWebPanelId)
          {
            chosen = item;
            break;
          }
          if (!chosen)
          {
            chosen = item;
          }
        }
        if (!chosen || !chosen->is_object())
        {
          layout_errors.push_back("web_states_invalid");
          return false;
        }
        target.block_id = chosen->value("block_id", kWorkspaceWebPanelId);
        target.url = chosen->value("url", "");
        if (chosen->contains("scroll_ratio") && (*chosen)["scroll_ratio"].is_number())
        {
          target.scroll_ratio = (*chosen)["scroll_ratio"].get<double>();
        }
        if (chosen->contains("scroll_y") && (*chosen)["scroll_y"].is_number())
        {
          target.scroll_y = (*chosen)["scroll_y"].get<double>();
        }
        return true;
      }

      void FinishWithoutTarget(const std::string &reason)
      {
        result.block_id = kWorkspaceWebPanelId;
        result.url.clear();
        result.navigated_ok = false;
        result.wait_ok = false;
        result.scrolled_ok = false;
        result.errors.push_back(reason);
        web_start = std::chrono::steady_clock::now();

        LogSnapshotRestore("info", "snapshot_restore_web_start", result.url,
                           {{"snapshot_id", snapshot_id},
                            {"block_id", result.block_id},
                            {"url", result.url}});

        FinishWeb();
      }

      void StartWebRestore()
      {
        result.block_id = target.block_id;
        result.url = target.url;
        web_start = std::chrono::steady_clock::now();
        if (pane_id.empty())
        {
          pane_id = SelectLivePaneId(main_window, nlohmann::json::object());
        }

        LogSnapshotRestore("info", "snapshot_restore_web_start", target.url,
                           {{"snapshot_id", snapshot_id},
                            {"block_id", target.block_id},
                            {"url", target.url}});

        if (target.url.empty())
        {
          result.errors.push_back("missing_url");
          FinishWeb();
          return;
        }

        main_window->LoadUrlInWebPanel(target.url);
        result.navigated_ok = true;

        if (!IsHttpUrl(target.url))
        {
          ready_ok = true;
          stable_ok = true;
          result.scrolled_ok = false;
          result.errors.push_back("scheme_disallowed");
          FinishWeb();
          return;
        }

        ready_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        stable_deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        WaitForReadyState();
      }

      bool CheckGlobalTimeout(const char *reason)
      {
        if (finished)
        {
          return true;
        }
        if (std::chrono::steady_clock::now() <= deadline)
        {
          return false;
        }
        result.errors.push_back(reason);
        FinishWeb();
        return true;
      }

      void EvalWithTimeout(const nlohmann::json &params,
                           int timeout_ms,
                           std::function<void(bool ok, const nlohmann::json &payload,
                                              const std::string &error)>
                               cb)
      {
        const auto devtools = GetLiveDevTools(main_window, pane_id);
        if (!devtools)
        {
          cb(false, nlohmann::json::object(), "devtools_unavailable");
          return;
        }
        auto done = std::make_shared<bool>(false);
        PostDelayedToUi(timeout_ms, [weak = weak_from_this(), done, cb]()
                        {
      if (!weak.lock() || *done) {
        return;
      }
      *done = true;
      cb(false, nlohmann::json::object(), "eval_timeout"); });
        devtools->Execute(
            "Runtime.evaluate", params,
            [weak = weak_from_this(), done, cb](bool ok, const nlohmann::json &eval_payload,
                                                const std::string &error)
            {
              if (!weak.lock() || *done)
              {
                return;
              }
              *done = true;
              cb(ok, eval_payload, error);
            });
      }

      void WaitForReadyState()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        if (std::chrono::steady_clock::now() > ready_deadline)
        {
          ready_ok = false;
          result.errors.push_back("ready_timeout");
          WaitForScrollStable();
          return;
        }

        nlohmann::json p;
        p["expression"] = "document.readyState";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 500,
            [weak = weak_from_this()](bool ok, const nlohmann::json &eval_payload,
                                      const std::string &)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                PostDelayedToUi(200, [weak]()
                                {
              if (auto self2 = weak.lock()) {
                self2->WaitForReadyState();
              } });
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              if (value.is_string() && value.get<std::string>() == "complete")
              {
                self->ready_ok = true;
                self->WaitForScrollStable();
                return;
              }
              PostDelayedToUi(200, [weak]()
                              {
            if (auto self2 = weak.lock()) {
              self2->WaitForReadyState();
            } });
            });
      }

      void WaitForScrollStable()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        if (std::chrono::steady_clock::now() > stable_deadline)
        {
          stable_ok = false;
          result.errors.push_back("scroll_height_timeout");
          ApplyScroll();
          return;
        }

        nlohmann::json p;
        p["expression"] = "document.documentElement.scrollHeight";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 500,
            [weak = weak_from_this()](bool ok, const nlohmann::json &eval_payload,
                                      const std::string &)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                PostDelayedToUi(200, [weak]()
                                {
              if (auto self2 = weak.lock()) {
                self2->WaitForScrollStable();
              } });
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              const double height = value.is_number() ? value.get<double>() : -1.0;
              if (height > 0.0 && height == self->last_scroll_height)
              {
                self->stable_count++;
              }
              else
              {
                self->stable_count = 1;
                self->last_scroll_height = height;
              }
              if (self->stable_count >= 3)
              {
                self->stable_ok = true;
                self->ApplyScroll();
                return;
              }
              PostDelayedToUi(200, [weak]()
                              {
            if (auto self2 = weak.lock()) {
              self2->WaitForScrollStable();
            } });
            });
      }

      void ApplyScroll()
      {
        if (CheckGlobalTimeout("restore_timeout"))
        {
          return;
        }
        const bool has_scroll_y = target.scroll_y && *target.scroll_y >= 0.0;
        const double ratio = target.scroll_ratio.value_or(0.0);

        nlohmann::json p;
        if (has_scroll_y)
        {
          p["expression"] =
              "(() => { const y=" + std::to_string(*target.scroll_y) +
              "; window.scrollTo(0, y); return {y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight}; })()";
        }
        else
        {
          p["expression"] =
              "(() => { const ratio=" + std::to_string(ratio) +
              "; const h=document.documentElement.scrollHeight; const vh=window.innerHeight; const y=Math.max(0, (h - vh) * ratio); window.scrollTo(0, y); return {y, h, vh}; })()";
        }
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 1000,
            [weak = weak_from_this(), ratio, has_scroll_y](bool ok,
                                                           const nlohmann::json &eval_payload,
                                                           const std::string &error)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                self->result.scrolled_ok = false;
                self->result.errors.push_back(error.empty() ? "scroll_failed" : error);
                self->FinishWeb();
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              double target_y = 0.0;
              if (value.is_object())
              {
                target_y = value.value("y", 0.0);
              }
              self->VerifyScroll(target_y, ratio, has_scroll_y);
            });
      }

      void VerifyScroll(double target_y, double target_ratio, bool has_scroll_y)
      {
        nlohmann::json p;
        p["expression"] =
            "({y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight})";
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        EvalWithTimeout(
            p, 1000,
            [weak = weak_from_this(), target_y, target_ratio, has_scroll_y](
                bool ok, const nlohmann::json &eval_payload, const std::string &error)
            {
              auto self = weak.lock();
              if (!self || self->finished)
              {
                return;
              }
              if (!ok)
              {
                self->result.scrolled_ok = false;
                self->result.errors.push_back(error.empty() ? "scroll_verify_failed" : error);
                self->FinishWeb();
                return;
              }
              const auto value =
                  eval_payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
              const double y = value.value("y", 0.0);
              const double h = value.value("h", 0.0);
              const double vh = value.value("vh", 0.0);
              const double denom = std::max(1.0, h - vh);
              const double actual_ratio = std::clamp(y / denom, 0.0, 1.0);
              double expected_ratio = target_ratio;
              if (has_scroll_y && h > 0.0 && vh > 0.0)
              {
                expected_ratio = std::clamp(target_y / denom, 0.0, 1.0);
              }
              const bool ok_y = std::abs(y - target_y) <= 50.0;
              const bool ok_ratio = std::abs(actual_ratio - expected_ratio) <= 0.02;
              self->result.scrolled_ok = ok_y || ok_ratio;
              if (!self->result.scrolled_ok)
              {
                self->result.errors.push_back("scroll_verify_failed");
              }
              self->FinishWeb();
            });
      }

      void FinishWeb()
      {
        if (finished)
        {
          return;
        }
        result.wait_ok = ready_ok && stable_ok;
        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - web_start)
                                    .count();
        LogSnapshotRestore(
            "info", "snapshot_restore_web_done", result.url,
            {{"snapshot_id", snapshot_id},
             {"block_id", result.block_id},
             {"url", result.url},
             {"navigated_ok", result.navigated_ok},
             {"wait_ok", result.wait_ok},
             {"scrolled_ok", result.scrolled_ok},
             {"elapsed_ms", elapsed_ms},
             {"errors", result.errors}});
        Finish();
      }

      void Finish()
      {
        if (finished)
        {
          return;
        }
        finished = true;
        const int64_t ended_at_ms = NowUnixMs();
        const bool overall_ok =
            layout_ok && result.navigated_ok && result.wait_ok && result.scrolled_ok;

        LogSnapshotRestore(
            "info", "snapshot_restore_done", result.url,
            {{"snapshot_id", snapshot_id},
             {"layout_ok", layout_ok},
             {"overall_ok", overall_ok},
             {"web_count", 1},
             {"errors", layout_errors}});

        nlohmann::json resp;
        resp["ok"] = true;
        resp["snapshot_id"] = snapshot_id;
        resp["started_at_ms"] = restore_started_at_ms;
        resp["ended_at_ms"] = ended_at_ms;
        resp["layout_ok"] = layout_ok;
        resp["layout_errors"] = layout_errors;
        resp["overall_ok"] = overall_ok;
        resp["results"] = nlohmann::json::array();
        resp["results"].push_back(nlohmann::json{
            {"block_id", result.block_id},
            {"url", result.url},
            {"navigated_ok", result.navigated_ok},
            {"wait_ok", result.wait_ok},
            {"scrolled_ok", result.scrolled_ok},
            {"errors", result.errors},
        });

        PostSuccess(callback, util::DumpCanonical(resp));
      }
    };

    std::optional<nlohmann::json> ParseValueJson(const aw::store::PropertyValue &value)
    {
      try
      {
        return aw::util::ParseJsonStrict(value.value_json);
      }
      catch (...)
      {
        return std::nullopt;
      }
    }

    std::string PropertyString(const aw::store::PropertyMap &props, const char *key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::string();
      }
      if (auto parsed = ParseValueJson(it->second))
      {
        if (parsed->is_string())
        {
          return parsed->get<std::string>();
        }
      }
      return std::string();
    }

    std::optional<int64_t> PropertyInt64(const aw::store::PropertyMap &props, const char *key)
    {
      const auto it = props.find(key);
      if (it == props.end())
      {
        return std::nullopt;
      }
      if (auto parsed = ParseValueJson(it->second))
      {
        if (parsed->is_number_integer())
        {
          return parsed->get<int64_t>();
        }
      }
      return std::nullopt;
    }

    nlohmann::json PropertyMapToJson(const aw::store::PropertyMap &props)
    {
      nlohmann::json out = nlohmann::json::object();
      for (const auto &[key, value] : props)
      {
        out[key] = nlohmann::json{
            {"value_type", value.value_type},
            {"value_json", value.value_json},
        };
      }
      return out;
    }

    nlohmann::json BlockWithPropertiesToJson(const aw::store::BlockWithProperties &row)
    {
      nlohmann::json block;
      block["id"] = row.block.id;
      block["type"] = row.block.type;
      if (row.block.parent_id)
      {
        block["parent_id"] = *row.block.parent_id;
      }
      else
      {
        block["parent_id"] = nullptr;
      }
      block["created_at_ms"] = row.block.created_at_ms;
      block["updated_at_ms"] = row.block.updated_at_ms;

      nlohmann::json out;
      out["block"] = std::move(block);
      out["properties"] = PropertyMapToJson(row.properties);
      return out;
    }

    nlohmann::json RunSummaryToJson(const aw::store::BlockWithProperties &row)
    {
      nlohmann::json out;
      out["run_id"] = row.block.id;
      out["title"] = PropertyString(row.properties, "_title");
      out["status"] = PropertyString(row.properties, "_status");
      out["origin"] = PropertyString(row.properties, "_origin");
      out["url"] = PropertyString(row.properties, "_url");
      if (auto started = PropertyInt64(row.properties, "_started_at"))
      {
        out["started_at"] = *started;
      }
      else
      {
        out["started_at"] = nullptr;
      }
      if (auto ended = PropertyInt64(row.properties, "_ended_at"))
      {
        out["ended_at"] = *ended;
      }
      else
      {
        out["ended_at"] = nullptr;
      }
      out["updated_at"] = row.block.updated_at_ms;
      return out;
    }

    nlohmann::json LogEventRowToJson(const aw::store::LogEventIndexRow &row)
    {
      nlohmann::json out;
      out["event_id"] = row.event_id;
      out["source"] = row.source;
      out["file_path"] = row.file_path;
      out["file_offset"] = row.file_offset;
      out["byte_len"] = row.byte_len;
      out["payload_hash"] = row.payload_hash;
      out["ts_ms"] = row.ts_ms;
      out["event_type"] = row.event_type;
      if (row.run_id)
      {
        out["run_id"] = *row.run_id;
      }
      else
      {
        out["run_id"] = nullptr;
      }
      if (row.event_seq)
      {
        out["event_seq"] = *row.event_seq;
      }
      else
      {
        out["event_seq"] = nullptr;
      }
      if (row.summary)
      {
        out["summary"] = *row.summary;
      }
      else
      {
        out["summary"] = nullptr;
      }
      return out;
    }

    std::optional<aw::store::QueryCursor> ParseRunCursor(const nlohmann::json &cursor,
                                                         std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("updated_at_ms") || !cursor.contains("id"))
      {
        if (error)
          *error = "cursor requires updated_at_ms and id";
        return std::nullopt;
      }
      const auto &updated = cursor.at("updated_at_ms");
      const auto &id = cursor.at("id");
      if (!updated.is_number_integer() || !id.is_string())
      {
        if (error)
          *error = "cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
    }

    nlohmann::json RunCursorToJson(const aw::store::QueryCursor &cursor)
    {
      return nlohmann::json{
          {"updated_at_ms", cursor.updated_at_ms},
          {"id", cursor.id},
      };
    }

    std::optional<aw::store::QueryCursor> ParseViewCursor(const nlohmann::json &cursor,
                                                          std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("updated_at") || !cursor.contains("id"))
      {
        if (error)
          *error = "cursor requires updated_at and id";
        return std::nullopt;
      }
      const auto &updated = cursor.at("updated_at");
      const auto &id = cursor.at("id");
      if (!updated.is_number_integer() || !id.is_string())
      {
        if (error)
          *error = "cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::QueryCursor{updated.get<int64_t>(), id.get<std::string>()};
    }

    nlohmann::json ViewCursorToJson(const aw::store::QueryCursor &cursor)
    {
      return nlohmann::json{
          {"updated_at", cursor.updated_at_ms},
          {"id", cursor.id},
      };
    }

    std::optional<aw::store::LogEventQueryCursor> ParseEventCursor(
        const nlohmann::json &cursor,
        std::string *error)
    {
      if (!cursor.is_object())
      {
        if (error)
          *error = "events_cursor must be an object";
        return std::nullopt;
      }
      if (!cursor.contains("ts_ms") || !cursor.contains("event_id"))
      {
        if (error)
          *error = "events_cursor requires ts_ms and event_id";
        return std::nullopt;
      }
      const auto &ts_ms = cursor.at("ts_ms");
      const auto &event_id = cursor.at("event_id");
      if (!ts_ms.is_number_integer() || !event_id.is_string())
      {
        if (error)
          *error = "events_cursor has invalid fields";
        return std::nullopt;
      }
      return aw::store::LogEventQueryCursor{ts_ms.get<int64_t>(),
                                            event_id.get<std::string>()};
    }

    nlohmann::json EventCursorToJson(const aw::store::LogEventQueryCursor &cursor)
    {
      return nlohmann::json{
          {"ts_ms", cursor.ts_ms},
          {"event_id", cursor.event_id},
      };
    }

    nlohmann::json ParseJsonOrNull(const std::optional<std::string> &value)
    {
      if (!value || value->empty())
      {
        return nullptr;
      }
      try
      {
        return util::ParseJsonStrict(*value);
      }
      catch (...)
      {
        return nullptr;
      }
    }

    nlohmann::json WorkspaceRowToJson(const aw::store::WorkspaceRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["name"] = row.name;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      out["last_opened_at_ms"] = row.last_opened_at_ms;
      out["is_default"] = row.is_default;
      if (row.layout_version)
      {
        out["layout_version"] = *row.layout_version;
      }
      else
      {
        out["layout_version"] = nullptr;
      }
      out["ui_prefs"] = ParseJsonOrNull(row.ui_prefs_json);
      return out;
    }

    nlohmann::json TabRowToJson(const aw::store::TabRow &row)
    {
      nlohmann::json out;
      out["tab_id"] = row.tab_id;
      out["workspace_id"] = row.workspace_id;
      out["title_last"] = row.title_last;
      out["url_last"] = row.url_last;
      out["color"] = row.color;
      out["resume_state"] = row.resume_state;
      out["last_scroll"] = ParseJsonOrNull(row.last_scroll_json);
      out["offline_artifacts"] = ParseJsonOrNull(row.offline_artifacts_json);
      out["position"] = row.position;
      return out;
    }

    nlohmann::json PaneRowToJson(const aw::store::PaneRow &row)
    {
      nlohmann::json out;
      out["pane_id"] = row.pane_id;
      out["workspace_id"] = row.workspace_id;
      out["tab_id"] = row.tab_id;
      out["note"] = row.note;
      out["x"] = row.x;
      out["y"] = row.y;
      out["w"] = row.w;
      out["h"] = row.h;
      out["z_index"] = row.z_index;
      out["is_focused"] = row.is_focused;
      return out;
    }

    nlohmann::json DesktopNodeRowToJson(const aw::store::DesktopNodeRow &row)
    {
      nlohmann::json out;
      out["node_id"] = row.node_id;
      out["workspace_id"] = row.workspace_id;
      out["node_type"] = row.node_type;
      out["state"] = row.state;
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["note"] = row.note ? nlohmann::json(*row.note) : nlohmann::json(nullptr);
      out["color"] = row.color ? nlohmann::json(*row.color) : nlohmann::json(nullptr);
      out["quick_resume_enabled"] = row.quick_resume_enabled;
      out["resume_state"] =
          row.resume_state ? nlohmann::json(*row.resume_state) : nlohmann::json(nullptr);
      out["last_scroll"] = ParseJsonOrNull(row.last_scroll_json);
      out["offline_artifacts"] = ParseJsonOrNull(row.offline_artifacts_json);
      out["parent_node_id"] =
          row.parent_node_id ? nlohmann::json(*row.parent_node_id) : nlohmann::json(nullptr);
      out["x"] = row.x;
      out["y"] = row.y;
      out["w"] = row.w;
      out["h"] = row.h;
      out["z_index"] = row.z_index;
      out["is_focused"] = row.is_focused;
      out["source_tab_id"] =
          row.source_tab_id ? nlohmann::json(*row.source_tab_id) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json DesktopEdgeRowToJson(const aw::store::DesktopEdgeRow &row)
    {
      nlohmann::json out;
      out["edge_id"] = row.edge_id;
      out["workspace_id"] = row.workspace_id;
      out["from_node_id"] = row.from_node_id;
      out["to_node_id"] = row.to_node_id;
      out["relation_type"] = row.relation_type;
      out["label"] = row.label ? nlohmann::json(*row.label) : nlohmann::json(nullptr);
      out["source_url"] =
          row.source_url ? nlohmann::json(*row.source_url) : nlohmann::json(nullptr);
      out["source_anchor_text"] = row.source_anchor_text
                                      ? nlohmann::json(*row.source_anchor_text)
                                      : nlohmann::json(nullptr);
      out["weakened"] = row.weakened;
      out["broken"] = row.broken;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json FolderItemRowToJson(const aw::store::FolderItemRow &row)
    {
      nlohmann::json out;
      out["folder_id"] = row.folder_id;
      out["item_id"] = row.item_id;
      out["item_order"] = row.item_order;
      out["snapshot_ref"] =
          row.snapshot_ref ? nlohmann::json(*row.snapshot_ref) : nlohmann::json(nullptr);
      out["title"] = row.title ? nlohmann::json(*row.title) : nlohmann::json(nullptr);
      out["url"] = row.url ? nlohmann::json(*row.url) : nlohmann::json(nullptr);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json LegacyNodeMapRowToJson(const aw::store::LegacyNodeMapRow &row)
    {
      nlohmann::json out;
      out["workspace_id"] = row.workspace_id;
      out["legacy_kind"] = row.legacy_kind;
      out["legacy_id"] = row.legacy_id;
      out["node_id"] = row.node_id;
      out["migrated_at_ms"] = row.migrated_at_ms;
      return out;
    }

    nlohmann::json EnvironmentRowToJson(const aw::store::EnvironmentRow &row)
    {
      nlohmann::json out;
      out["env_id"] = row.env_id;
      out["name"] = row.name;
      out["is_default"] = row.is_default;
      out["metadata"] = ParseJsonOrNull(row.metadata_json);
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    nlohmann::json PaneEnvBindingRowToJson(const aw::store::PaneEnvBindingRow &row)
    {
      nlohmann::json out;
      out["pane_id"] = row.pane_id;
      out["env_id"] = row.env_id;
      out["created_at_ms"] = row.created_at_ms;
      out["updated_at_ms"] = row.updated_at_ms;
      return out;
    }

    IpcResponse BuildVnextStateResponse(aw::store::StoreApi &api,
                                        const std::string &requested_workspace_id)
    {
      std::string err;
      std::vector<aw::store::WorkspaceRow> workspaces;
      if (!api.ListWorkspaces(&workspaces, &err))
      {
        return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
      }

      std::string workspace_id = requested_workspace_id;
      if (workspace_id.empty())
      {
        const auto settings = LoadUiSettings();
        if (settings.contains("last_workspace_id") &&
            settings.at("last_workspace_id").is_string())
        {
          workspace_id = settings.at("last_workspace_id").get<std::string>();
        }
      }
      if (workspace_id.empty())
      {
        for (const auto &ws : workspaces)
        {
          if (ws.is_default)
          {
            workspace_id = ws.workspace_id;
            break;
          }
        }
      }
      if (workspace_id.empty() && !workspaces.empty())
      {
        workspace_id = workspaces.front().workspace_id;
      }

      std::vector<aw::store::DesktopNodeRow> nodes;
      std::vector<aw::store::DesktopEdgeRow> edges;
      std::vector<aw::store::LegacyNodeMapRow> legacy_maps;
      nlohmann::json folder_items = nlohmann::json::object();

      if (!workspace_id.empty())
      {
        if (!api.ListDesktopNodes(workspace_id, &nodes, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListDesktopNodes failed" : err);
        }
        if (!api.ListDesktopEdges(workspace_id, &edges, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListDesktopEdges failed" : err);
        }
        if (!api.ListLegacyNodeMappings(workspace_id, &legacy_maps, &err))
        {
          return ErrorResponse(500, err.empty() ? "ListLegacyNodeMappings failed" : err);
        }
        for (const auto &node : nodes)
        {
          if (node.node_type != "folder")
          {
            continue;
          }
          std::vector<aw::store::FolderItemRow> items;
          if (!api.ListFolderItems(node.node_id, &items, &err))
          {
            return ErrorResponse(500, err.empty() ? "ListFolderItems failed" : err);
          }
          folder_items[node.node_id] = nlohmann::json::array();
          for (const auto &item : items)
          {
            folder_items[node.node_id].push_back(FolderItemRowToJson(item));
          }
        }
      }

      nlohmann::json resp;
      resp["ok"] = true;
      resp["contract_version"] = "vnext-1";
      resp["compat_mode"] = "dual-stack";
      resp["workspaces"] = nlohmann::json::array();
      for (const auto &ws : workspaces)
      {
        resp["workspaces"].push_back(WorkspaceRowToJson(ws));
      }
      resp["workspace_id"] = workspace_id.empty() ? nlohmann::json(nullptr)
                                                  : nlohmann::json(workspace_id);
      resp["nodes"] = nlohmann::json::array();
      for (const auto &node : nodes)
      {
        resp["nodes"].push_back(DesktopNodeRowToJson(node));
      }
      resp["edges"] = nlohmann::json::array();
      for (const auto &edge : edges)
      {
        resp["edges"].push_back(DesktopEdgeRowToJson(edge));
      }
      resp["folder_items"] = folder_items;
      resp["legacy_mappings"] = nlohmann::json::array();
      for (const auto &mapping : legacy_maps)
      {
        resp["legacy_mappings"].push_back(LegacyNodeMapRowToJson(mapping));
      }
      return OkResponse(resp);
    }

    IpcResponse ApplyVnextAction(aw::store::StoreApi &api, const nlohmann::json &action)
    {
      auto opt_string = [&](const nlohmann::json &obj, const char *key)
          -> std::optional<std::string>
      {
        if (!obj.contains(key) || obj.at(key).is_null())
        {
          return std::nullopt;
        }
        if (!obj.at(key).is_string())
        {
          return std::nullopt;
        }
        return obj.at(key).get<std::string>();
      };

      auto opt_json_string = [&](const nlohmann::json &obj, const char *key,
                                 std::string *error) -> std::optional<std::string>
      {
        if (!obj.contains(key) || obj.at(key).is_null())
        {
          return std::nullopt;
        }
        try
        {
          return aw::util::DumpCanonical(obj.at(key));
        }
        catch (const std::exception &e)
        {
          if (error)
          {
            *error = e.what();
          }
          return std::nullopt;
        }
      };

      const auto action_type = action.value("type", "");
      if (action_type.empty())
      {
        return ErrorResponse(400, "action.type is required");
      }

      std::string err;
      nlohmann::json resp;
      resp["ok"] = true;
      resp["contract_version"] = "vnext-1";
      resp["action_type"] = action_type;

      if (action_type == "node.create")
      {
        const auto workspace_id = action.value("workspace_id", "");
        const auto node_type = action.value("node_type", "pane");
        const auto state = action.value("state", "open");
        if (workspace_id.empty())
        {
          return ErrorResponse(400, "node.create: workspace_id is required");
        }
        aw::store::DesktopNodeRow row;
        if (!api.CreateDesktopNode(
                workspace_id, node_type, state,
                opt_string(action, "title"),
                opt_string(action, "url"),
                opt_string(action, "note"),
                opt_string(action, "color"),
                action.value("quick_resume_enabled", false),
                opt_string(action, "resume_state"),
                opt_json_string(action, "last_scroll", &err),
                opt_json_string(action, "offline_artifacts", &err),
                opt_string(action, "parent_node_id"),
                action.value("x", 0.0),
                action.value("y", 0.0),
                action.value("w", 960.0),
                action.value("h", 640.0),
                action.contains("z_index")
                    ? std::optional<int64_t>(action.value("z_index", 0ll))
                    : std::nullopt,
                action.value("is_focused", false),
                opt_string(action, "source_tab_id"),
                &row, &err))
        {
          return ErrorResponse(500, err.empty() ? "CreateDesktopNode failed" : err);
        }
        resp["node"] = DesktopNodeRowToJson(row);
        return OkResponse(resp);
      }

      if (action_type == "node.update")
      {
        const auto node_id = action.value("node_id", "");
        if (node_id.empty())
        {
          return ErrorResponse(400, "node.update: node_id is required");
        }
        auto row = api.GetDesktopNode(node_id, &err);
        if (!row)
        {
          if (err.empty())
          {
            return ErrorResponse(404, "node not found");
          }
          return ErrorResponse(500, err);
        }

        if (action.contains("state"))
        {
          if (!action.at("state").is_string())
          {
            return ErrorResponse(400, "node.update: state must be string");
          }
          row->state = action.at("state").get<std::string>();
        }
        if (action.contains("node_type"))
        {
          if (!action.at("node_type").is_string())
          {
            return ErrorResponse(400, "node.update: node_type must be string");
          }
          row->node_type = action.at("node_type").get<std::string>();
        }
        if (action.contains("title"))
        {
          row->title = opt_string(action, "title");
        }
        if (action.contains("url"))
        {
          row->url = opt_string(action, "url");
        }
        if (action.contains("note"))
        {
          row->note = opt_string(action, "note");
        }
        if (action.contains("color"))
        {
          row->color = opt_string(action, "color");
        }
        if (action.contains("quick_resume_enabled"))
        {
          if (!action.at("quick_resume_enabled").is_boolean())
          {
            return ErrorResponse(400, "node.update: quick_resume_enabled must be boolean");
          }
          row->quick_resume_enabled = action.at("quick_resume_enabled").get<bool>();
        }
        if (action.contains("resume_state"))
        {
          row->resume_state = opt_string(action, "resume_state");
        }
        if (action.contains("last_scroll"))
        {
          row->last_scroll_json = opt_json_string(action, "last_scroll", &err);
        }
        if (action.contains("offline_artifacts"))
        {
          row->offline_artifacts_json =
              opt_json_string(action, "offline_artifacts", &err);
        }
        if (action.contains("parent_node_id"))
        {
          row->parent_node_id = opt_string(action, "parent_node_id");
        }
        if (action.contains("x"))
        {
          row->x = action.value("x", row->x);
        }
        if (action.contains("y"))
        {
          row->y = action.value("y", row->y);
        }
        if (action.contains("w"))
        {
          row->w = action.value("w", row->w);
        }
        if (action.contains("h"))
        {
          row->h = action.value("h", row->h);
        }
        if (action.contains("z_index"))
        {
          row->z_index = action.value("z_index", row->z_index);
        }
        if (action.contains("is_focused"))
        {
          row->is_focused = action.value("is_focused", row->is_focused);
        }
        if (action.contains("source_tab_id"))
        {
          row->source_tab_id = opt_string(action, "source_tab_id");
        }
        row->updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopNodeRow(*row, &err))
        {
          return ErrorResponse(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
        }
        resp["node"] = DesktopNodeRowToJson(*row);
        return OkResponse(resp);
      }

      if (action_type == "node.delete")
      {
        const auto node_id = action.value("node_id", "");
        if (node_id.empty())
        {
          return ErrorResponse(400, "node.delete: node_id is required");
        }
        if (!api.DeleteDesktopNode(node_id, &err))
        {
          return ErrorResponse(500, err.empty() ? "DeleteDesktopNode failed" : err);
        }
        resp["deleted_node_id"] = node_id;
        return OkResponse(resp);
      }

      if (action_type == "edge.create")
      {
        const auto workspace_id = action.value("workspace_id", "");
        const auto from_node_id = action.value("from_node_id", "");
        const auto to_node_id = action.value("to_node_id", "");
        if (workspace_id.empty() || from_node_id.empty() || to_node_id.empty())
        {
          return ErrorResponse(400, "edge.create: workspace_id/from_node_id/to_node_id required");
        }
        aw::store::DesktopEdgeRow edge;
        if (!api.CreateDesktopEdge(
                workspace_id, from_node_id, to_node_id,
                action.value("relation_type", "reference"),
                opt_string(action, "label"),
                opt_string(action, "source_url"),
                opt_string(action, "source_anchor_text"),
                action.value("weakened", false),
                action.value("broken", false),
                &edge, &err))
        {
          return ErrorResponse(500, err.empty() ? "CreateDesktopEdge failed" : err);
        }
        resp["edge"] = DesktopEdgeRowToJson(edge);
        return OkResponse(resp);
      }

      if (action_type == "edge.update")
      {
        const auto edge_id = action.value("edge_id", "");
        if (edge_id.empty())
        {
          return ErrorResponse(400, "edge.update: edge_id is required");
        }
        auto edge = api.GetDesktopEdge(edge_id, &err);
        if (!edge)
        {
          if (err.empty())
          {
            return ErrorResponse(404, "edge not found");
          }
          return ErrorResponse(500, err);
        }

        if (action.contains("label"))
        {
          edge->label = opt_string(action, "label");
        }
        if (action.contains("source_url"))
        {
          edge->source_url = opt_string(action, "source_url");
        }
        if (action.contains("source_anchor_text"))
        {
          edge->source_anchor_text = opt_string(action, "source_anchor_text");
        }
        if (action.contains("weakened"))
        {
          edge->weakened = action.value("weakened", edge->weakened);
        }
        if (action.contains("broken"))
        {
          edge->broken = action.value("broken", edge->broken);
        }
        edge->updated_at_ms = NowUnixMs();
        if (!api.UpsertDesktopEdgeRow(*edge, &err))
        {
          return ErrorResponse(500, err.empty() ? "UpsertDesktopEdgeRow failed" : err);
        }
        resp["edge"] = DesktopEdgeRowToJson(*edge);
        return OkResponse(resp);
      }

      if (action_type == "edge.delete")
      {
        const auto edge_id = action.value("edge_id", "");
        if (edge_id.empty())
        {
          return ErrorResponse(400, "edge.delete: edge_id is required");
        }
        if (!api.DeleteDesktopEdge(edge_id, &err))
        {
          return ErrorResponse(500, err.empty() ? "DeleteDesktopEdge failed" : err);
        }
        resp["deleted_edge_id"] = edge_id;
        return OkResponse(resp);
      }

      return ErrorResponse(400, "unsupported vnext action: " + action_type);
    }

    void AppendAgentAudit(const nlohmann::json &settings,
                          const std::string &kind,
                          const nlohmann::json &payload)
    {
      auto config = integrations::ParseAgentAuditConfig(settings);
      nlohmann::json entry = nlohmann::json::object();
      entry["ts"] = NowIsoUtc();
      entry["level"] = "audit";
      entry["channel"] = "agent";
      entry["kind"] = kind;
      entry["run_id"] = "agent_api";
      entry["origin"] = "";
      entry["url"] = "";
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload;
      std::string ignored;
      if (!integrations::AppendAuditEntry(config, entry, &ignored))
      {
        spdlog::warn("agent audit append failed: {}", ignored);
      }
    }

    struct CollabRegistry
    {
      std::mutex mu;
      std::unordered_map<std::string, integrations::CollabSessionState> sessions;
    };

    CollabRegistry &GlobalCollabRegistry()
    {
      static CollabRegistry registry;
      return registry;
    }

    std::vector<std::string> JsonArrayToStrings(const nlohmann::json &value)
    {
      std::vector<std::string> out;
      if (!value.is_array())
      {
        return out;
      }
      for (const auto &item : value)
      {
        if (item.is_string())
        {
          out.push_back(item.get<std::string>());
        }
      }
      return out;
    }

    bool ParseCollabEvent(const nlohmann::json &value,
                          integrations::CollabEvent *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
        {
          *error = "event output is null";
        }
        return false;
      }
      if (!value.is_object())
      {
        if (error)
        {
          *error = "event must be object";
        }
        return false;
      }
      const auto type = value.value("type", "");
      const auto pane_id = value.value("pane_id", "");
      if (type.empty() || pane_id.empty())
      {
        if (error)
        {
          *error = "event requires type and pane_id";
        }
        return false;
      }
      if (type != "navigate" && type != "scroll" && type != "link_click")
      {
        if (error)
        {
          *error = "event type must be navigate|scroll|link_click";
        }
        return false;
      }
      out->type = type;
      out->pane_id = pane_id;
      out->url = value.value("url", "");
      out->scroll_y = value.value("scroll_y", 0.0);
      out->ts_ms = value.value("ts_ms", 0ll);
      if ((type == "navigate" || type == "link_click") && out->url.empty())
      {
        if (error)
        {
          *error = "navigate/link_click event requires url";
        }
        return false;
      }
      return true;
    }

    nlohmann::json CollabSessionToJson(const integrations::CollabSessionState &session)
    {
      nlohmann::json out = integrations::SerializeCollabSessionState(session);
      out["ok"] = true;
      out["collab_version"] = "v1";
      out["transport"] = "lan-sim";
      return out;
    }

    void AppendCollabAuditIfEnabled(const nlohmann::json &settings,
                                    const std::string &kind,
                                    const nlohmann::json &payload)
    {
      const auto config = integrations::ParseAgentAuditConfig(settings);
      if (!config.audit_collab_events)
      {
        return;
      }
      nlohmann::json entry = nlohmann::json::object();
      entry["ts"] = NowIsoUtc();
      entry["level"] = "audit";
      entry["channel"] = "collab";
      entry["kind"] = kind;
      entry["run_id"] = "collab_api";
      entry["origin"] = "";
      entry["url"] = "";
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = payload;
      std::string ignored;
      integrations::AppendAuditEntry(config, entry, &ignored);
    }

    nlohmann::json LivePaneStateToJson(const aw::LivePaneState &state)
    {
      nlohmann::json out;
      out["attached"] = state.attached;
      out["pane_id"] = state.pane_id.empty() ? nullptr : nlohmann::json(state.pane_id);
      out["tab_id"] = state.tab_id.empty() ? nullptr : nlohmann::json(state.tab_id);
      out["url"] = state.url.empty() ? nullptr : nlohmann::json(state.url);
      out["title"] = state.title.empty() ? nullptr : nlohmann::json(state.title);
      out["can_back"] = state.can_back;
      out["can_forward"] = state.can_forward;
      out["loading"] = state.loading;
      out["attached_count"] = state.attached_count;
      out["attach_generation"] = state.attach_generation;
      return out;
    }

    bool ParseLiveBounds(const nlohmann::json &params, CefRect *out, std::string *error)
    {
      const nlohmann::json *source = &params;
      if (params.contains("bounds"))
      {
        if (!params.at("bounds").is_object())
        {
          if (error)
            *error = "bounds must be an object";
          return false;
        }
        source = &params.at("bounds");
      }
      auto read_number = [&](const char *key, bool required) -> std::optional<double>
      {
        if (!source->contains(key))
        {
          return required ? std::optional<double>() : std::optional<double>(0.0);
        }
        const auto &value = source->at(key);
        if (!value.is_number())
        {
          return std::nullopt;
        }
        return value.get<double>();
      };

      const auto x = read_number("x", true);
      const auto y = read_number("y", true);
      auto w = read_number("w", true);
      auto h = read_number("h", true);
      if (!w)
        w = read_number("width", true);
      if (!h)
        h = read_number("height", true);

      if (!x || !y || !w || !h)
      {
        if (error)
          *error = "bounds must include x, y, w, h";
        return false;
      }

      *out = CefRect(static_cast<int>(std::round(*x)),
                     static_cast<int>(std::round(*y)),
                     static_cast<int>(std::round(*w)),
                     static_cast<int>(std::round(*h)));
      return true;
    }

    std::string SelectLivePaneId(MainWindow *main_window, const nlohmann::json &params)
    {
      if (!main_window || !main_window->live_manager())
      {
        return "";
      }
      const auto requested = params.value("pane_id", "");
      if (!requested.empty())
      {
        return requested;
      }
      auto focused = main_window->live_manager()->focused_pane_id();
      if (!focused.empty())
      {
        return focused;
      }
      const auto states = main_window->live_manager()->GetStates();
      if (!states.empty())
      {
        return states.front().pane_id;
      }
      return "";
    }

    CefRefPtr<CefBrowser> GetLiveBrowser(MainWindow *main_window, const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetBrowser(pane_id);
    }

    CefRefPtr<bridge::DevToolsClient> GetLiveDevTools(MainWindow *main_window,
                                                      const std::string &pane_id)
    {
      if (!main_window || !main_window->live_manager())
      {
        return nullptr;
      }
      return main_window->live_manager()->GetDevTools(pane_id);
    }

    nlohmann::json SchemaRowToJson(const aw::store::SchemaRow &row)
    {
      nlohmann::json out;
      out["schema_id"] = row.schema_id;
      if (row.name)
      {
        out["name"] = *row.name;
      }
      else
      {
        out["name"] = nullptr;
      }
      out["schema_json"] = row.schema_json;
      return out;
    }

    nlohmann::json ViewRowToJson(const aw::store::ViewRow &row)
    {
      nlohmann::json out;
      out["view_id"] = row.view_id;
      out["schema_id"] = row.schema_id;
      if (row.name)
      {
        out["name"] = *row.name;
      }
      else
      {
        out["name"] = nullptr;
      }
      out["view_type"] = row.view_type;
      out["view_json"] = row.view_json;
      return out;
    }

    bool ParsePropertyMap(const nlohmann::json &input, aw::store::PropertyMap *out,
                          std::string *error)
    {
      if (!out)
      {
        if (error)
          *error = "props output is null";
        return false;
      }
      out->clear();
      if (input.is_null())
      {
        return true;
      }
      if (!input.is_object())
      {
        if (error)
          *error = "props must be an object";
        return false;
      }
      for (const auto &item : input.items())
      {
        const auto &value = item.value();
        if (!value.is_object())
        {
          if (error)
            *error = "prop entry must be an object";
          return false;
        }
        if (!value.contains("value_type") || !value.at("value_type").is_string())
        {
          if (error)
            *error = "prop missing value_type";
          return false;
        }
        if (!value.contains("value_json") || !value.at("value_json").is_string())
        {
          if (error)
            *error = "prop missing value_json";
          return false;
        }
        aw::store::PropertyValue prop;
        prop.value_type = value.at("value_type").get<std::string>();
        prop.value_json = value.at("value_json").get<std::string>();
        out->emplace(item.key(), std::move(prop));
      }
      return true;
    }

  } // namespace

  IpcRouter::IpcRouter(MainWindow *main_window) : main_window_(main_window)
  {
    CefMessageRouterConfig config;
    router_ = CefMessageRouterBrowserSide::Create(config);
    router_->AddHandler(this, false);
  }

  bool IpcRouter::OnQuery(CefRefPtr<CefBrowser> /*browser*/,
                          CefRefPtr<CefFrame> /*frame*/,
                          int64_t /*query_id*/,
                          const CefString &request,
                          bool /*persistent*/,
                          CefRefPtr<Callback> callback)
  {
    try
    {
      const auto req = util::ParseJsonOrThrow(request.ToString());
      const auto method = req.value("method", "");
      const auto params = req.value("params", nlohmann::json::object());

      using Clock = std::chrono::steady_clock;

      // permanent storage for deleted panes/tabs
      static std::unordered_set<std::string> g_deleted_panes;
      static std::unordered_set<std::string> g_deleted_tabs;

      // temporary storage for recently detached panes
      static std::unordered_map<std::string, Clock::time_point> g_detach_block_until;

      auto Now = []() { return Clock::now(); };

      auto CleanupDetachBlocks = [&](Clock::time_point now) {
        for (auto it = g_detach_block_until.begin(); it != g_detach_block_until.end();) {
          if (it->second <= now) it = g_detach_block_until.erase(it);
          else ++it;
        }
        };

      auto IsDetachBlocked = [&](const std::string& pane_id) -> bool {
        auto it = g_detach_block_until.find(pane_id);
        return it != g_detach_block_until.end() && it->second > Now();
        };

      CleanupDetachBlocks(Now());


      static std::atomic<uint64_t> g_ipc_seq{ 0 };
      const uint64_t ipc_seq = ++g_ipc_seq;

      auto GetStrParam = [&](const char* key) -> std::string {
        auto it = params.find(key);
        if (it != params.end() && it->is_string()) {
          return it->get<std::string>();
        }
        return "";
        };

      const std::string pane_id = GetStrParam("pane_id");
      const std::string tab_id = GetStrParam("tab_id");

      if (method == "live.attach" || method == "live.detach" || method == "live.setBounds" ||
        method == "live.navigate" || method == "desktop.deletePane" || method == "desktop.focusPane" ||
        method == "desktop.deleteTab") {
        spdlog::info("ipc#{} method={} pane_id={} tab_id={}", ipc_seq, method, pane_id, tab_id);
      }


      if (method == "ping")
      {
        nlohmann::json resp{{"ok", true},
                            {"version", util::GetAppVersion()},
                            {"method", method}};
        callback->Success(resp.dump());
        return true;
      }

      if (method == "app.getBuildInfo")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto exe_dir = std::filesystem::path(util::GetExeDir());
        const auto version_value = ReadVersionString(exe_dir);
        std::error_code version_ec;
        const bool portable_marker =
            std::filesystem::exists(exe_dir / "VERSION", version_ec) && !version_ec;
        const auto ui_resolution = util::GetUiRootResolution();
        const auto templates_resolution = util::GetTemplatesDirResolution();
        const bool portable_leakage =
            portable_marker && ui_resolution.priority == util::UiRootPriority::kP4;
        const std::string appdata_root = PathToUtf8(std::filesystem::path(util::GetAppDataRoot()));
        const std::string ui_root = PathToUtf8(ui_resolution.path);
        const std::string templates_dir = PathToUtf8(templates_resolution.path);
        const std::string version_label =
            version_value.empty() ? util::GetAppVersion() : version_value;

        auto future = worker->Post([appdata_root, ui_root, templates_dir, portable_leakage,
                                    version_label](store::StoreApi &api)
                                   {
        int schema_version = 0;
        std::string err;
        if (!api.GetSchemaVersion(&schema_version, &err)) {
          return ErrorResponse(500, err.empty() ? "GetSchemaVersion failed" : err);
        }

        std::vector<store::SchemaVersionRow> migrations;
        if (!api.ListSchemaVersions(&migrations, &err)) {
          return ErrorResponse(500, err.empty() ? "ListSchemaVersions failed" : err);
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["version"] = version_label;
        resp["app_version"] = util::GetAppVersion();
        resp["commit"] = util::GetGitCommitShort();
        resp["build_timestamp_utc"] = util::GetBuildTimestampUtc();
        resp["build_config"] = util::GetBuildConfig();
        resp["cef_version"] = util::GetCefVersion();
        resp["db_schema_version"] = schema_version;
        resp["appdata_root"] = appdata_root;
        resp["ui_root"] = ui_root;
        resp["templates_dir"] = templates_dir;
        resp["portable_ui_leakage"] = portable_leakage;
        resp["migrations_applied"] = nlohmann::json::array();
        for (const auto& row : migrations) {
          resp["migrations_applied"].push_back(
              nlohmann::json{{"version", row.version}, {"applied_at_ms", row.applied_at_ms}});
        }
        resp["paths"] = nlohmann::json{
            {"workspace_root", util::GetWorkspaceRootPath().string()},
            {"workspace_db", util::GetWorkspaceDbPath().string()},
            {"logs_dir", util::GetLogsDirPath().string()},
        };
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "app.getUiSettings")
      {
        bool settings_migrated = false;
        auto settings = LoadUiSettings(&settings_migrated);
        if (settings_migrated)
        {
          std::string ignored;
          WriteUiSettings(settings, &ignored);
        }
        auto share_defaults = settings.value("share_defaults", nlohmann::json::object());
        if (!share_defaults.is_object())
        {
          share_defaults = nlohmann::json::object();
        }
        nlohmann::json share_defaults_out;
        share_defaults_out["include_urls"] = share_defaults.value("include_urls", false);
        share_defaults_out["include_scroll"] = share_defaults.value("include_scroll", false);
        share_defaults_out["include_screenshot"] =
          share_defaults.value("include_screenshot", false);
        share_defaults_out["include_mhtml"] = share_defaults.value("include_mhtml", false);

        // Render settings (stored preference)
        std::string render_backend = NormalizeRenderBackend(
          settings.value("render_backend", std::string("auto")));
        if (!IsValidRenderBackend(render_backend))
        {
          render_backend = "auto";
        }
        const bool render_auto_fallback =
          settings.value("render_auto_fallback", true);

        // Runtime introspection (what is actually active this run)
        const std::string render_effective = GetEffectiveRenderBackendFromCommandLine();
        const bool dx12_present = Dx12RuntimePresent();
        const std::string render_recommended = GetRecommendedRenderBackend();

        nlohmann::json resp;
        resp["ok"] = true;
        resp["developer_mode"] = settings.value("developer_mode", false);
        resp["offline_cache_max_mhtml_mb"] =
          settings.value("offline_cache_max_mhtml_mb", 50);
        resp["share_defaults"] = share_defaults_out;
        resp["share_sensitive_prompt_ack"] =
          settings.value("share_sensitive_prompt_ack", false);
        resp["dev_ui_forced"] = util::IsDevUiForced();

        // New fields
        resp["render_backend"] = render_backend;
        resp["render_auto_fallback"] = render_auto_fallback;
        resp["render_effective"] = render_effective;
        resp["render_dx12_present"] = dx12_present;
        resp["render_recommended"] = render_recommended;
        resp["search_engine_url_template"] =
          settings.value("search_engine_url_template",
                         std::string("https://www.bing.com/search?q={query}"));
        resp["max_query_chars"] = settings.value("max_query_chars", 512);
        resp["link_open_mode"] = settings.value("link_open_mode", std::string("child"));
        resp["settings_schema_version"] =
            settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion);
        resp["locale"] = settings.value("locale", std::string(integrations::kDefaultLocale));
        resp["supported_locales"] = integrations::SupportedLocalesJson();
        resp["dock_mru"] = nlohmann::json::array();
        if (settings.contains("dock_mru") && settings.at("dock_mru").is_array())
        {
          for (const auto &entry : settings.at("dock_mru"))
          {
            if (entry.is_string())
            {
              resp["dock_mru"].push_back(entry.get<std::string>());
            }
          }
        }
        resp["storage_governance"] = BuildStorageGovernanceJson(settings);
        resp["storage_usage"] = BuildStorageUsageJson(util::GetAppDataDir());

        callback->Success(resp.dump());
        return true;
      }


      if (method == "app.setUiSettings")
      {
        const bool has_dev_mode = params.contains("developer_mode");
        const bool has_cache_cap = params.contains("offline_cache_max_mhtml_mb");
        const bool has_share_defaults = params.contains("share_defaults");
        const bool has_share_ack = params.contains("share_sensitive_prompt_ack");

        // New: render settings
        const bool has_render_backend = params.contains("render_backend");
        const bool has_render_auto_fallback = params.contains("render_auto_fallback");
        const bool has_search_engine_template = params.contains("search_engine_url_template");
        const bool has_max_query_chars = params.contains("max_query_chars");
        const bool has_link_open_mode = params.contains("link_open_mode");
        const bool has_locale = params.contains("locale");
        const bool has_dock_mru = params.contains("dock_mru");
        const bool has_storage_governance = params.contains("storage_governance");

        if (!has_dev_mode && !has_cache_cap && !has_share_defaults && !has_share_ack &&
          !has_render_backend && !has_render_auto_fallback &&
          !has_search_engine_template && !has_max_query_chars &&
          !has_link_open_mode && !has_locale && !has_dock_mru &&
          !has_storage_governance)
        {
          callback->Failure(400, "app.setUiSettings: no settings provided");
          return true;
        }

        auto settings = LoadUiSettings();

        if (has_dev_mode)
        {
          const bool developer_mode = params.value("developer_mode", false);
          settings["developer_mode"] = developer_mode;
        }

        if (has_cache_cap)
        {
          const int cap_mb = params.value("offline_cache_max_mhtml_mb", 50);
          settings["offline_cache_max_mhtml_mb"] = std::max(1, cap_mb);
        }

        if (has_share_defaults)
        {
          if (!params.at("share_defaults").is_object())
          {
            callback->Failure(400, "app.setUiSettings: share_defaults must be object");
            return true;
          }
          const auto& defaults = params.at("share_defaults");
          nlohmann::json stored;
          stored["include_urls"] = defaults.value("include_urls", false);
          stored["include_scroll"] = defaults.value("include_scroll", false);
          stored["include_screenshot"] = defaults.value("include_screenshot", false);
          stored["include_mhtml"] = defaults.value("include_mhtml", false);
          settings["share_defaults"] = stored;
        }

        if (has_share_ack)
        {
          const bool ack = params.value("share_sensitive_prompt_ack", false);
          settings["share_sensitive_prompt_ack"] = ack;
        }

        if (has_render_backend)
        {
          std::string backend = NormalizeRenderBackend(
            params.value("render_backend", std::string("auto")));
          if (!IsValidRenderBackend(backend))
          {
            callback->Failure(400, "app.setUiSettings: render_backend invalid");
            return true;
          }
          settings["render_backend"] = backend;
        }

        if (has_render_auto_fallback)
        {
          const bool enabled = params.value("render_auto_fallback", true);
          settings["render_auto_fallback"] = enabled;
        }

        if (has_search_engine_template)
        {
          if (!params.at("search_engine_url_template").is_string())
          {
            callback->Failure(400, "app.setUiSettings: search_engine_url_template must be string");
            return true;
          }
          settings["search_engine_url_template"] =
            params.at("search_engine_url_template").get<std::string>();
        }

        if (has_max_query_chars)
        {
          if (!params.at("max_query_chars").is_number_integer())
          {
            callback->Failure(400, "app.setUiSettings: max_query_chars must be integer");
            return true;
          }
          const int cap = params.at("max_query_chars").get<int>();
          settings["max_query_chars"] = std::clamp(cap, 64, 4096);
        }

        if (has_link_open_mode)
        {
          if (!params.at("link_open_mode").is_string())
          {
            callback->Failure(400, "app.setUiSettings: link_open_mode must be string");
            return true;
          }
          const auto mode = params.at("link_open_mode").get<std::string>();
          if (mode != "child" && mode != "here")
          {
            callback->Failure(400, "app.setUiSettings: link_open_mode invalid");
            return true;
          }
          settings["link_open_mode"] = mode;
        }

        if (has_locale)
        {
          if (!params.at("locale").is_string())
          {
            callback->Failure(400, "app.setUiSettings: locale must be string");
            return true;
          }
          settings["locale"] =
              integrations::NormalizeLocale(params.at("locale").get<std::string>());
        }

        if (has_dock_mru)
        {
          if (!params.at("dock_mru").is_array())
          {
            callback->Failure(400, "app.setUiSettings: dock_mru must be array");
            return true;
          }
          nlohmann::json stored = nlohmann::json::array();
          for (const auto &entry : params.at("dock_mru"))
          {
            if (entry.is_string())
            {
              stored.push_back(entry.get<std::string>());
            }
          }
          settings["dock_mru"] = stored;
        }

        if (has_storage_governance)
        {
          if (!params.at("storage_governance").is_object())
          {
            callback->Failure(400, "app.setUiSettings: storage_governance must be object");
            return true;
          }
          auto storage = params.at("storage_governance");
          std::string hierarchy_err;
          if (storage.contains("scopes") &&
              !integrations::ValidateStorageQuotaHierarchy(storage.at("scopes"), &hierarchy_err))
          {
            callback->Failure(400, hierarchy_err.empty()
                                       ? "app.setUiSettings: invalid storage scopes"
                                       : hierarchy_err.c_str());
            return true;
          }
          settings["storage_governance"] = storage;
          settings["storage_governance"] = BuildStorageGovernanceJson(settings);
        }

        bool normalized_changed = false;
        std::string err;
        if (!integrations::NormalizeUiSettings(&settings, &normalized_changed, &err))
        {
          callback->Failure(500, err.empty() ? "failed to normalize ui settings" : err.c_str());
          return true;
        }
        if (!WriteUiSettings(settings, &err))
        {
          callback->Failure(500, err.empty() ? "failed to write ui settings" : err);
          return true;
        }

        nlohmann::json resp;
        resp["ok"] = true;

        if (has_dev_mode)
        {
          resp["developer_mode"] = settings.value("developer_mode", false);
        }
        if (has_cache_cap)
        {
          resp["offline_cache_max_mhtml_mb"] =
            settings.value("offline_cache_max_mhtml_mb", 50);
        }
        if (has_share_defaults)
        {
          resp["share_defaults"] = settings.value("share_defaults", nlohmann::json::object());
        }
        if (has_share_ack)
        {
          resp["share_sensitive_prompt_ack"] =
            settings.value("share_sensitive_prompt_ack", false);
        }
        if (has_locale || normalized_changed)
        {
          resp["locale"] = settings.value("locale", std::string(integrations::kDefaultLocale));
          resp["settings_schema_version"] =
              settings.value("settings_schema_version", integrations::kUiSettingsSchemaVersion);
        }

        if (has_render_backend)
        {
          resp["render_backend"] = settings.value("render_backend", "auto");
        }
        if (has_render_auto_fallback)
        {
          resp["render_auto_fallback"] = settings.value("render_auto_fallback", true);
        }
        if (has_search_engine_template)
        {
          resp["search_engine_url_template"] =
            settings.value("search_engine_url_template", "");
        }
        if (has_max_query_chars)
        {
          resp["max_query_chars"] = settings.value("max_query_chars", 512);
        }
        if (has_link_open_mode)
        {
          resp["link_open_mode"] = settings.value("link_open_mode", "child");
        }
        if (has_dock_mru)
        {
          resp["dock_mru"] = settings.value("dock_mru", nlohmann::json::array());
        }
        if (has_storage_governance)
        {
          resp["storage_governance"] = BuildStorageGovernanceJson(settings);
        }

        callback->Success(resp.dump());
        return true;
      }

      if (method == "plugin.list")
      {
        std::vector<integrations::PluginManifest> manifests;
        std::string load_err;
        if (!integrations::LoadPluginManifests(&manifests, &load_err))
        {
          callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
          return true;
        }
        auto settings = LoadUiSettings();
        bool settings_changed = false;
        nlohmann::json resp;
        resp["ok"] = true;
        resp["plugins"] = nlohmann::json::array();
        for (const auto& manifest : manifests)
        {
          auto row = integrations::PluginManifestToJson(manifest);
          row["settings"] = EnsurePluginSettingsValues(&settings, manifest, &settings_changed);
          resp["plugins"].push_back(std::move(row));
        }
        if (settings_changed)
        {
          std::string write_err;
          if (!WriteUiSettings(settings, &write_err))
          {
            callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                     : write_err.c_str());
            return true;
          }
        }
        if (!load_err.empty())
        {
          resp["warning"] = load_err;
        }
        callback->Success(resp.dump());
        return true;
      }

      if (method == "plugin.getSettings")
      {
        const auto plugin_id = params.value("plugin_id", "");
        if (plugin_id.empty())
        {
          callback->Failure(400, "plugin.getSettings: missing plugin_id");
          return true;
        }

        std::vector<integrations::PluginManifest> manifests;
        std::string load_err;
        if (!integrations::LoadPluginManifests(&manifests, &load_err))
        {
          callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
          return true;
        }
        const auto plugin = FindPluginManifest(manifests, plugin_id);
        if (!plugin)
        {
          callback->Failure(404, "plugin not found");
          return true;
        }
        auto settings = LoadUiSettings();
        bool settings_changed = false;
        const auto values = EnsurePluginSettingsValues(&settings, *plugin, &settings_changed);
        if (settings_changed)
        {
          std::string write_err;
          if (!WriteUiSettings(settings, &write_err))
          {
            callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                     : write_err.c_str());
            return true;
          }
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["plugin_id"] = plugin->plugin_id;
        resp["schema_version"] = plugin->settings_schema.version;
        resp["values"] = values;
        callback->Success(resp.dump());
        return true;
      }

      if (method == "plugin.setSettings")
      {
        const auto plugin_id = params.value("plugin_id", "");
        if (plugin_id.empty())
        {
          callback->Failure(400, "plugin.setSettings: missing plugin_id");
          return true;
        }
        if (!params.contains("values") || !params.at("values").is_object())
        {
          callback->Failure(400, "plugin.setSettings: values must be object");
          return true;
        }

        std::vector<integrations::PluginManifest> manifests;
        std::string load_err;
        if (!integrations::LoadPluginManifests(&manifests, &load_err))
        {
          callback->Failure(500, load_err.empty() ? "failed to load plugins" : load_err.c_str());
          return true;
        }
        const auto plugin = FindPluginManifest(manifests, plugin_id);
        if (!plugin)
        {
          callback->Failure(404, "plugin not found");
          return true;
        }

        auto settings = LoadUiSettings();
        auto merged = EnsurePluginSettingsValues(&settings, *plugin, nullptr);
        const auto& updates = params.at("values");
        for (auto it = updates.begin(); it != updates.end(); ++it)
        {
          const auto schema_it = plugin->settings_schema.properties.find(it.key());
          if (schema_it == plugin->settings_schema.properties.end())
          {
            callback->Failure(400, ("plugin.setSettings: unknown key " + it.key()).c_str());
            return true;
          }
          if (!integrations::ValidatePluginSettingValue(schema_it->second, it.value()))
          {
            callback->Failure(
                400, ("plugin.setSettings: invalid value type for " + it.key()).c_str());
            return true;
          }
          merged[it.key()] = it.value();
        }
        merged = integrations::NormalizePluginSettings(*plugin, merged);

        settings["plugin_settings"][plugin->plugin_id] = nlohmann::json{
            {"schema_version", plugin->settings_schema.version},
            {"values", merged},
        };
        std::string write_err;
        if (!WriteUiSettings(settings, &write_err))
        {
          callback->Failure(500, write_err.empty() ? "failed to persist plugin settings"
                                                   : write_err.c_str());
          return true;
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["plugin_id"] = plugin->plugin_id;
        resp["schema_version"] = plugin->settings_schema.version;
        resp["values"] = merged;
        callback->Success(resp.dump());
        return true;
      }

      if (method == "storage.getGovernance")
      {
        const auto settings = LoadUiSettings();
        const auto cfg = integrations::ParseStorageQuotaConfig(settings);
        const auto appdata_dir = util::GetAppDataDir();
        const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

        nlohmann::json resp;
        resp["ok"] = true;
        resp["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
        resp["usage"] = BuildStorageUsageJson(appdata_dir);
        resp["over_quota"] = plan.over_quota;
        resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
        resp["degraded_mode"] = cfg.degraded_mode;
        resp["candidates"] = nlohmann::json::array();
        for (const auto &candidate : plan.candidates)
        {
          resp["candidates"].push_back(nlohmann::json{
              {"category", candidate.category},
              {"path", candidate.path.string()},
              {"bytes", static_cast<int64_t>(candidate.bytes)},
          });
        }
        callback->Success(resp.dump());
        return true;
      }

      if (method == "storage.runGc")
      {
        const bool approve = params.value("approve", false);
        const bool ignore = params.value("ignore", false);
        auto settings = LoadUiSettings();
        auto cfg = integrations::ParseStorageQuotaConfig(settings);
        const auto appdata_dir = util::GetAppDataDir();
        const auto plan = integrations::BuildStorageGcPlan(appdata_dir, cfg);

        nlohmann::json resp;
        resp["ok"] = true;
        resp["over_quota"] = plan.over_quota;
        resp["bytes_to_free"] = static_cast<int64_t>(plan.bytes_to_free);
        resp["applied"] = false;
        resp["ignored"] = false;

        if (ignore)
        {
          cfg.degraded_mode = true;
          settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
          std::string write_err;
          if (!WriteUiSettings(settings, &write_err))
          {
            callback->Failure(500, write_err.empty() ? "failed to persist storage settings"
                                                     : write_err.c_str());
            return true;
          }
          resp["ignored"] = true;
          resp["degraded_mode"] = true;
          callback->Success(resp.dump());
          return true;
        }

        if (approve && plan.over_quota)
        {
          size_t deleted_entries = 0;
          uint64_t freed_bytes = 0;
          std::string gc_err;
          const bool prefer_recycle_bin =
#ifdef _WIN32
              true;
#else
              false;
#endif
          if (!integrations::ApplyStorageGcPlan(plan, prefer_recycle_bin,
                                                &deleted_entries, &freed_bytes, &gc_err))
          {
            callback->Failure(500, gc_err.empty() ? "gc failed" : gc_err.c_str());
            return true;
          }
          resp["applied"] = true;
          resp["deleted_entries"] = static_cast<int64_t>(deleted_entries);
          resp["freed_bytes"] = static_cast<int64_t>(freed_bytes);
        }

        const auto usage_after = integrations::ComputeStorageUsage(appdata_dir);
        const bool still_over = usage_after.total_bytes > cfg.global_limit_bytes;
        if (still_over)
        {
          cfg.degraded_mode = true;
        }
        settings["storage_governance"] = integrations::SerializeStorageQuotaConfig(cfg);
        std::string write_err;
        if (!WriteUiSettings(settings, &write_err))
        {
          callback->Failure(500, write_err.empty() ? "failed to persist storage settings"
                                                   : write_err.c_str());
          return true;
        }
        resp["degraded_mode"] = cfg.degraded_mode;
        resp["usage"] = BuildStorageUsageJson(appdata_dir);
        callback->Success(resp.dump());
        return true;
      }


      if (method == "app.requestExit")
      {
        if (main_window_)
        {
          main_window_->RequestClose();
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "diagnostics.exportSupportBundle")
      {
        integrations::SupportBundleParams opts;
        const auto out_dir = params.value("out_dir", "");
        if (!out_dir.empty())
        {
          opts.out_dir = util::Utf8ToPath(out_dir);
        }
        opts.include_db = params.value("include_db", false);
        opts.include_actions_tail = params.value("include_actions_tail", true);
        opts.include_full_actions = params.value("include_full_actions", false);
        opts.include_snapshots = params.value("include_snapshots", false);
        opts.redact_urls = params.value("redact_urls", true);
        opts.actions_tail_lines = params.value("actions_tail_lines", 2000);
        if (opts.actions_tail_lines <= 0)
        {
          opts.actions_tail_lines = 2000;
        }

        auto future = std::async(std::launch::async, [opts]()
                                 {
        auto result = integrations::ExportSupportBundle(opts);
        if (!result.ok) {
          return ErrorResponse(500, result.error.empty() ? "export failed" : result.error);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["path"] = result.bundle_path.string();
        resp["dir"] = result.bundle_dir.string();
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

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
        StartAsyncResponse(callback, std::move(future));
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
        main_window_->StopStoreWorker();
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
        opts.workspace_conflict_policy =
            params.value("workspace_conflict_policy", "copy");
        const auto requested_env_policy = params.value("env_conflict_policy", "copy");
        opts.env_conflict_policy = "copy";
        if (requested_env_policy == "overwrite")
        {
          spdlog::warn("share.importTemplate: env overwrite policy requested but v1 forces copy");
        }
        std::thread([callback, opts, main_window = main_window_]() mutable
                    {
        auto result = integrations::ImportTemplateSafe(opts);
        PostToUi([callback, main_window, result = std::move(result)]() mutable {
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
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "openUrl")
      {
        const auto url = params.value("url", "");
        if (url.empty())
        {
          callback->Failure(400, "openUrl: missing params.url");
          return true;
        }
        main_window_->LoadUrlInWebPanel(url);
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.getState")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.getState: live manager unavailable");
          return true;
        }
        nlohmann::json resp;
        resp["ok"] = true;
        const auto pane_id = params.value("pane_id", "");
        if (!pane_id.empty())
        {
          const auto state = main_window_->live_manager()->GetState(pane_id);
          if (!state)
          {
            callback->Failure(404, "live.getState: pane not attached");
            return true;
          }
          resp["state"] = LivePaneStateToJson(*state);
        }
        else
        {
          resp["states"] = nlohmann::json::array();
          const auto states = main_window_->live_manager()->GetStates();
          for (const auto &state : states)
          {
            resp["states"].push_back(LivePaneStateToJson(state));
          }
        }
        callback->Success(resp.dump());
        return true;
      }

      if (method == "live.attach")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.attach: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        const auto tab_id = params.value("tab_id", "");
        CefRect bounds;
        std::string err;
        if (!ParseLiveBounds(params, &bounds, &err))
        {
          callback->Failure(400, std::string("live.attach: ") + err);
          return true;
        }
        if (!pane_id.empty() && g_deleted_panes.count(pane_id)) {
          callback->Failure(410, "live.attach blocked: pane deleted");
          return true;
        }
        if (!tab_id.empty() && g_deleted_tabs.count(tab_id)) {
          callback->Failure(410, "live.attach blocked: tab deleted");
          return true;
        }
        if (!pane_id.empty() && IsDetachBlocked(pane_id)) {
          callback->Failure(409, "live.attach blocked: recently detached");
          return true;
        }

        if (!main_window_->live_manager()->Attach(pane_id, tab_id, bounds, &err))
        {
          callback->Failure(500, err.empty() ? "live.attach failed" : err);
          return true;
        }
        nlohmann::json resp;
        resp["ok"] = true;
        const auto state = main_window_->live_manager()->GetState(pane_id);
        if (state)
        {
          resp["state"] = LivePaneStateToJson(*state);
        }
        callback->Success(resp.dump());
        spdlog::info("ipc#{} SOURCE live.attach pane_id={} tab_id={}", ipc_seq, pane_id, tab_id);
        return true;
      }

      if (method == "live.setBounds")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.setBounds: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.setBounds: missing pane_id");
          return true;
        }
        CefRect bounds;
        std::string err;
        if (!ParseLiveBounds(params, &bounds, &err))
        {
          callback->Failure(400, std::string("live.setBounds: ") + err);
          return true;
        }
        const bool visible = params.value("visible", true);
        if (!main_window_->live_manager()->SetBounds(pane_id, bounds, visible, &err))
        {
          callback->Failure(500, err.empty() ? "live.setBounds failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.detach")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.detach: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.detach: missing pane_id");
          return true;
        }
        std::string err;
        // 2 秒内禁止立即复活（避免 detach 后 UI 又马上 attach）
        if (!pane_id.empty()) {
          g_detach_block_until[pane_id] = Now() + std::chrono::seconds(2);
        }

        if (!main_window_->live_manager()->Detach(pane_id, &err))
        {
          callback->Failure(500, err.empty() ? "live.detach failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        spdlog::info("ipc#{} SOURCE live.detach pane_id={}", ipc_seq, pane_id);
        return true;
      }

      if (method == "live.navigate")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.navigate: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.navigate: missing pane_id");
          return true;
        }
        const auto url = params.value("url", "");
        if (url.empty())
        {
          callback->Failure(400, "live.navigate: missing url");
          return true;
        }
        std::string err;
        if (!main_window_->live_manager()->Navigate(pane_id, url, &err))
        {
          callback->Failure(500, err.empty() ? "live.navigate failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.back")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.back: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.back: missing pane_id");
          return true;
        }
        std::string err;
        if (!main_window_->live_manager()->Back(pane_id, &err))
        {
          callback->Failure(500, err.empty() ? "live.back failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.forward")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.forward: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.forward: missing pane_id");
          return true;
        }
        std::string err;
        if (!main_window_->live_manager()->Forward(pane_id, &err))
        {
          callback->Failure(500, err.empty() ? "live.forward failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.reload")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.reload: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.reload: missing pane_id");
          return true;
        }
        std::string err;
        if (!main_window_->live_manager()->Reload(pane_id, &err))
        {
          callback->Failure(500, err.empty() ? "live.reload failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.stop")
      {
        if (!main_window_->live_manager())
        {
          callback->Failure(500, "live.stop: live manager unavailable");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.stop: missing pane_id");
          return true;
        }
        std::string err;
        if (!main_window_->live_manager()->Stop(pane_id, &err))
        {
          callback->Failure(500, err.empty() ? "live.stop failed" : err);
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "live.restoreScroll")
      {
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "live.restoreScroll: missing pane_id");
          return true;
        }
        const auto devtools = GetLiveDevTools(main_window_, pane_id);
        const auto state = main_window_->live_manager()
                               ? main_window_->live_manager()->GetState(pane_id)
                               : std::nullopt;
        if (!devtools || !state || !state->attached)
        {
          callback->Failure(409, "live.restoreScroll: live pane unavailable");
          return true;
        }
        const bool has_scroll_y =
            params.contains("scroll_y") && params.at("scroll_y").is_number();
        const bool has_ratio =
            params.contains("scroll_ratio") && params.at("scroll_ratio").is_number();
        if (!has_scroll_y && !has_ratio)
        {
          callback->Failure(400, "live.restoreScroll: missing scroll_y or scroll_ratio");
          return true;
        }
        const double scroll_y = params.value("scroll_y", 0.0);
        const double scroll_ratio = params.value("scroll_ratio", 0.0);
        const int timeout_ms = params.value("timeout_ms", 3000);

        nlohmann::json p;
        if (has_scroll_y)
        {
          p["expression"] =
              "(() => { const y=" + std::to_string(scroll_y) +
              "; window.scrollTo(0, y); return {y: window.scrollY, h: document.documentElement.scrollHeight, vh: window.innerHeight}; })()";
        }
        else
        {
          p["expression"] =
              "(() => { const ratio=" + std::to_string(scroll_ratio) +
              "; const h=document.documentElement.scrollHeight; const vh=window.innerHeight || 1; const y=Math.max(0, (h - vh) * ratio); window.scrollTo(0, y); return {y, h, vh}; })()";
        }
        p["returnByValue"] = true;
        p["awaitPromise"] = true;

        auto done = std::make_shared<bool>(false);
        PostDelayedToUi(timeout_ms, [callback, done]()
                        {
          if (*done) {
            return;
          }
          *done = true;
          callback->Failure(504, "live.restoreScroll timed out"); });

        devtools->Execute(
            "Runtime.evaluate", p,
            [callback, done](bool ok, const nlohmann::json &, const std::string &error)
            {
              if (*done)
              {
                return;
              }
              *done = true;
              if (!ok)
              {
                callback->Failure(500, error.empty() ? "scroll restore failed" : error.c_str());
                return;
              }
              callback->Success(nlohmann::json({{"ok", true}, {"scrolled", true}}).dump());
            });
        return true;
      }

      if (method == "offline.cacheNow")
      {
        if (IsStorageDegradedMode(LoadUiSettings()))
        {
          callback->Failure(409, "offline.cacheNow blocked: storage governance degraded mode");
          return true;
        }
        auto manager = main_window_->offline_cache_manager();
        if (!manager)
        {
          callback->Failure(409, "offline.cacheNow: manager unavailable");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        const auto tab_id = params.value("tab_id", "");
        auto pane_id = params.value("pane_id", "");
        if (workspace_id.empty() || tab_id.empty())
        {
          callback->Failure(400, "offline.cacheNow: missing workspace_id/tab_id");
          return true;
        }
        if (pane_id.empty())
        {
          pane_id = SelectLivePaneId(main_window_, params);
        }
        if (pane_id.empty())
        {
          callback->Failure(409, "offline.cacheNow: pane_id unavailable");
          return true;
        }
        aw::app::OfflineCacheRequest req;
        req.workspace_id = workspace_id;
        req.tab_id = tab_id;
        req.pane_id = pane_id;
        req.url = params.value("url", "");
        req.reason = params.value("reason", "manual");
        req.capture_scroll = params.value("capture_scroll", true);
        req.capture_mhtml = params.value("capture_mhtml", true);
        req.capture_screenshot = params.value("capture_screenshot", true);
        req.max_mhtml_mb = params.value("max_mhtml_mb", 50);
        const auto op_id = manager->Enqueue(req);
        callback->Success(nlohmann::json({{"ok", true}, {"op_id", op_id}}).dump());
        return true;
      }

      if (method == "offline.cancel")
      {
        auto manager = main_window_->offline_cache_manager();
        if (!manager)
        {
          callback->Failure(409, "offline.cancel: manager unavailable");
          return true;
        }
        const auto op_id = params.value("op_id", "");
        if (op_id.empty())
        {
          callback->Failure(400, "offline.cancel: missing op_id");
          return true;
        }
        const bool canceled = manager->Cancel(op_id);
        callback->Success(nlohmann::json({{"ok", true}, {"canceled", canceled}}).dump());
        return true;
      }

      if (method == "shell.pickFolder")
      {
        const auto title = params.value("title", "Select Folder");
        std::wstring title_w = util::Utf8ToPath(title).wstring();
        BROWSEINFOW bi{};
        bi.lpszTitle = title_w.c_str();
        bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
        PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
        if (!pidl)
        {
          callback->Success(nlohmann::json({{"ok", true}, {"canceled", true}}).dump());
          return true;
        }
        wchar_t path_buf[MAX_PATH] = {};
        if (!SHGetPathFromIDListW(pidl, path_buf))
        {
          CoTaskMemFree(pidl);
          callback->Failure(500, "shell.pickFolder failed");
          return true;
        }
        CoTaskMemFree(pidl);
        const std::filesystem::path out_path(path_buf);
        callback->Success(nlohmann::json({{"ok", true},
                                          {"path", PathToUtf8(out_path)}})
                              .dump());
        return true;
      }

      if (method == "shell.pickFile")
      {
        const auto title = params.value("title", "Select File");
        const auto filter_name = params.value("filter_name", "");
        const auto filter_pattern = params.value("filter_pattern", "");
        const std::wstring title_w = util::Utf8ToPath(title).wstring();
        std::wstring filter;
        if (!filter_name.empty() && !filter_pattern.empty())
        {
          const auto name_w = util::Utf8ToPath(filter_name).wstring();
          const auto pattern_w = util::Utf8ToPath(filter_pattern).wstring();
          filter.append(name_w);
          filter.push_back(L'\0');
          filter.append(pattern_w);
          filter.push_back(L'\0');
        }
        filter.append(L"All Files");
        filter.push_back(L'\0');
        filter.append(L"*.*");
        filter.push_back(L'\0');

        wchar_t path_buf[MAX_PATH] = {};
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = nullptr;
        ofn.lpstrFile = path_buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrTitle = title_w.c_str();
        ofn.lpstrFilter = filter.c_str();
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER |
                    OFN_NOCHANGEDIR;

        if (!GetOpenFileNameW(&ofn))
        {
          const DWORD err = CommDlgExtendedError();
          if (err == 0)
          {
            callback->Success(nlohmann::json({{"ok", true}, {"canceled", true}}).dump());
            return true;
          }
          callback->Failure(500, "shell.pickFile failed");
          return true;
        }
        const std::filesystem::path out_path(path_buf);
        callback->Success(nlohmann::json({{"ok", true},
                                          {"path", PathToUtf8(out_path)}})
                              .dump());
        return true;
      }

      if (method == "shell.openFolder")
      {
        const auto path = params.value("path", "");
        if (path.empty())
        {
          callback->Failure(400, "shell.openFolder: missing path");
          return true;
        }
        const auto target = util::Utf8ToPath(path);
        const auto result = ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr,
                                          SW_SHOWNORMAL);
        if (reinterpret_cast<intptr_t>(result) <= 32)
        {
          callback->Failure(500, "shell.openFolder failed");
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "filesystem.openPath")
      {
        const auto path = params.value("path", "");
        if (path.empty())
        {
          callback->Failure(400, "filesystem.openPath: missing path");
          return true;
        }
        const auto target = util::Utf8ToPath(path);
        const auto result = ShellExecuteW(nullptr, L"open", target.c_str(), nullptr, nullptr,
                                          SW_SHOWNORMAL);
        if (reinterpret_cast<intptr_t>(result) <= 32)
        {
          callback->Failure(500, "filesystem.openPath failed");
          return true;
        }
        callback->Success(nlohmann::json({{"ok", true}}).dump());
        return true;
      }

      if (method == "getSnapshot" || method == "listInteractables")
      {
        const auto pane_id = SelectLivePaneId(main_window_, params);
        const auto web = GetLiveBrowser(main_window_, pane_id);
        const auto devtools = GetLiveDevTools(main_window_, pane_id);
        if (!web || !devtools)
        {
          callback->Failure(409, "web browser not ready");
          return true;
        }

        const std::string current_url = web->GetMainFrame()->GetURL().ToString();
        std::string title;
        if (main_window_->live_manager())
        {
          const auto state = main_window_->live_manager()->GetState(pane_id);
          if (state)
          {
            title = state->title;
          }
        }

        devtools->Execute(
            "Accessibility.getFullAXTree", nlohmann::json::object(),
            [callback, method, current_url, title](bool ok, const nlohmann::json &payload,
                                                   const std::string &error)
            {
              if (!ok)
              {
                callback->Failure(500, error.c_str());
                return;
              }

              const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);
              nlohmann::json resp;
              resp["ok"] = true;
              resp["url"] = snapshot.url;
              resp["origin"] = snapshot.origin;
              resp["title"] = snapshot.title;
              resp["ax_tree_hash"] = snapshot.ax_tree_hash;
              if (method == "listInteractables")
              {
                resp["interactables"] = snapshot.interactables;
              }
              else
              {
                resp["snapshot"] = snapshot;
              }
              callback->Success(resp.dump());
            });
        return true;
      }

      if (method == "setSafeModeOverride")
      {
        const bool enabled = params.value("enabled", false);
        main_window_->risk_policy().safe_mode_override = enabled;
        audit::GlobalActionLog().Append(nlohmann::json{
            {"ts", NowIsoUtc()},
            {"level", "audit"},
            {"kind", "safe_mode_override"},
            {"run_id", "ui"},
            {"origin", ""},
            {"url", ""},
            {"adapter_id", ""},
            {"state_id", ""},
            {"payload", {{"enabled", enabled}}}});
        callback->Success(nlohmann::json({{"ok", true}, {"enabled", enabled}}).dump());
        return true;
      }

      if (method == "tailLogs")
      {
        const int max_lines = params.value("max_lines", 200);
        const auto filter = params.value("filter", "");
        const auto log_path = util::GetActionsLogPath();

        std::ifstream in(log_path, std::ios::in | std::ios::binary);
        nlohmann::json items = nlohmann::json::array();
        if (in.is_open())
        {
          std::string line;
          std::vector<std::string> lines;
          while (std::getline(in, line))
          {
            if (!filter.empty() && line.find(filter) == std::string::npos)
            {
              continue;
            }
            lines.push_back(line);
          }
          const int start = std::max(0, static_cast<int>(lines.size()) - max_lines);
          for (int i = start; i < static_cast<int>(lines.size()); i++)
          {
            try
            {
              items.push_back(util::ParseJsonOrThrow(lines[static_cast<size_t>(i)]));
            }
            catch (...)
            {
            }
          }
        }

        callback->Success(nlohmann::json({{"ok", true}, {"items", items}}).dump());
        return true;
      }

      if (method == "desktop.getState")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        std::vector<aw::LivePaneState> live_states;
        if (main_window_->live_manager())
        {
          live_states = main_window_->live_manager()->GetStates();
        }
        auto future = worker->Post([live_states](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::WorkspaceRow> workspaces;
        std::string err;
        if (!api.ListWorkspaces(&workspaces, &err)) {
          return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
        }

        std::string active_workspace_id;
        const auto settings = LoadUiSettings();
        if (settings.contains("last_workspace_id") &&
            settings.at("last_workspace_id").is_string()) {
          active_workspace_id = settings.at("last_workspace_id").get<std::string>();
        }

        auto find_workspace = [&](const std::string& id)
            -> std::optional<aw::store::WorkspaceRow> {
          for (const auto& row : workspaces) {
            if (row.workspace_id == id) {
              return row;
            }
          }
          return std::nullopt;
        };

        std::optional<aw::store::WorkspaceRow> active_workspace;
        if (!active_workspace_id.empty()) {
          active_workspace = find_workspace(active_workspace_id);
          if (!active_workspace) {
            active_workspace_id.clear();
          }
        }
        if (active_workspace_id.empty()) {
          for (const auto& row : workspaces) {
            if (row.is_default) {
              active_workspace = row;
              active_workspace_id = row.workspace_id;
              break;
            }
          }
        }
        if (active_workspace_id.empty() && !workspaces.empty()) {
          active_workspace = workspaces.front();
          active_workspace_id = workspaces.front().workspace_id;
        }

        std::vector<aw::store::TabRow> tabs;
        std::vector<aw::store::PaneRow> panes;
        if (!active_workspace_id.empty()) {
          if (!api.ListTabs(active_workspace_id, &tabs, &err)) {
            return ErrorResponse(500, err.empty() ? "ListTabs failed" : err);
          }
          if (!api.ListPanes(active_workspace_id, &panes, &err)) {
            return ErrorResponse(500, err.empty() ? "ListPanes failed" : err);
          }
        }

        std::string active_tab_id;
        if (active_workspace && active_workspace->ui_prefs_json) {
          try {
            const auto prefs = util::ParseJsonStrict(*active_workspace->ui_prefs_json);
            if (prefs.is_object() && prefs.contains("active_tab_id") &&
                prefs.at("active_tab_id").is_string()) {
              active_tab_id = prefs.at("active_tab_id").get<std::string>();
            }
          } catch (...) {
          }
        }
        if (!active_tab_id.empty()) {
          const auto it = std::find_if(tabs.begin(), tabs.end(),
                                       [&](const aw::store::TabRow& row) {
                                         return row.tab_id == active_tab_id;
                                       });
          if (it == tabs.end()) {
            active_tab_id.clear();
          }
        }
        if (active_tab_id.empty() && !tabs.empty()) {
          active_tab_id = tabs.front().tab_id;
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["workspaces"] = nlohmann::json::array();
        for (const auto& row : workspaces) {
          resp["workspaces"].push_back(WorkspaceRowToJson(row));
        }
        if (active_workspace) {
          resp["workspace"] = WorkspaceRowToJson(*active_workspace);
        } else {
          resp["workspace"] = nullptr;
        }
        if (active_workspace_id.empty()) {
          resp["active_workspace_id"] = nullptr;
        } else {
          resp["active_workspace_id"] = active_workspace_id;
        }
        resp["tabs"] = nlohmann::json::array();
        for (const auto& row : tabs) {
          resp["tabs"].push_back(TabRowToJson(row));
        }
        resp["panes"] = nlohmann::json::array();
        for (const auto& row : panes) {
          resp["panes"].push_back(PaneRowToJson(row));
        }
        if (active_tab_id.empty()) {
          resp["active_tab_id"] = nullptr;
        } else {
          resp["active_tab_id"] = active_tab_id;
        }
        resp["live"] = nlohmann::json::array();
        for (const auto &state : live_states) {
          resp["live"].push_back(LivePaneStateToJson(state));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "vnext.getState" || method == "agent.getState")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const bool is_agent_read = method == "agent.getState";
        const auto requested_workspace_id = params.value("workspace_id", "");
        const bool requested_audit_read = params.value("audit_read", false);
        const bool has_requested_audit_read = params.contains("audit_read");
        auto future = worker->Post([requested_workspace_id, is_agent_read,
                                    requested_audit_read, has_requested_audit_read](aw::store::StoreApi &api)
                                   {
        auto response = BuildVnextStateResponse(api, requested_workspace_id);
        if (!response.ok || !is_agent_read) {
          return response;
        }

        nlohmann::json payload;
        try {
          payload = util::ParseJsonStrict(response.payload);
        } catch (...) {
          return ErrorResponse(500, "agent.getState: invalid internal payload");
        }
        payload["agent_api_version"] = "v1";
        payload["state_scope"] = "full";

        const auto settings = LoadUiSettings();
        const auto config = integrations::ParseAgentAuditConfig(settings);
        const bool should_audit_read = has_requested_audit_read
                                           ? requested_audit_read
                                           : config.audit_state_reads;
        if (should_audit_read) {
          nlohmann::json audit_payload = nlohmann::json::object();
          audit_payload["workspace_id"] =
              payload.contains("workspace_id") ? payload.at("workspace_id")
                                               : nlohmann::json(nullptr);
          const auto node_count =
              payload.contains("nodes") && payload.at("nodes").is_array()
                  ? payload.at("nodes").size()
                  : static_cast<size_t>(0);
          const auto edge_count =
              payload.contains("edges") && payload.at("edges").is_array()
                  ? payload.at("edges").size()
                  : static_cast<size_t>(0);
          audit_payload["node_count"] = node_count;
          audit_payload["edge_count"] = edge_count;
          AppendAgentAudit(settings, "agent.state_read", audit_payload);
        }

        try {
          response.payload = util::DumpCanonical(payload);
        } catch (const std::exception& e) {
          return ErrorResponse(500, e.what());
        }
        return response; });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "vnext.subscribeEvents")
      {
        static std::atomic<uint64_t> g_vnext_sub_seq{0};
        const auto seq = ++g_vnext_sub_seq;
        nlohmann::json resp;
        resp["ok"] = true;
        resp["contract_version"] = "vnext-1";
        resp["subscription_id"] = "vnext_sub_" + std::to_string(seq);
        resp["mode"] = "poll_stub";
        resp["events"] = nlohmann::json::array();
        resp["note"] = "event stream skeleton is active in P1; full stream lands in later phases";
        callback->Success(resp.dump());
        return true;
      }

      if (method == "agent.subscribeEvents")
      {
        static std::atomic<uint64_t> g_agent_sub_seq{0};
        const auto seq = ++g_agent_sub_seq;
        const int64_t cursor = std::max<int64_t>(0, params.value("cursor", 0ll));
        const int limit = params.value("limit", 100);
        const bool has_include_user = params.contains("include_user_events");
        const bool has_include_collab = params.contains("include_collab_events");
        const bool include_user_override = params.value("include_user_events", false);
        const bool include_collab_override = params.value("include_collab_events", false);

        auto future = std::async(std::launch::async, [seq, cursor, limit,
                                                      has_include_user, has_include_collab,
                                                      include_user_override,
                                                      include_collab_override]()
                                 {
          const auto settings = LoadUiSettings();
          const auto config = integrations::ParseAgentAuditConfig(settings);

          integrations::AgentEventReadOptions opts;
          opts.cursor = cursor;
          opts.limit = limit;
          opts.include_agent = true;
          opts.include_user = has_include_user ? include_user_override : config.audit_user_events;
          opts.include_collab = has_include_collab ? include_collab_override
                                                   : config.audit_collab_events;

          std::vector<integrations::AgentAuditEvent> events;
          int64_t next_cursor = cursor;
          std::string err;
          if (!integrations::ReadAuditEvents(config, opts, &events, &next_cursor, &err)) {
            return ErrorResponse(500, err.empty() ? "agent.subscribeEvents failed" : err);
          }

          nlohmann::json resp;
          resp["ok"] = true;
          resp["agent_api_version"] = "v1";
          resp["subscription_id"] = "agent_sub_" + std::to_string(seq);
          resp["mode"] = "poll_jsonl_cursor";
          resp["cursor"] = cursor;
          resp["next_cursor"] = next_cursor;
          resp["events"] = nlohmann::json::array();
          for (const auto& event : events) {
            resp["events"].push_back(nlohmann::json{
                {"seq", event.seq},
                {"entry", event.entry},
            });
          }
          resp["audit_log_path"] = PathToUtf8(config.log_path);
          resp["audit_log_user_managed"] = config.user_managed_path;
          return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "vnext.applyAction" || method == "agent.applyAction")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        if (!params.contains("action") || !params.at("action").is_object())
        {
          callback->Failure(400, "vnext.applyAction: missing action object");
          return true;
        }
        const auto action = params.at("action");
        const bool is_agent_action = method == "agent.applyAction";
        const auto agent_id = params.value("agent_id", std::string("default-agent"));
        auto future = worker->Post([action, is_agent_action, agent_id](aw::store::StoreApi &api)
                                   {
        auto response = ApplyVnextAction(api, action);
        if (is_agent_action) {
          nlohmann::json audit_payload = nlohmann::json::object();
          audit_payload["agent_id"] = agent_id;
          audit_payload["action"] = action;
          audit_payload["ok"] = response.ok;
          if (response.ok) {
            try {
              audit_payload["result"] = util::ParseJsonStrict(response.payload);
            } catch (...) {
              audit_payload["result"] = nlohmann::json::object();
            }
          } else {
            audit_payload["error_code"] = response.error_code;
            audit_payload["error"] = response.error;
          }
          AppendAgentAudit(LoadUiSettings(), "agent.action", audit_payload);
        }
        return response; });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "agent.replayActions")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const int64_t from_cursor = std::max<int64_t>(0, params.value("from_cursor", 0ll));
        const int limit = params.value("limit", 500);
        const auto target_workspace_id = params.value("target_workspace_id", std::string());
        auto future = worker->Post([from_cursor, limit, target_workspace_id](aw::store::StoreApi &api)
                                   {
          const auto settings = LoadUiSettings();
          const auto config = integrations::ParseAgentAuditConfig(settings);

          integrations::AgentEventReadOptions read_opts;
          read_opts.cursor = from_cursor;
          read_opts.limit = limit;
          read_opts.include_agent = true;
          read_opts.include_user = false;
          read_opts.include_collab = false;

          std::vector<integrations::AgentAuditEvent> events;
          int64_t next_cursor = from_cursor;
          std::string err;
          if (!integrations::ReadAuditEvents(config, read_opts, &events, &next_cursor, &err)) {
            return ErrorResponse(500, err.empty() ? "agent.replayActions failed to read log"
                                                  : err);
          }

          integrations::ReplayIdMap id_map;
          int applied = 0;
          int failed = 0;
          nlohmann::json failures = nlohmann::json::array();
          for (const auto& event : events) {
            if (!event.entry.is_object()) {
              continue;
            }
            if (!event.entry.contains("kind") || !event.entry.at("kind").is_string()) {
              continue;
            }
            if (event.entry.at("kind").get<std::string>() != "agent.action") {
              continue;
            }
            const auto payload = event.entry.value("payload", nlohmann::json::object());
            if (!payload.is_object() ||
                !payload.contains("action") ||
                !payload.at("action").is_object()) {
              continue;
            }

            auto action = payload.at("action");
            integrations::RewriteActionIdsForReplay(&action, id_map);
            if (!target_workspace_id.empty() &&
                action.contains("workspace_id") &&
                action.at("workspace_id").is_string()) {
              action["workspace_id"] = target_workspace_id;
            }

            const auto result = ApplyVnextAction(api, action);
            if (!result.ok) {
              failed += 1;
              failures.push_back(nlohmann::json{
                  {"seq", event.seq},
                  {"error_code", result.error_code},
                  {"error", result.error},
              });
              continue;
            }
            applied += 1;

            nlohmann::json replay_result;
            try {
              replay_result = util::ParseJsonStrict(result.payload);
            } catch (...) {
              replay_result = nlohmann::json::object();
            }
            const auto source_result = payload.value("result", nlohmann::json::object());
            const auto action_type = action.value("type", "");
            if (action_type == "node.create" &&
                source_result.is_object() &&
                source_result.contains("node") &&
                source_result.at("node").is_object() &&
                source_result.at("node").contains("node_id") &&
                source_result.at("node").at("node_id").is_string() &&
                replay_result.contains("node") &&
                replay_result.at("node").is_object() &&
                replay_result.at("node").contains("node_id") &&
                replay_result.at("node").at("node_id").is_string()) {
              id_map.node_ids[source_result.at("node").at("node_id").get<std::string>()] =
                  replay_result.at("node").at("node_id").get<std::string>();
            }
            if (action_type == "edge.create" &&
                source_result.is_object() &&
                source_result.contains("edge") &&
                source_result.at("edge").is_object() &&
                source_result.at("edge").contains("edge_id") &&
                source_result.at("edge").at("edge_id").is_string() &&
                replay_result.contains("edge") &&
                replay_result.at("edge").is_object() &&
                replay_result.at("edge").contains("edge_id") &&
                replay_result.at("edge").at("edge_id").is_string()) {
              id_map.edge_ids[source_result.at("edge").at("edge_id").get<std::string>()] =
                  replay_result.at("edge").at("edge_id").get<std::string>();
            }
          }

          nlohmann::json resp;
          resp["ok"] = true;
          resp["agent_api_version"] = "v1";
          resp["from_cursor"] = from_cursor;
          resp["next_cursor"] = next_cursor;
          resp["applied_count"] = applied;
          resp["failed_count"] = failed;
          resp["failures"] = failures;
          resp["target_workspace_id"] =
              target_workspace_id.empty() ? nlohmann::json(nullptr)
                                          : nlohmann::json(target_workspace_id);
          return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "agent.configureAudit")
      {
        auto settings = LoadUiSettings();
        auto config = integrations::ParseAgentAuditConfig(settings);
        if (params.contains("log_path"))
        {
          if (!params.at("log_path").is_string())
          {
            callback->Failure(400, "agent.configureAudit: log_path must be string");
            return true;
          }
          const auto log_path_text = params.at("log_path").get<std::string>();
          if (log_path_text.empty())
          {
            config.log_path = util::GetActionsLogPath();
            config.user_managed_path = false;
          }
          else
          {
            config.log_path = util::Utf8ToPath(log_path_text);
            config.user_managed_path = true;
          }
        }
        if (params.contains("audit_state_reads"))
        {
          if (!params.at("audit_state_reads").is_boolean())
          {
            callback->Failure(400, "agent.configureAudit: audit_state_reads must be boolean");
            return true;
          }
          config.audit_state_reads = params.at("audit_state_reads").get<bool>();
        }
        if (params.contains("audit_user_events"))
        {
          if (!params.at("audit_user_events").is_boolean())
          {
            callback->Failure(400, "agent.configureAudit: audit_user_events must be boolean");
            return true;
          }
          config.audit_user_events = params.at("audit_user_events").get<bool>();
        }
        if (params.contains("audit_collab_events"))
        {
          if (!params.at("audit_collab_events").is_boolean())
          {
            callback->Failure(400, "agent.configureAudit: audit_collab_events must be boolean");
            return true;
          }
          config.audit_collab_events = params.at("audit_collab_events").get<bool>();
        }

        integrations::ApplyAgentAuditConfigToSettings(config, &settings);
        std::string err;
        if (!WriteUiSettings(settings, &err))
        {
          callback->Failure(500, err.empty() ? "agent.configureAudit: failed to persist settings"
                                             : err.c_str());
          return true;
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["agent_api_version"] = "v1";
        resp["audit_log_path"] = PathToUtf8(config.log_path);
        resp["audit_log_user_managed"] = config.user_managed_path;
        resp["audit_state_reads"] = config.audit_state_reads;
        resp["audit_user_events"] = config.audit_user_events;
        resp["audit_collab_events"] = config.audit_collab_events;
        resp["gc_managed"] = !config.user_managed_path;
        callback->Success(resp.dump());
        return true;
      }

      if (method == "collab.hostStart")
      {
        const auto host_name = params.value("host_name", std::string("Host"));
        integrations::CollabSessionState session;
        session.session_id = integrations::GenerateSessionId();
        session.host_id = "host_local";
        session.host_name = host_name.empty() ? "Host" : host_name;
        session.pairing_code = integrations::GeneratePairingCode();
        session.paired = false;
        session.host_authoritative = true;
        session.updated_at_ms = NowUnixMs();
        if (params.contains("site_allowlist"))
        {
          session.site_allowlist = JsonArrayToStrings(params.at("site_allowlist"));
        }
        if (params.contains("site_denylist"))
        {
          session.site_denylist = JsonArrayToStrings(params.at("site_denylist"));
        }

        {
          auto &registry = GlobalCollabRegistry();
          std::scoped_lock lock(registry.mu);
          registry.sessions[session.session_id] = session;
        }

        AppendCollabAuditIfEnabled(
            LoadUiSettings(), "collab.host_start",
            nlohmann::json{{"session_id", session.session_id},
                           {"host_name", session.host_name}});

        auto resp = CollabSessionToJson(session);
        resp["role"] = "host";
        callback->Success(resp.dump());
        return true;
      }

      if (method == "collab.lanDiscover")
      {
        nlohmann::json resp;
        resp["ok"] = true;
        resp["collab_version"] = "v1";
        resp["mode"] = "lan_discovery";
        resp["peers"] = nlohmann::json::array();
        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        for (const auto &[session_id, session] : registry.sessions)
        {
          resp["peers"].push_back(nlohmann::json{
              {"session_id", session_id},
              {"host_name", session.host_name},
              {"host_id", session.host_id},
              {"pairing_required", true},
              {"host_authoritative", session.host_authoritative},
              {"updated_at_ms", session.updated_at_ms},
          });
        }
        callback->Success(resp.dump());
        return true;
      }

      if (method == "collab.pair")
      {
        const auto session_id = params.value("session_id", "");
        const auto pairing_code = params.value("pairing_code", "");
        if (session_id.empty() || pairing_code.empty())
        {
          callback->Failure(400, "collab.pair: session_id and pairing_code required");
          return true;
        }
        if (!integrations::IsValidPairingCode(pairing_code))
        {
          callback->Failure(400, "collab.pair: pairing code must be 6 digits");
          return true;
        }
        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        const auto it = registry.sessions.find(session_id);
        if (it == registry.sessions.end())
        {
          callback->Failure(404, "collab.pair: session not found");
          return true;
        }
        if (it->second.pairing_code != pairing_code)
        {
          callback->Failure(403, "collab.pair: pairing code mismatch");
          return true;
        }
        it->second.paired = true;
        it->second.updated_at_ms = NowUnixMs();
        AppendCollabAuditIfEnabled(
            LoadUiSettings(), "collab.paired",
            nlohmann::json{{"session_id", it->second.session_id}});
        auto resp = CollabSessionToJson(it->second);
        resp["role"] = "guest";
        callback->Success(resp.dump());
        return true;
      }

      if (method == "collab.getState")
      {
        const auto session_id = params.value("session_id", "");
        if (session_id.empty())
        {
          callback->Failure(400, "collab.getState: session_id required");
          return true;
        }
        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        const auto it = registry.sessions.find(session_id);
        if (it == registry.sessions.end())
        {
          callback->Failure(404, "collab.getState: session not found");
          return true;
        }
        callback->Success(CollabSessionToJson(it->second).dump());
        return true;
      }

      if (method == "collab.setSitePolicies")
      {
        const auto session_id = params.value("session_id", "");
        if (session_id.empty())
        {
          callback->Failure(400, "collab.setSitePolicies: session_id required");
          return true;
        }
        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        auto it = registry.sessions.find(session_id);
        if (it == registry.sessions.end())
        {
          callback->Failure(404, "collab.setSitePolicies: session not found");
          return true;
        }
        if (params.contains("site_allowlist"))
        {
          it->second.site_allowlist = JsonArrayToStrings(params.at("site_allowlist"));
        }
        if (params.contains("site_denylist"))
        {
          it->second.site_denylist = JsonArrayToStrings(params.at("site_denylist"));
        }
        it->second.updated_at_ms = NowUnixMs();
        callback->Success(CollabSessionToJson(it->second).dump());
        return true;
      }

      if (method == "collab.requestEnvAccess")
      {
        const auto session_id = params.value("session_id", "");
        const auto pane_id = params.value("pane_id", "");
        const auto env_id = params.value("env_id", "");
        if (session_id.empty() || pane_id.empty() || env_id.empty())
        {
          callback->Failure(400, "collab.requestEnvAccess: session_id/pane_id/env_id required");
          return true;
        }
        integrations::EnvAccessRequest request;
        request.pane_id = pane_id;
        request.env_id = env_id;
        request.requested_scope = params.value("scope", std::string("once"));
        request.requested_mode = params.value("mode", std::string("ro"));
        request.host_confirmed_upgrade = params.value("host_confirmed_upgrade", false);

        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        auto it = registry.sessions.find(session_id);
        if (it == registry.sessions.end())
        {
          callback->Failure(404, "collab.requestEnvAccess: session not found");
          return true;
        }
        const auto decision = integrations::ResolveEnvAccess(it->second, request);
        integrations::UpsertEnvGrant(
            &it->second, pane_id, env_id, decision, NowUnixMs());

        nlohmann::json resp;
        resp["ok"] = true;
        resp["collab_version"] = "v1";
        resp["session_id"] = session_id;
        resp["pane_id"] = pane_id;
        resp["env_id"] = env_id;
        resp["scope"] = decision.granted_scope;
        resp["mode"] = decision.granted_mode;
        resp["overlay_write"] = decision.overlay_write;
        callback->Success(resp.dump());
        return true;
      }

      if (method == "collab.pushEvent")
      {
        const auto session_id = params.value("session_id", "");
        if (session_id.empty())
        {
          callback->Failure(400, "collab.pushEvent: session_id required");
          return true;
        }
        if (!params.contains("event") || !params.at("event").is_object())
        {
          callback->Failure(400, "collab.pushEvent: event object required");
          return true;
        }
        integrations::CollabEvent event;
        std::string event_err;
        if (!ParseCollabEvent(params.at("event"), &event, &event_err))
        {
          callback->Failure(400, event_err.c_str());
          return true;
        }
        const auto source_role = params.value("source_role", std::string("guest"));

        auto &registry = GlobalCollabRegistry();
        std::scoped_lock lock(registry.mu);
        auto it = registry.sessions.find(session_id);
        if (it == registry.sessions.end())
        {
          callback->Failure(404, "collab.pushEvent: session not found");
          return true;
        }
        if (!it->second.paired)
        {
          callback->Failure(409, "collab.pushEvent: session not paired");
          return true;
        }

        bool overlay_applied = false;
        const auto grant_it = it->second.pane_env_grants.find(event.pane_id);
        const bool pane_read_only = grant_it != it->second.pane_env_grants.end() &&
                                    grant_it->second.mode == "ro";
        if (source_role == "guest" && pane_read_only &&
            (event.type == "navigate" || event.type == "link_click"))
        {
          it->second.guest_overlay_urls[event.pane_id] = event.url;
          overlay_applied = true;
        }
        else
        {
          std::string err;
          if (!integrations::ApplyHostAuthoritativeEvent(&it->second, event, &err))
          {
            callback->Failure(403, err.empty() ? "collab.pushEvent rejected" : err.c_str());
            return true;
          }
        }
        it->second.updated_at_ms = NowUnixMs();
        AppendCollabAuditIfEnabled(
            LoadUiSettings(), "collab.event",
            nlohmann::json{{"session_id", session_id},
                           {"event", params.at("event")},
                           {"source_role", source_role},
                           {"overlay_applied", overlay_applied}});

        nlohmann::json resp;
        resp["ok"] = true;
        resp["collab_version"] = "v1";
        resp["session_id"] = session_id;
        resp["overlay_applied"] = overlay_applied;
        resp["session"] = integrations::SerializeCollabSessionState(it->second);
        callback->Success(resp.dump());
        return true;
      }

      if (method == "env.list")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        auto future = worker->Post([](aw::store::StoreApi &api)
                                   {
        std::string err;
        std::vector<aw::store::EnvironmentRow> envs;
        std::vector<aw::store::PaneEnvBindingRow> bindings;
        if (!api.ListEnvironments(&envs, &err)) {
          return ErrorResponse(500, err.empty() ? "ListEnvironments failed" : err);
        }
        if (!api.ListPaneEnvironmentBindings(&bindings, &err)) {
          return ErrorResponse(500, err.empty() ? "ListPaneEnvironmentBindings failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["environments"] = nlohmann::json::array();
        std::string default_env_id;
        for (const auto& env : envs) {
          resp["environments"].push_back(EnvironmentRowToJson(env));
          if (default_env_id.empty() && env.is_default) {
            default_env_id = env.env_id;
          }
        }
        resp["pane_env_bindings"] = nlohmann::json::array();
        for (const auto& binding : bindings) {
          resp["pane_env_bindings"].push_back(PaneEnvBindingRowToJson(binding));
        }
        if (default_env_id.empty() && !envs.empty()) {
          default_env_id = envs.front().env_id;
        }
        resp["default_env_id"] =
            default_env_id.empty() ? nlohmann::json(nullptr) : nlohmann::json(default_env_id);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "env.create")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto name = params.value("name", std::string("Environment"));
        const bool set_default = params.value("set_default", false);
        auto future = worker->Post([name, set_default](aw::store::StoreApi &api)
                                   {
        std::string err;
        aw::store::EnvironmentRow env;
        if (!api.CreateEnvironment(name, set_default, &env, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["environment"] = EnvironmentRowToJson(env);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "env.setDefault")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto env_id = params.value("env_id", "");
        if (env_id.empty())
        {
          callback->Failure(400, "env.setDefault: env_id is required");
          return true;
        }
        auto future = worker->Post([env_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.SetDefaultEnvironment(env_id, &err)) {
          return ErrorResponse(500, err.empty() ? "SetDefaultEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["env_id"] = env_id;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "env.delete")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto env_id = params.value("env_id", "");
        if (env_id.empty())
        {
          callback->Failure(400, "env.delete: env_id is required");
          return true;
        }
        auto future = worker->Post([env_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.DeleteEnvironment(env_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["env_id"] = env_id;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "env.bindPane")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        const auto env_id = params.value("env_id", "");
        if (pane_id.empty() || env_id.empty())
        {
          callback->Failure(400, "env.bindPane: pane_id and env_id are required");
          return true;
        }
        auto future = worker->Post([pane_id, env_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        aw::store::PaneEnvBindingRow binding;
        if (!api.BindPaneToEnvironment(pane_id, env_id, &binding, &err)) {
          return ErrorResponse(500, err.empty() ? "BindPaneToEnvironment failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["binding"] = PaneEnvBindingRowToJson(binding);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.list")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        auto future = worker->Post([](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::WorkspaceRow> rows;
        std::string err;
        if (!api.ListWorkspaces(&rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListWorkspaces failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(WorkspaceRowToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.get")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.get: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto row = api.GetWorkspace(workspace_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "workspace not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["workspace"] = WorkspaceRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.create")
      {
        spdlog::info("[aw] workspace.create: IPC request received");
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          spdlog::error("[aw] workspace.create: store worker not ready");
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto name = params.value("name", "Workspace");
        const auto layout_version_raw = params.value("layout_version", "");
        const bool set_default = params.value("set_default", false);
        spdlog::info("[aw] workspace.create: name=\"{}\" set_default={}", name, set_default);
        std::optional<std::string> ui_prefs_json;
        if (params.contains("ui_prefs"))
        {
          const auto &prefs = params.at("ui_prefs");
          if (prefs.is_null())
          {
            ui_prefs_json = std::nullopt;
          }
          else if (!prefs.is_object())
          {
            spdlog::error("[aw] workspace.create: ui_prefs must be an object");
            callback->Failure(400, "workspace.create: ui_prefs must be an object");
            return true;
          }
          else
          {
            try
            {
              ui_prefs_json = aw::util::DumpCanonical(prefs);
            }
            catch (const std::exception &e)
            {
              spdlog::error("[aw] workspace.create: ui_prefs parse error: {}", e.what());
              callback->Failure(400, e.what());
              return true;
            }
          }
        }
        const std::optional<std::string> layout_version =
            layout_version_raw.empty() ? std::nullopt
                                       : std::optional<std::string>(layout_version_raw);
        auto future = worker->Post([name, layout_version, ui_prefs_json, set_default](
                                       aw::store::StoreApi &api)
                                   {
        aw::store::WorkspaceRow row;
        std::string err;
        spdlog::info("[aw] workspace.create: calling StoreApi::CreateWorkspace");
        if (!api.CreateWorkspace(name, layout_version, ui_prefs_json, set_default,
                                 &row, &err)) {
          spdlog::error("[aw] workspace.create: CreateWorkspace failed: {}",
                        err.empty() ? "(no error message)" : err);
          return ErrorResponse(500, err.empty() ? "CreateWorkspace failed" : err);
        }
        spdlog::info("[aw] workspace.create: success workspace_id={}", row.workspace_id);
        nlohmann::json resp;
        resp["ok"] = true;
        resp["workspace"] = WorkspaceRowToJson(row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.update")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.update: missing workspace_id");
          return true;
        }

        std::optional<std::string> name;
        std::optional<std::string> layout_version;
        std::optional<std::string> ui_prefs_json;

        if (params.contains("name"))
        {
          if (!params.at("name").is_string())
          {
            callback->Failure(400, "workspace.update: name must be a string");
            return true;
          }
          name = params.at("name").get<std::string>();
        }

        if (params.contains("layout_version"))
        {
          const auto &lv = params.at("layout_version");
          if (lv.is_null())
          {
            layout_version = std::nullopt;
          }
          else if (!lv.is_string())
          {
            callback->Failure(400, "workspace.update: layout_version must be a string");
            return true;
          }
          else
          {
            layout_version = lv.get<std::string>();
          }
        }

        if (params.contains("ui_prefs"))
        {
          const auto &prefs = params.at("ui_prefs");
          if (prefs.is_null())
          {
            ui_prefs_json = std::nullopt;
          }
          else if (!prefs.is_object())
          {
            callback->Failure(400, "workspace.update: ui_prefs must be an object");
            return true;
          }
          else
          {
            try
            {
              ui_prefs_json = aw::util::DumpCanonical(prefs);
            }
            catch (const std::exception &e)
            {
              callback->Failure(400, e.what());
              return true;
            }
          }
        }

        auto future = worker->Post([workspace_id, name, layout_version, ui_prefs_json](
                                       aw::store::StoreApi &api)
                                   {
        std::string err;
        auto row = api.GetWorkspace(workspace_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "workspace not found");
          }
          return ErrorResponse(500, err);
        }
        if (name) {
          row->name = *name;
        }
        if (layout_version.has_value()) {
          row->layout_version = layout_version;
        }
        if (ui_prefs_json.has_value()) {
          row->ui_prefs_json = ui_prefs_json;
        }
        row->updated_at_ms = NowUnixMs();
        if (!api.UpsertWorkspaceRow(*row, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertWorkspace failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["workspace"] = WorkspaceRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.delete")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.delete: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.DeleteWorkspace(workspace_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteWorkspace failed" : err);
        }
        auto settings = LoadUiSettings();
        if (settings.value("last_workspace_id", "") == workspace_id) {
          settings.erase("last_workspace_id");
          std::string write_err;
          if (!WriteUiSettings(settings, &write_err)) {
            return ErrorResponse(500, write_err.empty()
                                        ? "failed to update ui settings"
                                        : write_err);
          }
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.setDefault")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.setDefault: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.SetDefaultWorkspace(workspace_id, &err)) {
          return ErrorResponse(500, err.empty() ? "SetDefaultWorkspace failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.switch")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.switch: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.UpdateWorkspaceLastOpened(workspace_id, NowUnixMs(), &err)) {
          return ErrorResponse(500, err.empty() ? "UpdateWorkspaceLastOpened failed" : err);
        }
        auto settings = LoadUiSettings();
        settings["last_workspace_id"] = workspace_id;
        std::string write_err;
        if (!WriteUiSettings(settings, &write_err)) {
          return ErrorResponse(500, write_err.empty()
                                      ? "failed to update ui settings"
                                      : write_err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.copy")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "workspace.copy: missing workspace_id");
          return true;
        }
        const auto name_override = params.value("name", "");
        auto future = worker->Post([workspace_id, name_override](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto src_workspace = api.GetWorkspace(workspace_id, &err);
        if (!src_workspace) {
          if (err.empty()) {
            return ErrorResponse(404, "workspace not found");
          }
          return ErrorResponse(500, err);
        }
        std::vector<aw::store::TabRow> src_tabs;
        if (!api.ListTabs(workspace_id, &src_tabs, &err)) {
          return ErrorResponse(500, err.empty() ? "ListTabs failed" : err);
        }
        std::vector<aw::store::PaneRow> src_panes;
        if (!api.ListPanes(workspace_id, &src_panes, &err)) {
          return ErrorResponse(500, err.empty() ? "ListPanes failed" : err);
        }

        const std::string new_name =
            name_override.empty() ? (src_workspace->name + " Copy") : name_override;
        aw::store::WorkspaceRow new_workspace;
        if (!api.CreateWorkspace(new_name, src_workspace->layout_version, std::nullopt,
                                 false, &new_workspace, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateWorkspace failed" : err);
        }

        std::unordered_map<std::string, std::string> tab_id_map;
        for (const auto& tab : src_tabs) {
          aw::store::TabRow new_tab;
          if (!api.CreateTab(new_workspace.workspace_id, tab.title_last, tab.url_last,
                             tab.color, tab.resume_state, tab.last_scroll_json,
                             tab.offline_artifacts_json, &new_tab, &err)) {
            return ErrorResponse(500, err.empty() ? "CreateTab failed" : err);
          }
          new_tab.position = tab.position;
          if (!api.UpsertTabRow(new_tab, &err)) {
            return ErrorResponse(500, err.empty() ? "UpsertTab failed" : err);
          }
          tab_id_map.emplace(tab.tab_id, new_tab.tab_id);
        }

        if (src_workspace->ui_prefs_json) {
          try {
            auto prefs = util::ParseJsonStrict(*src_workspace->ui_prefs_json);
            if (prefs.is_object()) {
              if (prefs.contains("active_tab_id") &&
                  prefs.at("active_tab_id").is_string()) {
                const auto old_id = prefs.at("active_tab_id").get<std::string>();
                const auto it = tab_id_map.find(old_id);
                if (it != tab_id_map.end()) {
                  prefs["active_tab_id"] = it->second;
                }
              }
              new_workspace.ui_prefs_json = aw::util::DumpCanonical(prefs);
              new_workspace.updated_at_ms = NowUnixMs();
              if (!api.UpsertWorkspaceRow(new_workspace, &err)) {
                return ErrorResponse(500,
                                     err.empty() ? "UpsertWorkspace failed" : err);
              }
            }
          } catch (...) {
          }
        }

        for (const auto& pane : src_panes) {
          const auto it = tab_id_map.find(pane.tab_id);
          if (it == tab_id_map.end()) {
            continue;
          }
          aw::store::PaneRow new_pane;
          if (!api.CreatePane(new_workspace.workspace_id, it->second, pane.x, pane.y,
                              pane.w, pane.h, pane.z_index, pane.is_focused,
                              &new_pane, &err)) {
            return ErrorResponse(500, err.empty() ? "CreatePane failed" : err);
          }
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["workspace"] = WorkspaceRowToJson(new_workspace);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.listTabs")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "tab.list: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::TabRow> rows;
        std::string err;
        if (!api.ListTabs(workspace_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListTabs failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(TabRowToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.createTab")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "tab.create: missing workspace_id");
          return true;
        }
        const auto title_last = params.value("title_last", "");
        const auto url_last = params.value("url_last", "");
        const auto color = params.value("color", "");
        const auto resume_state = params.value("resume_state", "unloaded");

        std::optional<std::string> last_scroll_json;
        if (params.contains("last_scroll"))
        {
          const auto &scroll = params.at("last_scroll");
          if (scroll.is_null())
          {
            last_scroll_json = std::nullopt;
          }
          else if (!scroll.is_object())
          {
            callback->Failure(400, "tab.create: last_scroll must be an object");
            return true;
          }
          else
          {
            try
            {
              last_scroll_json = aw::util::DumpCanonical(scroll);
            }
            catch (const std::exception &e)
            {
              callback->Failure(400, e.what());
              return true;
            }
          }
        }

        std::optional<std::string> offline_artifacts_json;
        if (params.contains("offline_artifacts"))
        {
          const auto &artifacts = params.at("offline_artifacts");
          if (artifacts.is_null())
          {
            offline_artifacts_json = std::nullopt;
          }
          else if (!artifacts.is_object())
          {
            callback->Failure(400, "tab.create: offline_artifacts must be an object");
            return true;
          }
          else
          {
            try
            {
              offline_artifacts_json = aw::util::DumpCanonical(artifacts);
            }
            catch (const std::exception &e)
            {
              callback->Failure(400, e.what());
              return true;
            }
          }
        }

        auto future = worker->Post([workspace_id, title_last, url_last, color,
                                    resume_state, last_scroll_json,
                                    offline_artifacts_json](aw::store::StoreApi &api)
                                   {
        aw::store::TabRow row;
        std::string err;
        if (!api.CreateTab(workspace_id, title_last, url_last, color, resume_state,
                           last_scroll_json, offline_artifacts_json, &row, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateTab failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["tab"] = TabRowToJson(row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.updateTab")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto tab_id = params.value("tab_id", "");
        if (tab_id.empty())
        {
          callback->Failure(400, "tab.update: missing tab_id");
          return true;
        }

        std::optional<std::string> title_last;
        std::optional<std::string> url_last;
        std::optional<std::string> color;
        std::optional<std::string> resume_state;
        std::optional<std::string> last_scroll_json;
        std::optional<std::string> offline_artifacts_json;

        if (params.contains("title_last"))
        {
          if (!params.at("title_last").is_string())
          {
            callback->Failure(400, "tab.update: title_last must be a string");
            return true;
          }
          title_last = params.at("title_last").get<std::string>();
        }
        if (params.contains("url_last"))
        {
          if (!params.at("url_last").is_string())
          {
            callback->Failure(400, "tab.update: url_last must be a string");
            return true;
          }
          url_last = params.at("url_last").get<std::string>();
        }
        if (params.contains("color"))
        {
          if (!params.at("color").is_string())
          {
            callback->Failure(400, "tab.update: color must be a string");
            return true;
          }
          color = params.at("color").get<std::string>();
        }
        if (params.contains("resume_state"))
        {
          if (!params.at("resume_state").is_string())
          {
            callback->Failure(400, "tab.update: resume_state must be a string");
            return true;
          }
          resume_state = params.at("resume_state").get<std::string>();
        }
        if (params.contains("last_scroll"))
        {
          const auto &scroll = params.at("last_scroll");
          if (scroll.is_null())
          {
            last_scroll_json = std::nullopt;
          }
          else if (!scroll.is_object())
          {
            callback->Failure(400, "tab.update: last_scroll must be an object");
            return true;
          }
          else
          {
            try
            {
              last_scroll_json = aw::util::DumpCanonical(scroll);
            }
            catch (const std::exception &e)
            {
              callback->Failure(400, e.what());
              return true;
            }
          }
        }
        if (params.contains("offline_artifacts"))
        {
          const auto &artifacts = params.at("offline_artifacts");
          if (artifacts.is_null())
          {
            offline_artifacts_json = std::nullopt;
          }
          else if (!artifacts.is_object())
          {
            callback->Failure(400, "tab.update: offline_artifacts must be an object");
            return true;
          }
          else
          {
            try
            {
              offline_artifacts_json = aw::util::DumpCanonical(artifacts);
            }
            catch (const std::exception &e)
            {
              callback->Failure(400, e.what());
              return true;
            }
          }
        }

        auto future = worker->Post([tab_id, title_last, url_last, color, resume_state,
                                    last_scroll_json, offline_artifacts_json](
                                       aw::store::StoreApi &api)
                                   {
        std::string err;
        auto row = api.GetTab(tab_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "tab not found");
          }
          return ErrorResponse(500, err);
        }
        if (title_last) row->title_last = *title_last;
        if (url_last) row->url_last = *url_last;
        if (color) row->color = *color;
        if (resume_state) row->resume_state = *resume_state;
        if (last_scroll_json.has_value()) row->last_scroll_json = last_scroll_json;
        if (offline_artifacts_json.has_value())
          row->offline_artifacts_json = offline_artifacts_json;
        if (!api.UpsertTabRow(*row, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertTab failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["tab"] = TabRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.deleteTab")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto tab_id = params.value("tab_id", "");
        if (tab_id.empty())
        {
          callback->Failure(400, "tab.delete: missing tab_id");
          return true;
        }
        if (!tab_id.empty()) g_deleted_tabs.insert(tab_id);
        if (main_window_->live_manager())
        {
          main_window_->live_manager()->DetachByTab(tab_id);
        }
        auto future = worker->Post([tab_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.DeleteTab(tab_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteTab failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        spdlog::info("ipc#{} SOURCE tab.delete tab_id={}", ipc_seq, tab_id);
        return true;
      }

      if (method == "desktop.reorderTabs")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "tab.reorder: missing workspace_id");
          return true;
        }
        std::vector<std::string> ordered_ids;
        if (params.contains("tab_ids") && params.at("tab_ids").is_array())
        {
          for (const auto &entry : params.at("tab_ids"))
          {
            if (entry.is_string())
            {
              ordered_ids.push_back(entry.get<std::string>());
            }
          }
        }
        auto future = worker->Post([workspace_id, ordered_ids](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.ReorderTabs(workspace_id, ordered_ids, &err)) {
          return ErrorResponse(500, err.empty() ? "ReorderTabs failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.setActiveTab")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        const auto tab_id = params.value("tab_id", "");
        if (workspace_id.empty() || tab_id.empty())
        {
          callback->Failure(400, "tab.setActive: missing workspace_id or tab_id");
          return true;
        }
        auto future = worker->Post([workspace_id, tab_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto tab = api.GetTab(tab_id, &err);
        if (!tab) {
          if (err.empty()) {
            return ErrorResponse(404, "tab not found");
          }
          return ErrorResponse(500, err);
        }
        if (tab->workspace_id != workspace_id) {
          return ErrorResponse(400, "tab does not belong to workspace");
        }
        auto workspace = api.GetWorkspace(workspace_id, &err);
        if (!workspace) {
          if (err.empty()) {
            return ErrorResponse(404, "workspace not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json prefs = nlohmann::json::object();
        if (workspace->ui_prefs_json) {
          try {
            const auto parsed = util::ParseJsonStrict(*workspace->ui_prefs_json);
            if (parsed.is_object()) {
              prefs = parsed;
            }
          } catch (...) {
          }
        }
        prefs["active_tab_id"] = tab_id;
        workspace->ui_prefs_json = aw::util::DumpCanonical(prefs);
        workspace->updated_at_ms = NowUnixMs();
        if (!api.UpsertWorkspaceRow(*workspace, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertWorkspace failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}, {"active_tab_id", tab_id}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.listPanes")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "pane.list: missing workspace_id");
          return true;
        }
        auto future = worker->Post([workspace_id](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::PaneRow> rows;
        std::string err;
        if (!api.ListPanes(workspace_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListPanes failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(PaneRowToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.createPane")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        const auto tab_id = params.value("tab_id", "");
        if (workspace_id.empty() || tab_id.empty())
        {
          callback->Failure(400, "pane.create: missing workspace_id or tab_id");
          return true;
        }
        const double x = params.value("x", 0.0);
        const double y = params.value("y", 0.0);
        const double w = params.value("w", 320.0);
        const double h = params.value("h", 240.0);
        std::optional<int64_t> z_index;
        if (params.contains("z_index") && params.at("z_index").is_number_integer())
        {
          z_index = params.at("z_index").get<int64_t>();
        }
        const bool is_focused = params.value("is_focused", false);

        auto future = worker->Post([workspace_id, tab_id, x, y, w, h, z_index,
                                    is_focused](aw::store::StoreApi &api)
                                   {
        aw::store::PaneRow row;
        std::string err;
        if (!api.CreatePane(workspace_id, tab_id, x, y, w, h, z_index, is_focused,
                            &row, &err)) {
          return ErrorResponse(500, err.empty() ? "CreatePane failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["pane"] = PaneRowToJson(row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.updatePane")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "pane.update: missing pane_id");
          return true;
        }
        std::optional<double> x;
        std::optional<double> y;
        std::optional<double> w;
        std::optional<double> h;
        std::optional<int64_t> z_index;
        std::optional<bool> is_focused;
        std::optional<std::string> tab_id;
        std::optional<std::string> note;

        if (params.contains("x") && params.at("x").is_number())
          x = params.at("x").get<double>();
        if (params.contains("y") && params.at("y").is_number())
          y = params.at("y").get<double>();
        if (params.contains("w") && params.at("w").is_number())
          w = params.at("w").get<double>();
        if (params.contains("h") && params.at("h").is_number())
          h = params.at("h").get<double>();
        if (params.contains("z_index") && params.at("z_index").is_number_integer())
          z_index = params.at("z_index").get<int64_t>();
        if (params.contains("is_focused") && params.at("is_focused").is_boolean())
          is_focused = params.at("is_focused").get<bool>();
        if (params.contains("tab_id"))
        {
          if (!params.at("tab_id").is_string())
          {
            callback->Failure(400, "pane.update: tab_id must be a string");
            return true;
          }
          tab_id = params.at("tab_id").get<std::string>();
        }
        if (params.contains("note"))
        {
          const auto &note_param = params.at("note");
          if (note_param.is_null())
          {
            note = std::string();
          }
          else if (note_param.is_string())
          {
            note = note_param.get<std::string>();
          }
          else
          {
            callback->Failure(400, "pane.update: note must be a string or null");
            return true;
          }
        }

        auto future = worker->Post([pane_id, x, y, w, h, z_index, is_focused, tab_id, note](
                                       aw::store::StoreApi &api)
                                   {
        std::string err;
        auto row = api.GetPane(pane_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "pane not found");
          }
          return ErrorResponse(500, err);
        }
        if (x) row->x = *x;
        if (y) row->y = *y;
        if (w) row->w = *w;
        if (h) row->h = *h;
        if (z_index) row->z_index = *z_index;
        if (is_focused) row->is_focused = *is_focused;
        if (tab_id) row->tab_id = *tab_id;
        if (note) row->note = *note;
        if (!api.UpsertPaneRow(*row, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertPane failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["pane"] = PaneRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.deletePane")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "pane.delete: missing pane_id");
          return true;
        }
        g_deleted_panes.insert(pane_id);
        g_detach_block_until.erase(pane_id);

        if (main_window_->live_manager())
        {
          std::string err;
          main_window_->live_manager()->Detach(pane_id, &err);
        }
        auto future = worker->Post([pane_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.DeletePane(pane_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeletePane failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        spdlog::info("ipc#{} SOURCE pane.delete pane_id={}", ipc_seq, pane_id);
        return true;
      }

      if (method == "desktop.reorderPaneZ")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (workspace_id.empty())
        {
          callback->Failure(400, "pane.reorderZ: missing workspace_id");
          return true;
        }
        std::vector<std::string> ordered_ids;
        if (params.contains("pane_ids") && params.at("pane_ids").is_array())
        {
          for (const auto &entry : params.at("pane_ids"))
          {
            if (entry.is_string())
            {
              ordered_ids.push_back(entry.get<std::string>());
            }
          }
        }
        auto future = worker->Post([workspace_id, ordered_ids](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.ReorderPanes(workspace_id, ordered_ids, &err)) {
          return ErrorResponse(500, err.empty() ? "ReorderPanes failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.focusPane")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto workspace_id = params.value("workspace_id", "");
        const auto pane_id = params.value("pane_id", "");
        if (workspace_id.empty() || pane_id.empty())
        {
          callback->Failure(400, "pane.focus: missing workspace_id or pane_id");
          return true;
        }
        if (main_window_->live_manager())
        {
          main_window_->live_manager()->FocusPane(pane_id);
        }
        auto future = worker->Post([workspace_id, pane_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.FocusPane(workspace_id, pane_id, &err)) {
          return ErrorResponse(500, err.empty() ? "FocusPane failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getLayoutState")
      {
        nlohmann::json resp;
        resp["ok"] = true;
        resp["layout"] = BuildWorkspaceLayoutState(*main_window_);
        callback->Success(resp.dump());
        return true;
      }

      if (method == "workspace.createSnapshot")
      {
        if (IsStorageDegradedMode(LoadUiSettings()))
        {
          callback->Failure(409, "workspace.createSnapshot blocked: storage governance degraded mode");
          return true;
        }
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto note = params.value("note", "");
        auto ctx = std::make_shared<SnapshotCaptureContext>();
        ctx->main_window = main_window_;
        ctx->worker = worker;
        ctx->callback = callback;
        ctx->note = note;
        ctx->Start();
        return true;
      }

      if (method == "desktop.createPaneSnapshot")
      {
        if (IsStorageDegradedMode(LoadUiSettings()))
        {
          callback->Failure(409, "pane.createSnapshot blocked: storage governance degraded mode");
          return true;
        }
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "pane.createSnapshot: missing pane_id");
          return true;
        }
        const auto note = params.value("note", "");
        auto future = worker->Post([pane_id, note](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto pane = api.GetPane(pane_id, &err);
        if (!pane) {
          return ErrorResponse(404, err.empty() ? "pane not found" : err);
        }
        const auto tab = api.GetTab(pane->tab_id, &err);
        if (!tab) {
          return ErrorResponse(404, err.empty() ? "tab not found" : err);
        }

        nlohmann::json payload = nlohmann::json::object();
        payload["snapshot_version"] = "0.2";
        payload["created_at_ms"] = NowUnixMs();
        payload["kind"] = "manual";
        payload["reason"] = "manual_freeze";
        payload["scope"] = "pane";
        payload["scope_id"] = pane_id;
        payload["pane"] = nlohmann::json{
            {"pane_id", pane->pane_id},
            {"workspace_id", pane->workspace_id},
            {"tab_id", pane->tab_id},
            {"note", pane->note},
            {"x", pane->x},
            {"y", pane->y},
            {"w", pane->w},
            {"h", pane->h},
            {"z_index", pane->z_index},
            {"is_focused", pane->is_focused}};
        payload["tab"] = nlohmann::json{
            {"tab_id", tab->tab_id},
            {"title_last", tab->title_last},
            {"url_last", tab->url_last},
            {"color", tab->color},
            {"resume_state", tab->resume_state},
            {"last_scroll", ParseJsonOrNull(tab->last_scroll_json)},
            {"offline_artifacts", ParseJsonOrNull(tab->offline_artifacts_json)}};

        integrations::SnapshotCreateParams create_params;
        create_params.title = "Pane Snapshot";
        create_params.kind = "manual";
        create_params.reason = "manual_freeze";
        if (!note.empty()) {
          create_params.note = note;
        }
        create_params.scope = "pane";
        create_params.scope_id = pane_id;
        create_params.payload = payload;

        integrations::SnapshotRecord record;
        if (!integrations::CreateSnapshotBlock(api, create_params, &record, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateSnapshotBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["snapshot_id"] = record.snapshot_id;
        resp["scope"] = "pane";
        resp["scope_id"] = pane_id;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.freezeNow")
      {
        if (IsStorageDegradedMode(LoadUiSettings()))
        {
          callback->Failure(409, "workspace.freezeNow blocked: storage governance degraded mode");
          return true;
        }
        auto worker = main_window_->store_worker();
        const auto note = params.value("note", "");

        // Create op id and return immediately (non-blocking IPC).
        nlohmann::json details;
        details["note"] = note;
        const auto op_id = main_window_->op_manager().Start("freeze", "Freeze started", details);

        // Diagnostics (Release-safe): log enough to debug without DevTools.
        const auto appdata_root = PathToUtf8(util::GetAppDataDir());
        const auto workspace_db = PathToUtf8(util::GetWorkspaceDbPath());
        const auto actions_log = PathToUtf8(util::GetActionsLogPath());
        spdlog::info(
            "FreezeSnapshot request received op_id={} note_len={} appdata_root={} workspace_db={} actions_log={}",
            op_id, static_cast<int>(note.size()), appdata_root, workspace_db, actions_log);

        spdlog::info("UI_OP_START kind=freeze op_id={} note_len={}", op_id,
                     static_cast<int>(note.size()));
        audit::GlobalActionLog().Append(nlohmann::json{
            {"ts", NowIsoUtc()},
            {"level", "audit"},
            {"kind", "ui_op_start"},
            {"run_id", "ui"},
            {"origin", ""},
            {"url", ""},
            {"adapter_id", ""},
            {"state_id", ""},
            {"payload", {{"op_id", op_id}, {"op_kind", "freeze"}}}});

        if (!worker)
        {
          main_window_->op_manager().Fail(op_id, 409, "store worker not ready", "Freeze failed");
        }
        else
        {
          spdlog::info("FreezeSnapshot started op_id={}", op_id);
          auto ctx = std::make_shared<FreezeNowContext>();
          ctx->main_window = main_window_;
          ctx->worker = worker;
          ctx->op_id = op_id;
          ctx->note = note;
          ctx->Start();
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["op_id"] = op_id;
        callback->Success(aw::util::DumpCanonical(resp));
        return true;
      }

      if (method == "workspace.restoreSnapshot")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto snapshot_id = params.value("snapshot_id", "");
        if (snapshot_id.empty())
        {
          callback->Failure(400, "workspace.restoreSnapshot: missing snapshot_id");
          return true;
        }

        auto future = worker->Post([snapshot_id](aw::store::StoreApi &api)
                                   { return LoadSnapshotPayload(api, snapshot_id); });
        std::thread([callback, future = std::move(future), main_window = main_window_]() mutable
                    {
        SnapshotLoadResult load;
        try {
          load = future.get();
        } catch (const std::exception& e) {
          PostFailure(callback, 500, e.what());
          return;
        }
        if (!load.ok) {
          PostFailure(callback, 500,
                      load.error.empty() ? "failed to load snapshot payload" : load.error);
          return;
        }
        PostToUi([callback, main_window, load = std::move(load)]() mutable {
          auto ctx = std::make_shared<SnapshotRestoreContext>();
          ctx->main_window = main_window;
          ctx->callback = callback;
          ctx->snapshot_id = std::move(load.snapshot_id);
          ctx->payload = std::move(load.payload);
          ctx->digest_mismatch = load.digest_mismatch;
          ctx->Start();
        }); })
            .detach();
        return true;
      }

      if (method == "desktop.listPaneSnapshots")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto pane_id = params.value("pane_id", "");
        if (pane_id.empty())
        {
          callback->Failure(400, "pane.listSnapshots: missing pane_id");
          return true;
        }
        auto future = worker->Post([pane_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        std::vector<aw::store::RelationRow> rels;
        if (!api.ListRelationsFrom(pane_id, integrations::kPaneSnapshotRelation, &rels, &err)) {
          return ErrorResponse(500, err.empty() ? "ListRelationsFrom failed" : err);
        }
        nlohmann::json rows = nlohmann::json::array();
        for (const auto &rel : rels) {
          const auto block = api.GetBlock(rel.to_id, &err);
          if (!block) {
            continue;
          }
          if (block->block.type != "snapshot") {
            continue;
          }
          nlohmann::json row;
          row["snapshot_id"] = block->block.id;
          row["pane_id"] = pane_id;
          row["created_at_ms"] = block->block.created_at_ms;
          row["updated_at_ms"] = block->block.updated_at_ms;
          row["title"] = ReadPropText(block->properties, "_title").value_or("");
          row["kind"] = ReadPropText(block->properties, "_kind").value_or("");
          row["reason"] = ReadPropText(block->properties, "_reason").value_or("");
          row["scope"] = ReadPropText(block->properties, "_scope").value_or("pane");
          rows.push_back(std::move(row));
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = rows;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "desktop.restorePaneSnapshot")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto snapshot_id = params.value("snapshot_id", "");
        if (snapshot_id.empty())
        {
          callback->Failure(400, "pane.restoreSnapshot: missing snapshot_id");
          return true;
        }
        const auto target_pane_id = params.value("pane_id", "");
        auto future = worker->Post([snapshot_id, target_pane_id](aw::store::StoreApi &api)
                                   {
        auto load = LoadSnapshotPayload(api, snapshot_id);
        if (!load.ok) {
          return ErrorResponse(500,
                               load.error.empty() ? "failed to load snapshot payload"
                                                  : load.error);
        }
        std::string err;
        std::string pane_id = target_pane_id;
        if (pane_id.empty()) {
          const auto pane_obj = load.payload.value("pane", nlohmann::json::object());
          if (pane_obj.is_object() && pane_obj.contains("pane_id") &&
              pane_obj.at("pane_id").is_string()) {
            pane_id = pane_obj.at("pane_id").get<std::string>();
          }
        }
        if (pane_id.empty()) {
          return ErrorResponse(400, "pane.restoreSnapshot: missing target pane");
        }
        const auto pane = api.GetPane(pane_id, &err);
        if (!pane) {
          return ErrorResponse(404, err.empty() ? "pane not found" : err);
        }
        auto tab = api.GetTab(pane->tab_id, &err);
        if (!tab) {
          return ErrorResponse(404, err.empty() ? "tab not found" : err);
        }
        const auto tab_payload = load.payload.value("tab", nlohmann::json::object());
        if (tab_payload.is_object()) {
          if (tab_payload.contains("title_last") && tab_payload.at("title_last").is_string()) {
            tab->title_last = tab_payload.at("title_last").get<std::string>();
          }
          if (tab_payload.contains("url_last") && tab_payload.at("url_last").is_string()) {
            tab->url_last = tab_payload.at("url_last").get<std::string>();
          }
          if (tab_payload.contains("resume_state") && tab_payload.at("resume_state").is_string()) {
            tab->resume_state = tab_payload.at("resume_state").get<std::string>();
          }
          if (tab_payload.contains("last_scroll") && tab_payload.at("last_scroll").is_object()) {
            tab->last_scroll_json = aw::util::DumpCanonical(tab_payload.at("last_scroll"));
          }
          if (tab_payload.contains("offline_artifacts") &&
              tab_payload.at("offline_artifacts").is_object()) {
            tab->offline_artifacts_json =
                aw::util::DumpCanonical(tab_payload.at("offline_artifacts"));
          }
        }
        if (!api.UpsertTabRow(*tab, &err)) {
          return ErrorResponse(500, err.empty() ? "UpsertTabRow failed" : err);
        }

        auto node = api.GetDesktopNode(pane_id, &err);
        if (node) {
          node->title = tab->title_last;
          node->url = tab->url_last;
          node->resume_state = tab->resume_state;
          node->last_scroll_json = tab->last_scroll_json;
          node->offline_artifacts_json = tab->offline_artifacts_json;
          node->state = "open";
          node->updated_at_ms = NowUnixMs();
          if (!api.UpsertDesktopNodeRow(*node, &err)) {
            return ErrorResponse(500, err.empty() ? "UpsertDesktopNodeRow failed" : err);
          }
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["snapshot_id"] = snapshot_id;
        resp["pane_id"] = pane_id;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.pinSnapshot")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto snapshot_id = params.value("snapshot_id", "");
        if (snapshot_id.empty())
        {
          callback->Failure(400, "workspace.pinSnapshot: missing snapshot_id");
          return true;
        }
        const bool pinned = params.value("pinned", false);
        auto future = worker->Post([snapshot_id, pinned](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!integrations::SetSnapshotPinned(api, snapshot_id, pinned, &err)) {
          return ErrorResponse(500, err.empty() ? "SetSnapshotPinned failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.deleteSnapshot")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto snapshot_id = params.value("snapshot_id", "");
        if (snapshot_id.empty())
        {
          callback->Failure(400, "workspace.deleteSnapshot: missing snapshot_id");
          return true;
        }
        auto future = worker->Post([snapshot_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!integrations::DeleteSnapshot(api, snapshot_id, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteSnapshot failed" : err);
        }
        return OkResponse(nlohmann::json({{"ok", true}})); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.listSchemas")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        auto future = worker->Post([](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::SchemaRow> rows;
        std::string err;
        if (!api.ListSchemas(&rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListSchemas failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(SchemaRowToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getSchema")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto schema_id = params.value("schema_id", "");
        if (schema_id.empty())
        {
          callback->Failure(400, "workspace.getSchema: missing schema_id");
          return true;
        }
        auto future = worker->Post([schema_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto row = api.GetSchema(schema_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "schema not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["schema"] = SchemaRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.listViews")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto schema_id = params.value("schema_id", "");
        if (schema_id.empty())
        {
          callback->Failure(400, "workspace.listViews: missing schema_id");
          return true;
        }
        auto future = worker->Post([schema_id](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::ViewRow> rows;
        std::string err;
        if (!api.ListViews(schema_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListViews failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(ViewRowToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getView")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto view_id = params.value("view_id", "");
        if (view_id.empty())
        {
          callback->Failure(400, "workspace.getView: missing view_id");
          return true;
        }
        auto future = worker->Post([view_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto row = api.GetView(view_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "view not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["view"] = ViewRowToJson(*row);
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.queryView")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto view_id = params.value("view_id", "");
        if (view_id.empty())
        {
          callback->Failure(400, "workspace.queryView: missing view_id");
          return true;
        }
        aw::store::ViewQueryParams query;
        int limit = params.value("limit", 0);
        if (limit < 0)
          limit = 0;
        if (limit > 200)
          limit = 200;
        query.limit = limit;
        if (params.contains("cursor") && !params.at("cursor").is_null())
        {
          std::string cursor_err;
          const auto cursor = ParseViewCursor(params.at("cursor"), &cursor_err);
          if (!cursor)
          {
            callback->Failure(400, cursor_err.c_str());
            return true;
          }
          query.cursor = *cursor;
        }
        const auto workspace_id = params.value("workspace_id", "");
        if (!workspace_id.empty())
        {
          query.workspace_id = workspace_id;
        }

        auto future = worker->Post([view_id, query](aw::store::StoreApi &api)
                                   {
        aw::store::ViewQueryResult result;
        std::string err;
        if (!api.QueryView(view_id, query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryView failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["schema_id"] = result.schema_id;
        resp["columns"] = result.columns;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : result.rows) {
          nlohmann::json values = nlohmann::json::object();
          for (size_t i = 0; i < result.columns.size(); ++i) {
            const auto& key = result.columns[i];
            if (i >= row.values_json.size() || !row.values_json[i]) {
              values[key] = nullptr;
              continue;
            }
            try {
              values[key] = aw::util::ParseJsonStrict(*row.values_json[i]);
            } catch (...) {
              values[key] = nullptr;
            }
          }
          nlohmann::json row_json;
          row_json["block_id"] = row.block_id;
          row_json["updated_at"] = row.updated_at_ms;
          row_json["values"] = std::move(values);
          resp["rows"].push_back(std::move(row_json));
        }
        if (result.next_cursor) {
          resp["next_cursor"] = ViewCursorToJson(*result.next_cursor);
        } else {
          resp["next_cursor"] = nullptr;
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.listChildren")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto parent_id = params.value("parent_id", "");
        if (parent_id.empty())
        {
          callback->Failure(400, "workspace.listChildren: missing parent_id");
          return true;
        }
        auto future = worker->Post([parent_id](aw::store::StoreApi &api)
                                   {
        std::vector<aw::store::BlockWithProperties> rows;
        std::string err;
        if (!api.ListChildrenOrdered(parent_id, &rows, &err)) {
          return ErrorResponse(500, err.empty() ? "ListChildrenOrdered failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : rows) {
          resp["rows"].push_back(BlockWithPropertiesToJson(row));
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getBlock")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto block_id = params.value("block_id", "");
        if (block_id.empty())
        {
          callback->Failure(400, "workspace.getBlock: missing block_id");
          return true;
        }
        auto future = worker->Post([block_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto row = api.GetBlock(block_id, &err);
        if (!row) {
          if (err.empty()) {
            return ErrorResponse(404, "block not found");
          }
          return ErrorResponse(500, err);
        }
        const auto row_json = BlockWithPropertiesToJson(*row);
        nlohmann::json resp;
        resp["ok"] = true;
        resp["block"] = row_json["block"];
        resp["properties"] = row_json["properties"];
        resp["updated_at"] = row->block.updated_at_ms;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.createChildBlock")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto parent_id = params.value("parent_id", "");
        const auto type = params.value("type", "");
        if (parent_id.empty() || type.empty())
        {
          callback->Failure(400, "workspace.createChildBlock: missing parent_id or type");
          return true;
        }
        aw::store::PropertyMap props;
        if (params.contains("props") && !params.at("props").is_null())
        {
          std::string parse_err;
          if (!ParsePropertyMap(params.at("props"), &props, &parse_err))
          {
            callback->Failure(400, parse_err.c_str());
            return true;
          }
        }
        int insert_index = params.value("insert_index", -1);
        auto future = worker->Post([parent_id, type, props, insert_index](
                                       aw::store::StoreApi &api)
                                   {
        std::string err;
        std::string block_id;
        if (!api.CreateChildBlock(parent_id, type, props, insert_index, &block_id, &err)) {
          return ErrorResponse(500, err.empty() ? "CreateChildBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["block_id"] = block_id;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.moveChildBlock")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto parent_id = params.value("parent_id", "");
        const auto block_id = params.value("block_id", "");
        if (parent_id.empty() || block_id.empty())
        {
          callback->Failure(400, "workspace.moveChildBlock: missing parent_id or block_id");
          return true;
        }
        const int new_index = params.value("new_index", -1);
        auto future = worker->Post([parent_id, block_id, new_index](
                                       aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.MoveChildBlock(parent_id, block_id, new_index, &err)) {
          return ErrorResponse(500, err.empty() ? "MoveChildBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.updateBlock")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto block_id = params.value("block_id", "");
        if (block_id.empty())
        {
          callback->Failure(400, "workspace.updateBlock: missing block_id");
          return true;
        }
        aw::store::PropertyMap props;
        if (params.contains("patch") && !params.at("patch").is_null())
        {
          std::string parse_err;
          if (!ParsePropertyMap(params.at("patch"), &props, &parse_err))
          {
            callback->Failure(400, parse_err.c_str());
            return true;
          }
        }
        auto future = worker->Post([block_id, props](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.UpdateBlockProps(block_id, props, &err)) {
          return ErrorResponse(500, err.empty() ? "UpdateBlockProps failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.deleteBlock")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto block_id = params.value("block_id", "");
        if (block_id.empty())
        {
          callback->Failure(400, "workspace.deleteBlock: missing block_id");
          return true;
        }
        const bool cascade = params.value("cascade", true);
        auto future = worker->Post([block_id, cascade](aw::store::StoreApi &api)
                                   {
        std::string err;
        if (!api.DeleteBlock(block_id, cascade, &err)) {
          return ErrorResponse(500, err.empty() ? "DeleteBlock failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.reindex")
      {
        const bool from_beginning = params.value("from_beginning", false);
        main_window_->RequestLogReindex(from_beginning);
        nlohmann::json resp;
        resp["ok"] = true;
        resp["requested"] = true;
        resp["from_beginning"] = from_beginning;
        callback->Success(aw::util::DumpCanonical(resp));
        return true;
      }

      if (method == "workspace.reindexLogs")
      {
        const bool from_beginning = params.value("from_beginning", false);

        nlohmann::json details;
        details["from_beginning"] = from_beginning;
        aw::integrations::LogIndexerStatus before;
        const bool have_before = main_window_->GetLogIndexerStatus(&before);
        if (have_before)
        {
          details["before"] = {{"state", before.state},
                               {"last_index_time", before.last_index_time_ms},
                               {"last_offset", before.last_offset},
                               {"last_error", before.last_error}};
        }

        const auto op_id =
            main_window_->op_manager().Start("reindex", "Reindex requested", details);

        spdlog::info("ReindexLogs request received op_id={} from_beginning={}", op_id,
                     from_beginning ? "true" : "false");

        spdlog::info("UI_OP_START kind=reindex op_id={} from_beginning={}", op_id,
                     from_beginning ? "true" : "false");
        audit::GlobalActionLog().Append(nlohmann::json{
            {"ts", NowIsoUtc()},
            {"level", "audit"},
            {"kind", "log_reindex_requested"},
            {"run_id", "ui"},
            {"origin", ""},
            {"url", ""},
            {"adapter_id", ""},
            {"state_id", ""},
            {"payload", {{"op_id", op_id}, {"from_beginning", from_beginning}}}});

        // Always attempt the kick; failures are reflected in op status.
        main_window_->RequestLogReindex(from_beginning);
        main_window_->op_manager().UpdateMessage(op_id, "Indexer kicked; waiting for tick...");

        std::thread([main_window = main_window_, op_id, have_before, before]()
                    {
          spdlog::info("ReindexLogs started op_id={}", op_id);
          const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
          int64_t baseline = have_before ? before.last_index_time_ms : 0;
          while (std::chrono::steady_clock::now() < deadline)
          {
            aw::integrations::LogIndexerStatus now;
            if (!main_window->GetLogIndexerStatus(&now))
            {
              spdlog::error("ReindexLogs failed op_id={} error=log indexer not ready", op_id);
              main_window->op_manager().Fail(op_id, 409, "log indexer not ready",
                                             "Reindex failed");
              return;
            }
            if (!now.last_error.empty() && now.state == "error")
            {
              spdlog::error("ReindexLogs failed op_id={} error={}", op_id, now.last_error);
              main_window->op_manager().Fail(op_id, 500, now.last_error,
                                             "Reindex failed",
                                             {{"indexer", {{"state", now.state},
                                                          {"last_error", now.last_error}}}});
              return;
            }
            if (baseline == 0 || now.last_index_time_ms > baseline)
            {
              spdlog::info("ReindexLogs completed op_id={} state={} last_offset={}", op_id,
                           now.state, now.last_offset);
              main_window->op_manager().Succeed(op_id, "Reindex accepted",
                                                {{"indexer", {{"state", now.state},
                                                             {"last_index_time", now.last_index_time_ms},
                                                             {"last_offset", now.last_offset},
                                                             {"last_error", now.last_error}}}});
              return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
          }

          spdlog::error("ReindexLogs failed op_id={} error=timeout waiting for indexer tick", op_id);
          main_window->op_manager().Fail(op_id, 504, "timeout waiting for indexer tick",
                                         "Reindex timeout"); })
            .detach();

        nlohmann::json resp;
        resp["ok"] = true;
        resp["op_id"] = op_id;
        callback->Success(aw::util::DumpCanonical(resp));
        return true;
      }

      if (method == "workspace.getOpStatus")
      {
        const auto op_id = params.value("op_id", "");
        if (op_id.empty())
        {
          callback->Failure(400, "workspace.getOpStatus: missing op_id");
          return true;
        }
        const auto st = main_window_->op_manager().Get(op_id);
        if (!st)
        {
          callback->Failure(404, "operation not found");
          return true;
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["op_id"] = st->op_id;
        resp["kind"] = st->kind;
        resp["state"] = st->state;
        resp["started_at_ms"] = st->started_at_ms;
        resp["updated_at_ms"] = st->updated_at_ms;
        resp["ended_at_ms"] = st->ended_at_ms;
        resp["message"] = st->message;
        resp["details"] = st->details;
        resp["error_code"] = st->error_code;
        resp["error"] = st->error;
        callback->Success(aw::util::DumpCanonical(resp));
        return true;
      }

      if (method == "workspace.getIndexerStatus")
      {
        aw::integrations::LogIndexerStatus status;
        if (!main_window_->GetLogIndexerStatus(&status))
        {
          callback->Failure(409, "log indexer not ready");
          return true;
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["state"] = status.state;
        resp["last_index_time"] = status.last_index_time_ms;
        resp["last_offset"] = status.last_offset;
        resp["last_error"] = status.last_error;
        callback->Success(aw::util::DumpCanonical(resp));
        return true;
      }

      if (method == "workspace.queryRuns")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        aw::store::RunQueryParams query;
        const auto status = params.value("status", "");
        if (!status.empty())
        {
          query.status = status;
        }
        const auto origin = params.value("origin", "");
        if (!origin.empty())
        {
          query.origin = origin;
        }
        int limit = params.value("limit", 50);
        if (limit <= 0)
          limit = 50;
        if (limit > 200)
          limit = 200;
        query.limit = limit;
        if (params.contains("cursor") && !params.at("cursor").is_null())
        {
          std::string cursor_err;
          const auto cursor = ParseRunCursor(params.at("cursor"), &cursor_err);
          if (!cursor)
          {
            callback->Failure(400, cursor_err.c_str());
            return true;
          }
          query.cursor = *cursor;
        }

        auto future = worker->Post([query](aw::store::StoreApi &api)
                                   {
        aw::store::RunQueryResult result;
        std::string err;
        if (!api.QueryRuns(query, &result, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryRuns failed" : err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["rows"] = nlohmann::json::array();
        for (const auto& row : result.rows) {
          resp["rows"].push_back(RunSummaryToJson(row));
        }
        if (result.next_cursor) {
          resp["next_cursor"] = RunCursorToJson(*result.next_cursor);
        } else {
          resp["next_cursor"] = nullptr;
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getRunDetail")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto run_id = params.value("run_id", "");
        if (run_id.empty())
        {
          callback->Failure(400, "workspace.getRunDetail: missing run_id");
          return true;
        }
        int limit = params.value("events_limit", 100);
        if (limit <= 0)
          limit = 100;
        if (limit > 500)
          limit = 500;
        std::optional<aw::store::LogEventQueryCursor> cursor;
        if (params.contains("events_cursor") && !params.at("events_cursor").is_null())
        {
          std::string cursor_err;
          cursor = ParseEventCursor(params.at("events_cursor"), &cursor_err);
          if (!cursor)
          {
            callback->Failure(400, cursor_err.c_str());
            return true;
          }
        }

        auto future = worker->Post([run_id, limit, cursor](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto run = api.GetBlock(run_id, &err);
        if (!run) {
          if (err.empty()) {
            return ErrorResponse(404, "run not found");
          }
          return ErrorResponse(500, err);
        }

        std::vector<aw::store::RelationRow> rels;
        if (!api.ListRelationsFrom(run_id, "run_rebuild", &rels, &err)) {
          return ErrorResponse(500, err.empty() ? "ListRelationsFrom failed" : err);
        }

        std::vector<aw::store::BlockWithProperties> rebuilds;
        rebuilds.reserve(rels.size());
        for (const auto& rel : rels) {
          const auto rebuild = api.GetBlock(rel.to_id, &err);
          if (!rebuild) {
            if (!err.empty()) {
              return ErrorResponse(500, err);
            }
            continue;
          }
          rebuilds.push_back(*rebuild);
        }
        std::sort(rebuilds.begin(), rebuilds.end(),
                  [](const aw::store::BlockWithProperties& a,
                     const aw::store::BlockWithProperties& b) {
                    if (a.block.updated_at_ms != b.block.updated_at_ms) {
                      return a.block.updated_at_ms > b.block.updated_at_ms;
                    }
                    return a.block.id > b.block.id;
                  });

        aw::store::LogEventQueryParams events_params;
        events_params.run_id = run_id;
        events_params.limit = limit;
        events_params.cursor = cursor;
        aw::store::LogEventQueryResult events;
        if (!api.QueryLogEventsByRun(events_params, &events, &err)) {
          return ErrorResponse(500, err.empty() ? "QueryLogEventsByRun failed" : err);
        }

        nlohmann::json resp;
        resp["ok"] = true;
        resp["run"] = BlockWithPropertiesToJson(*run);
        resp["rebuilds"] = nlohmann::json::array();
        for (const auto& rebuild : rebuilds) {
          resp["rebuilds"].push_back(BlockWithPropertiesToJson(rebuild));
        }
        resp["events"] = nlohmann::json::array();
        for (const auto& event_row : events.rows) {
          resp["events"].push_back(LogEventRowToJson(event_row));
        }
        if (events.next_cursor) {
          resp["events_next_cursor"] = EventCursorToJson(*events.next_cursor);
        } else {
          resp["events_next_cursor"] = nullptr;
        }
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "workspace.getLogEventPayload")
      {
        auto worker = main_window_->store_worker();
        if (!worker)
        {
          callback->Failure(409, "store worker not ready");
          return true;
        }
        const auto event_id = params.value("event_id", "");
        if (event_id.empty())
        {
          callback->Failure(400, "workspace.getLogEventPayload: missing event_id");
          return true;
        }

        auto future = worker->Post([event_id](aw::store::StoreApi &api)
                                   {
        std::string err;
        const auto payload = aw::integrations::FetchLogEventPayload(api, event_id, &err);
        if (!payload) {
          if (err.empty()) {
            return ErrorResponse(404, "event not found");
          }
          return ErrorResponse(500, err);
        }
        nlohmann::json resp;
        resp["ok"] = true;
        resp["meta"] = LogEventRowToJson(payload->meta);
        resp["payload"] = payload->payload;
        return OkResponse(resp); });
        StartAsyncResponse(callback, std::move(future));
        return true;
      }

      if (method == "runAdapter")
      {
        const auto pane_id = SelectLivePaneId(main_window_, params);
        const auto web = GetLiveBrowser(main_window_, pane_id);
        const auto devtools = GetLiveDevTools(main_window_, pane_id);
        if (!web || !devtools)
        {
          callback->Failure(409, "web browser not ready");
          return true;
        }

        const auto adapter_id = params.value("adapter_id", "demo-site");
        const auto start_url =
            params.value("start_url", web->GetMainFrame()->GetURL().ToString());

        auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");
        auto runtime = std::make_shared<adapters::AdapterRuntime>(
            store, web, devtools, &main_window_->risk_policy());

        runtime->Run(adapter_id, start_url,
                     [callback, store, runtime](const adapters::RunResult &r)
                     {
                       nlohmann::json resp;
                       resp["ok"] = r.ok;
                       resp["error"] = r.error;
                       resp["payload"] = r.payload.is_null() ? nlohmann::json::object() : r.payload;
                       callback->Success(resp.dump());
                     });
        return true;
      }

      if (method == "rebuildAdapter")
      {
        const auto pane_id = SelectLivePaneId(main_window_, params);
        const auto web = GetLiveBrowser(main_window_, pane_id);
        const auto devtools = GetLiveDevTools(main_window_, pane_id);
        if (!web || !devtools)
        {
          callback->Failure(409, "web browser not ready");
          return true;
        }

        const auto adapter_id = params.value("adapter_id", "");
        const auto element_name = params.value("element_name", "");
        const auto chosen_role = params.value("role", "");
        const auto chosen_name = params.value("name", "");
        const auto start_url =
            params.value("start_url", web->GetMainFrame()->GetURL().ToString());

        if (adapter_id.empty() || element_name.empty() || chosen_role.empty() ||
            chosen_name.empty())
        {
          callback->Failure(400, "rebuildAdapter: missing adapter_id/element_name/role/name");
          return true;
        }

        auto store = std::make_shared<adapters::AdapterStore>(util::GetAppDataDir() / "adapters");

        const std::string current_url = web->GetMainFrame()->GetURL().ToString();
        std::string title;
        if (main_window_->live_manager())
        {
          const auto state = main_window_->live_manager()->GetState(pane_id);
          if (state)
          {
            title = state->title;
          }
        }

        devtools->Execute(
            "Accessibility.getFullAXTree", nlohmann::json::object(),
            [callback, store, web, devtools, current_url, title, adapter_id, element_name,
             chosen_role, chosen_name, start_url, this](bool ok, const nlohmann::json &payload,
                                                        const std::string &error)
            {
              if (!ok)
              {
                callback->Failure(500, error.c_str());
                return;
              }

              const auto snapshot = bridge::BuildSnapshotFromAxTree(current_url, title, payload);

              std::string load_err;
              auto spec_opt = store->Load(adapter_id, &load_err);
              if (!spec_opt)
              {
                callback->Failure(404, ("adapter not found: " + load_err).c_str());
                return;
              }

              auto spec = std::move(*spec_opt);
              spec.match.origin = snapshot.origin;
              spec.fingerprint.method = "ax_tree_hash";
              spec.fingerprint.hash = snapshot.ax_tree_hash;
              spec.fingerprint.parts = adapters::ComputeFingerprintParts(snapshot);

              bool updated = false;
              for (auto &st : spec.states)
              {
                for (auto &el : st.elements)
                {
                  if (el.name != element_name)
                    continue;
                  adapters::Locator ax;
                  ax.type = "ax";
                  ax.ax = adapters::LocatorAx{.role = chosen_role, .name = chosen_name};
                  adapters::Locator text;
                  text.type = "text";
                  text.text = adapters::LocatorText{.contains = chosen_name};
                  el.locators.insert(el.locators.begin(), std::move(text));
                  el.locators.insert(el.locators.begin(), std::move(ax));
                  updated = true;
                }
              }

              if (!updated)
              {
                callback->Failure(404, "element not found in adapter");
                return;
              }

              std::string save_err;
              if (!store->Save(spec, &save_err))
              {
                callback->Failure(500, ("failed to save adapter: " + save_err).c_str());
                return;
              }

              audit::GlobalActionLog().Append(nlohmann::json{
                  {"ts", NowIsoUtc()},
                  {"level", "audit"},
                  {"kind", "rebuild_apply"},
                  {"run_id", "ui"},
                  {"origin", snapshot.origin},
                  {"url", snapshot.url},
                  {"adapter_id", adapter_id},
                  {"state_id", ""},
                  {"payload",
                   {{"element_name", element_name},
                    {"role", chosen_role},
                    {"name", chosen_name},
                    {"new_fingerprint", snapshot.ax_tree_hash}}}});

              auto runtime = std::make_shared<adapters::AdapterRuntime>(
                  store, web, devtools, &main_window_->risk_policy());
              runtime->Run(adapter_id, start_url,
                           [callback, runtime, store](const adapters::RunResult &r)
                           {
                             nlohmann::json resp;
                             resp["ok"] = r.ok;
                             resp["error"] = r.error;
                             resp["payload"] =
                                 r.payload.is_null() ? nlohmann::json::object() : r.payload;
                             callback->Success(resp.dump());
                           });
            });
        return true;
      }

      callback->Failure(404, ("unknown method: " + method).c_str());
      return true;
    }
    catch (const std::exception &e)
    {
      spdlog::warn("IPC parse/dispatch failed: {}", e.what());
      callback->Failure(400, e.what());
      return true;
    }
  }

  void IpcRouter::OnQueryCanceled(CefRefPtr<CefBrowser> /*browser*/,
                                  CefRefPtr<CefFrame> /*frame*/,
                                  int64_t /*query_id*/) {}

} // namespace aw


#include "cef-shell/ipc_share_template_handler.h"

#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "cef-shell/ipc_handler_support.h"
#include "cef-shell/win/main_window.h"
#include "audit/action_log.h"
#include "contracts/asset_manifest.h"
#include "contracts/envelope.h"
#include "contracts/template_release_manifest.h"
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

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key)
    {
      if (!input.contains(key) || input.at(key).is_null() || !input.at(key).is_string())
      {
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

    std::string BuildShareCommandEnvelopeJson(const std::string &command_name,
                                              nlohmann::json payload,
                                              nlohmann::json context,
                                              nlohmann::json target,
                                              std::optional<std::string> correlation_id,
                                              std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", command_name},
          {"command_plane", "domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "command",
          command_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "cmd");
      const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", "share"},
          {"kind", "share.command"},
          {"run_id", "share_command_api"},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
      return util::DumpCanonical(envelope_json);
    }

    IpcResponse BuildShareQueryEnvelopeResponse(const std::string &query_name,
                                                nlohmann::json payload,
                                                nlohmann::json context,
                                                nlohmann::json target,
                                                std::optional<std::string> correlation_id,
                                                std::optional<std::string> trace_id)
    {
      nlohmann::json meta = nlohmann::json{
          {"source_method", query_name},
          {"query_plane", "domain"},
      };
      if (trace_id && !trace_id->empty())
      {
        meta["trace_id"] = *trace_id;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "query",
          query_name,
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::nullopt,
          "qry");
      return OkResponse(aw::engine::contracts::EnvelopeToJson(envelope));
    }

    class CommandEnvelopeCallback final : public CefMessageRouterBrowserSide::Callback
    {
    public:
      CommandEnvelopeCallback(CefRefPtr<CefMessageRouterBrowserSide::Callback> inner,
                              std::string command_name,
                              nlohmann::json context,
                              nlohmann::json target,
                              std::optional<std::string> correlation_id,
                              std::optional<std::string> trace_id)
          : inner_(std::move(inner)),
            command_name_(std::move(command_name)),
            context_(std::move(context)),
            target_(std::move(target)),
            correlation_id_(std::move(correlation_id)),
            trace_id_(std::move(trace_id))
      {
      }

      void Success(const CefString &response) override
      {
        nlohmann::json payload = nlohmann::json::object();
        try
        {
          payload = util::ParseJsonOrThrow(response.ToString());
        }
        catch (...)
        {
          payload = nlohmann::json{{"ok", true}, {"result", response.ToString()}};
        }
        if (!payload.is_object())
        {
          payload = nlohmann::json{{"ok", true}, {"result", payload}};
        }
        if (!payload.contains("ok"))
        {
          payload["ok"] = true;
        }
        inner_->Success(BuildShareCommandEnvelopeJson(
                            command_name_,
                            std::move(payload),
                            context_,
                            target_,
                            correlation_id_,
                            trace_id_)
                            .c_str());
      }

      void Success(const void *data, size_t size) override
      {
        inner_->Success(data, size);
      }

      void Failure(int error_code, const CefString &error_message) override
      {
        inner_->Success(BuildShareCommandEnvelopeJson(
                            command_name_,
                            nlohmann::json{
                                {"ok", false},
                                {"error_code", error_code},
                                {"error", error_message.ToString()},
                            },
                            context_,
                            target_,
                            correlation_id_,
                            trace_id_)
                            .c_str());
      }

    private:
      CefRefPtr<CefMessageRouterBrowserSide::Callback> inner_;
      std::string command_name_;
      nlohmann::json context_;
      nlohmann::json target_;
      std::optional<std::string> correlation_id_;
      std::optional<std::string> trace_id_;

      IMPLEMENT_REFCOUNTING(CommandEnvelopeCallback);
    };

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
      std::string template_kind;
      std::string template_promotion_state;
      std::optional<std::string> source_asset_ref;
      std::optional<std::string> source_revision_ref;
      std::optional<std::string> source_workspace_ref;
      std::vector<std::string> narrative_refs;

      const auto manifest_path = folder / "manifest.json";
      if (auto manifest_text = ReadTextFile(manifest_path))
      {
        try
        {
          auto manifest = util::ParseJsonStrict(*manifest_text);
          aw::engine::contracts::TemplateReleaseManifest release_manifest;
          std::string release_error;
          if (aw::engine::contracts::ParseTemplateReleaseManifest(manifest, &release_manifest, &release_error))
          {
            name = release_manifest.name;
            description = release_manifest.description.value_or("");
            tab_count = release_manifest.tab_count;
            pane_count = release_manifest.pane_count;
            template_kind = release_manifest.template_kind;
            template_promotion_state =
                std::string(aw::engine::contracts::TemplatePromotionStateToString(
                    release_manifest.template_promotion_state));
            source_asset_ref = release_manifest.source_asset_ref;
            source_revision_ref = release_manifest.source_revision_ref;
            source_workspace_ref = release_manifest.source_workspace_ref;
            narrative_refs = release_manifest.narrative_refs;
            include_urls = release_manifest.included.urls;
            include_scroll = release_manifest.included.scroll;
            include_screenshot = release_manifest.included.screenshot;
            include_mhtml = release_manifest.included.mhtml;
          }
          else if (manifest.is_object())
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
      if (!template_kind.empty())
      {
        entry["template_kind"] = template_kind;
      }
      if (!template_promotion_state.empty())
      {
        entry["template_promotion_state"] = template_promotion_state;
      }
      if (source_asset_ref)
      {
        entry["source_asset_ref"] = *source_asset_ref;
      }
      if (source_revision_ref)
      {
        entry["source_revision_ref"] = *source_revision_ref;
      }
      if (source_workspace_ref)
      {
        entry["source_workspace_ref"] = *source_workspace_ref;
      }
      if (!narrative_refs.empty())
      {
        entry["narrative_refs"] = narrative_refs;
      }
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
    const auto correlation_id = OptionalString(params, "correlation_id");
    const auto trace_id = OptionalString(params, "trace_id");

    if (method == "share.exportTemplateSafe")
    {
      integrations::TemplateExportParams opts;
      const auto workspace_id = params.value("workspace_id", "");
      if (workspace_id.empty())
      {
        callback->Success(BuildShareCommandEnvelopeJson(
                              "share.exportTemplateSafe",
                              nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "share.exportTemplateSafe: missing workspace_id"}},
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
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
      if (params.contains("source_asset_ref") && params.at("source_asset_ref").is_string())
      {
        opts.source_asset_ref = params.at("source_asset_ref").get<std::string>();
      }
      if (params.contains("source_revision_ref") && params.at("source_revision_ref").is_string())
      {
        opts.source_revision_ref = params.at("source_revision_ref").get<std::string>();
      }
      if (params.contains("source_workspace_ref") && params.at("source_workspace_ref").is_string())
      {
        opts.source_workspace_ref = params.at("source_workspace_ref").get<std::string>();
      }
      if (params.contains("template_promotion_state") && params.at("template_promotion_state").is_string())
      {
        aw::engine::contracts::TemplatePromotionState promotion_state;
        if (!aw::engine::contracts::TryParseTemplatePromotionState(
                params.at("template_promotion_state").get<std::string>(),
                &promotion_state))
        {
          callback->Success(BuildShareCommandEnvelopeJson(
                                "share.exportTemplateSafe",
                                nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "share.exportTemplateSafe: invalid template_promotion_state"}},
                                nlohmann::json{{"workspace_id", workspace_id}},
                                nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
                                correlation_id,
                                trace_id)
                                .c_str());
          return true;
        }
        opts.template_promotion_state = promotion_state;
      }
      opts.include_urls = params.value("include_urls", false);
      opts.include_scroll = params.value("include_scroll", false);
      opts.include_screenshot = params.value("include_screenshot", false);
      opts.include_mhtml = params.value("include_mhtml", false);
      auto future = std::async(std::launch::async, [opts, workspace_id, correlation_id, trace_id]()
                               {
        auto result = integrations::ExportTemplateSafe(opts);
        if (!result.ok) {
          return OkResponse(aw::util::ParseJsonOrThrow(BuildShareCommandEnvelopeJson(
              "share.exportTemplateSafe",
              nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", result.error.empty() ? "export failed" : result.error}},
              nlohmann::json{{"workspace_id", workspace_id}},
              nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
              correlation_id,
              trace_id)));
        }
        return OkResponse(aw::util::ParseJsonOrThrow(BuildShareCommandEnvelopeJson(
            "share.exportTemplateSafe",
            nlohmann::json{
                {"ok", true},
                {"output_dir", result.output_dir.string()},
                {"zip_path", result.zip_path.string()},
                {"path", result.zip_path.string()},
                {"readme_path", result.readme_path.string()},
                {"share_card_path", result.share_card_path.string()},
                {"share_card_text", result.share_card_text},
                {"source_asset_ref", result.manifest.value("source_asset_ref", nlohmann::json(nullptr))},
                {"source_revision_ref", result.manifest.value("source_revision_ref", nlohmann::json(nullptr))},
                {"source_workspace_ref", result.manifest.value("source_workspace_ref", nlohmann::json(nullptr))},
                {"template_promotion_state", result.manifest.value("template_promotion_state", nlohmann::json(nullptr))},
            },
            nlohmann::json{{"workspace_id", workspace_id}},
            nlohmann::json{{"entity_type", "workspace"}, {"entity_id", workspace_id}},
            correlation_id,
            trace_id))); });
      StartAsyncResponse(callback, std::move(future), IpcAsyncDeps{});
      return true;
    }

    if (method == "share.importTemplateSafe")
    {
      const auto zip_path = params.value("zip_path", "");
      if (zip_path.empty())
      {
        callback->Success(BuildShareCommandEnvelopeJson(
                              "share.importTemplateSafe",
                              nlohmann::json{{"ok", false}, {"error_code", 400}, {"error", "share.importTemplateSafe: missing zip_path"}},
                              nlohmann::json::object(),
                              nlohmann::json{{"entity_type", "share_bundle"}, {"entity_id", nullptr}},
                              correlation_id,
                              trace_id)
                              .c_str());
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
          spdlog::warn("share.importTemplateSafe: env overwrite policy requested but v1 forces copy");
        }
      std::thread([callback, opts, deps, correlation_id, trace_id, zip_path]() mutable
                  {
        auto result = integrations::ImportTemplateSafe(opts);
        deps.post_to_ui([callback,
                         main_window = deps.main_window,
                         result = std::move(result),
                         correlation_id,
                         trace_id,
                         zip_path]() mutable {
          if (main_window) {
            main_window->RestartStoreWorker();
            main_window->PrimeLogIndexStateToEnd();
          }
          if (!result.ok) {
            callback->Success(BuildShareCommandEnvelopeJson(
                                  "share.importTemplateSafe",
                                  nlohmann::json{{"ok", false}, {"error_code", 500}, {"error", result.error.empty() ? "import failed" : result.error}},
                                  nlohmann::json{{"zip_path", zip_path}},
                                  nlohmann::json{{"entity_type", "share_bundle"}, {"entity_id", zip_path}},
                                  correlation_id,
                                  trace_id)
                                  .c_str());
            return;
          }
          callback->Success(BuildShareCommandEnvelopeJson(
                                "share.importTemplateSafe",
                                nlohmann::json{
                                    {"ok", true},
                                    {"workspace_id", result.workspace_id},
                                    {"workspace_root", result.workspace_root.string()},
                                    {"imported_content_types", result.imported_content_types},
                                    {"source_asset_ref", result.source_asset_ref ? nlohmann::json(*result.source_asset_ref) : nlohmann::json(nullptr)},
                                    {"source_revision_ref", result.source_revision_ref ? nlohmann::json(*result.source_revision_ref) : nlohmann::json(nullptr)},
                                    {"source_workspace_ref", result.source_workspace_ref ? nlohmann::json(*result.source_workspace_ref) : nlohmann::json(nullptr)},
                                    {"template_promotion_state", result.template_promotion_state ? nlohmann::json(*result.template_promotion_state) : nlohmann::json(nullptr)},
                                    {"env_conflict_policy_applied", "copy"},
                                },
                                nlohmann::json{{"zip_path", zip_path}},
                                nlohmann::json{{"entity_type", "share_bundle"}, {"entity_id", zip_path}},
                                correlation_id,
                                trace_id)
                                .c_str());
        }); })
          .detach();
      return true;
    }

    if (method == "share.templates.list")
    {
      auto future = std::async(std::launch::async, [correlation_id, trace_id]()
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
          return BuildShareQueryEnvelopeResponse(
              "share.templates.list",
              std::move(resp),
              nlohmann::json::object(),
              nlohmann::json{{"entity_type", "template_registry"}, {"entity_id", "workspace"}},
              correlation_id,
              trace_id); });
      StartAsyncResponse(callback, std::move(future), IpcAsyncDeps{});
      return true;
    }

    return false;
  }

} // namespace aw

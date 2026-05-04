#include "runner-common/share_selfcheck.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "integrations/template_share.h"
#include "integrations/workspace_snapshot.h"
#include "runner-common/runner_support.h"
#include "runner-common/selfcheck_projection_support.h"
#include "runner-common/share_selfcheck_support.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json_canon.h"
#include "util/time_utils.h"

namespace aw::runner::shared
{
  namespace
  {
    constexpr char kShareWorkspacePanelId[] = "panel_web_main";
    constexpr char kShareWorkspaceWebPanelId[] = "web_panel_main";

    std::string NowIsoUtcForLog()
    {
      using namespace std::chrono;
      const auto now = system_clock::now();
      const auto now_t = system_clock::to_time_t(now);

      std::tm tm{};
      aw::util::UtcTime(now_t, &tm);

      char buf[32];
      strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

      const auto ms = duration_cast<milliseconds>(now.time_since_epoch()).count() % 1000;
      char out[40];
      snprintf(out, sizeof(out), "%s.%03lldZ", buf, static_cast<long long>(ms));
      return out;
    }

    nlohmann::json BuildShareSelfcheckLayoutState()
    {
      constexpr double kDefaultRatio = 0.35;
      nlohmann::json layout;
      layout["layout_version"] = "0.1";
      layout["split_ratio"] = kDefaultRatio;
      layout["panel_assignments"] = nlohmann::json::object(
          {{kShareWorkspacePanelId, kShareWorkspaceWebPanelId}});
      layout["active_panel_id"] = kShareWorkspacePanelId;
      layout["focus_panel_id"] = kShareWorkspacePanelId;
      return layout;
    }

    nlohmann::json BuildShareSelfcheckPayload(const std::string &kind,
                                              const std::string &reason)
    {
      nlohmann::json payload;
      payload["snapshot_version"] = "0.1";
      payload["created_at_ms"] = aw::runner::NowUnixMs();
      payload["kind"] = kind;
      payload["reason"] = reason;
      payload["workspace_id"] = aw::integrations::kWorkspaceRootBlockId;
      payload["layout"] = BuildShareSelfcheckLayoutState();

      nlohmann::json web_state;
      web_state["block_id"] = kShareWorkspaceWebPanelId;
      web_state["url"] = "http://localhost/selfcheck";
      web_state["scroll_ratio"] = 0.0;
      web_state["captured_at_ms"] = aw::runner::NowUnixMs();
      web_state["errors"] = nlohmann::json::array({"selfcheck"});
      payload["web_states"] = nlohmann::json::array({web_state});
      return payload;
    }

    struct ShareSelfcheckOutput
    {
      bool ok = false;
      std::string report;
      std::string error;
    };
  }

  bool RunShareSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                         std::string *report,
                         std::string *error)
  {
    ShareSelfcheckOutput result;
    struct CheckItem
    {
      std::string name;
      bool ok = false;
      std::string detail;
    };
    std::vector<CheckItem> checks;
    std::vector<std::string> report_lines;
    std::filesystem::path export_root;
    std::filesystem::path export_zip;
    std::filesystem::path export_readme;
    std::filesystem::path export_share_card;
    std::string imported_workspace_id;
    size_t expected_tabs = 0;
    size_t expected_panes = 0;
    size_t expected_workspace_snapshots = 0;
    size_t expected_pane_snapshots = 0;

    auto fail = [&](const std::string &msg)
    { throw std::runtime_error(msg); };
    auto record_check = [&](const std::string &name, bool ok,
                            const std::string &detail)
    {
      checks.push_back({name, ok, detail});
      if (!ok)
      {
        fail(name + ": " + detail);
      }
    };

    auto read_layout = [&](const std::filesystem::path &root,
                           nlohmann::json *out_json,
                           std::string *out_err) -> bool
    {
      auto layout_path = root / "share_staging" / "contents" / "workspace" / "layout.json";
      std::error_code path_ec;
      if (!std::filesystem::exists(layout_path, path_ec))
      {
        layout_path = root / "template_staging" / "layout.json";
      }
      std::string text;
      if (!ShareReadFileToString(layout_path, &text, out_err))
      {
        return false;
      }
      try
      {
        *out_json = aw::util::ParseJsonStrict(text);
      }
      catch (const std::exception &e)
      {
        if (out_err)
        {
          *out_err = e.what();
        }
        return false;
      }
      return true;
    };

    auto layout_has_field = [&](const nlohmann::json &layout,
                                const char *field) -> bool
    {
      if (!layout.is_object())
      {
        return false;
      }
      if (!layout.contains("tabs") || !layout.at("tabs").is_array())
      {
        return false;
      }
      for (const auto &tab : layout.at("tabs"))
      {
        if (tab.is_object() && tab.contains(field))
        {
          return true;
        }
      }
      return false;
    };

    auto layout_urls_sanitized = [&](const nlohmann::json &layout,
                                     std::string *bad_url) -> bool
    {
      if (!layout.is_object())
      {
        return true;
      }
      if (!layout.contains("tabs") || !layout.at("tabs").is_array())
      {
        return true;
      }
      for (const auto &tab : layout.at("tabs"))
      {
        if (!tab.is_object())
        {
          continue;
        }
        const auto url = tab.value("url_last", "");
        if (!url.empty() && ShareFindUrlWithQueryHash(url, bad_url))
        {
          return false;
        }
      }
      return true;
    };

    auto manifest_has_content_type = [&](const nlohmann::json &manifest,
                                         const std::string &type) -> bool
    {
      if (!manifest.is_object() || !manifest.contains("contents") ||
          !manifest.at("contents").is_array())
      {
        return false;
      }
      for (const auto &entry : manifest.at("contents"))
      {
        if (!entry.is_object())
        {
          continue;
        }
        if (entry.value("type", "") == type)
        {
          return true;
        }
      }
      return false;
    };

    auto locate_repo_root = [&]() -> std::optional<std::filesystem::path>
    {
      std::error_code ec;
      auto candidate = std::filesystem::current_path(ec);
      if (ec)
      {
        return std::nullopt;
      }
      for (int depth = 0; depth < 8; ++depth)
      {
        if (std::filesystem::exists(candidate / "CMakeLists.txt", ec) &&
            std::filesystem::exists(candidate / "templates", ec))
        {
          return candidate;
        }
        if (!candidate.has_parent_path())
        {
          break;
        }
        candidate = candidate.parent_path();
      }
      return std::nullopt;
    };

    try
    {
      export_root = out_dir.value_or(aw::runner::MakeRunRoot(aw::runner::DefaultOutDir(), "share_selfcheck"));
      aw::util::EnsureDir(export_root);
      const auto appdata_root = export_root / "appdata";
      aw::util::EnsureDir(appdata_root);
      if (!aw::runner::SetAppDataForRun(appdata_root))
      {
        fail("failed to set APPDATA");
      }

      const auto appdata_dir = aw::util::GetAppDataDir();
      aw::store::StoreDb db(aw::store::StoreDbConfig{});
      const auto open = db.Open();
      if (!open.ok)
      {
        fail(open.error.empty() ? "failed to open workspace db" : open.error);
      }
      aw::store::StoreApi api(&db);

      std::string err;
      aw::store::WorkspaceRow workspace;
      if (!api.CreateWorkspace("Share selfcheck", std::nullopt, std::nullopt, true, &workspace, &err))
      {
        fail(err.empty() ? "CreateWorkspace failed" : err);
      }

      nlohmann::json scroll;
      scroll["x"] = 0.0;
      scroll["y"] = 120.0;
      scroll["ratio"] = 0.2;
      scroll["ts_utc"] = NowIsoUtcForLog();
      const std::string scroll_json = aw::util::DumpCanonical(scroll);

      SelfcheckPaneProjection pane1;
      if (!CreateSelfcheckPaneProjection(api, workspace.workspace_id, "share_selfcheck_a", "Selfcheck A",
                                         "https://example.com/path?query=1#hash", "#f97316", "offline_ready",
                                         std::optional<std::string>(scroll_json), std::nullopt,
                                         40, 40, 420, 280, 1, true, &pane1, &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection A failed" : err);
      }
      SelfcheckPaneProjection pane2;
      if (!CreateSelfcheckPaneProjection(api, workspace.workspace_id, "share_selfcheck_b", "Selfcheck B",
                                         "https://example.org/second?x=1#y", "#38bdf8", "unloaded",
                                         std::nullopt, std::nullopt,
                                         520, 120, 420, 280, 2, false, &pane2, &err))
      {
        fail(err.empty() ? "CreateSelfcheckPaneProjection B failed" : err);
      }

      expected_tabs = 2;
      expected_panes = 2;

      const auto offline_dir = aw::util::GetWorkspaceOfflineDir(workspace.workspace_id);
      aw::util::EnsureDir(offline_dir);
      const auto mhtml_path = offline_dir / (pane1.tab_id + ".mhtml");
      const auto png_path = offline_dir / (pane1.tab_id + ".png");
      std::string write_err;
      if (!ShareWriteTextFile(mhtml_path, "<html><body>Selfcheck</body></html>", &write_err))
      {
        fail(write_err);
      }
      {
        std::ofstream png_out(png_path, std::ios::binary | std::ios::trunc);
        const unsigned char header[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
        png_out.write(reinterpret_cast<const char *>(header), sizeof(header));
        if (!png_out)
        {
          fail("failed to write screenshot file");
        }
      }
      std::error_code size_ec;
      const auto mhtml_size = std::filesystem::file_size(mhtml_path, size_ec);
      const int64_t size_bytes = size_ec ? 0 : static_cast<int64_t>(mhtml_size);

      nlohmann::json artifacts = nlohmann::json::object();
      artifacts["mhtml_relpath"] = std::string("offline/") + pane1.tab_id + ".mhtml";
      artifacts["screenshot_relpath"] = std::string("offline/") + pane1.tab_id + ".png";
      artifacts["artifact_ts_utc"] = NowIsoUtcForLog();
      artifacts["size_bytes"] = size_bytes;
      artifacts["digest"] = "";

      auto pane1_node = api.GetDesktopNode(pane1.pane.node_id, &err);
      if (!pane1_node)
      {
        fail(err.empty() ? "GetDesktopNode failed" : err);
      }
      pane1_node->resume_state = "offline_ready";
      pane1_node->offline_artifacts_json = aw::util::DumpCanonical(artifacts);
      if (!api.UpsertDesktopNodeRow(*pane1_node, &err))
      {
        fail(err.empty() ? "UpsertDesktopNodeRow failed" : err);
      }
      pane1.resume_state = "offline_ready";
      pane1.offline_artifacts_json = pane1_node->offline_artifacts_json;

      aw::integrations::SnapshotCreateParams workspace_snapshot_params;
      workspace_snapshot_params.title = "Share Workspace Snapshot";
      workspace_snapshot_params.kind = "manual";
      workspace_snapshot_params.reason = "manual_freeze";
      workspace_snapshot_params.scope = "workspace";
      workspace_snapshot_params.scope_id = aw::integrations::kWorkspaceRootBlockId;
      workspace_snapshot_params.payload = BuildShareSelfcheckPayload("manual", "manual_freeze");
      aw::integrations::SnapshotRecord workspace_snapshot_record;
      if (!aw::integrations::CreateSnapshotBlock(api, workspace_snapshot_params, &workspace_snapshot_record, &err))
      {
        fail(err.empty() ? "CreateSnapshotBlock workspace failed" : err);
      }
      expected_workspace_snapshots = 1;

      aw::integrations::SnapshotCreateParams pane_snapshot_params;
      pane_snapshot_params.title = "Share Pane Snapshot";
      pane_snapshot_params.kind = "manual";
      pane_snapshot_params.reason = "manual_freeze";
      pane_snapshot_params.scope = "pane";
      pane_snapshot_params.scope_id = pane1.pane.node_id;
      pane_snapshot_params.payload = BuildPaneSelfcheckPayload(pane1);
      aw::integrations::SnapshotRecord pane_snapshot_record;
      if (!aw::integrations::CreateSnapshotBlock(api, pane_snapshot_params, &pane_snapshot_record, &err))
      {
        fail(err.empty() ? "CreateSnapshotBlock pane failed" : err);
      }
      expected_pane_snapshots = 1;

      const auto export_default_root = export_root / "export_default";
      aw::util::EnsureDir(export_default_root);
      aw::integrations::TemplateExportParams export_params;
      export_params.workspace_id = workspace.workspace_id;
      export_params.out_dir = export_default_root;
      export_params.name = "Selfcheck Template";
      export_params.description = "Share selfcheck";
      export_params.source_asset_ref = "graph.asset.share-selfcheck";
      export_params.source_revision_ref = "graph.asset.share-selfcheck.rev-001";
      export_params.source_workspace_ref = workspace.workspace_id;
      export_params.template_promotion_state = aw::engine::contracts::TemplatePromotionState::kPublished;

      const auto export_default = aw::integrations::ExportTemplateSafe(export_params);
      if (!export_default.ok)
      {
        fail(export_default.error.empty() ? "template export failed" : export_default.error);
      }

      std::error_code ec;
      export_zip = export_default.zip_path;
      export_readme = export_default.readme_path;
      export_share_card = export_default.share_card_path;
      const auto export_manifest = export_default.output_dir / "manifest.json";
      const auto export_layout = export_default.output_dir / "layout.json";
      record_check("export_zip_exists", std::filesystem::exists(export_zip, ec), export_zip.string());
      record_check("export_manifest_exists", std::filesystem::exists(export_manifest, ec), export_manifest.string());
      record_check("export_layout_exists", std::filesystem::exists(export_layout, ec), export_layout.string());
      record_check("export_readme_exists", std::filesystem::exists(export_readme, ec), export_readme.string());
      record_check("export_share_card_exists", std::filesystem::exists(export_share_card, ec), export_share_card.string());
      record_check("export_result_template_kind",
                   export_default.template_kind == "template_release_projection",
                   export_default.template_kind);
      record_check("export_result_template_promotion_state",
                   export_default.template_promotion_state.has_value() &&
                       *export_default.template_promotion_state == "published",
                   export_default.template_promotion_state.value_or(""));
      record_check("export_result_narrative_refs",
                   !export_default.narrative_refs.empty(),
                   export_default.narrative_refs.empty() ? "" : export_default.narrative_refs.front());

      std::string zip_err;
      record_check("zip_contains_manifest", ShareZipContainsEntry(export_zip, "manifest.json", &zip_err), zip_err.empty() ? "manifest.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_readme", ShareZipContainsEntry(export_zip, "README_share.md", &zip_err), zip_err.empty() ? "README_share.md" : zip_err);
      zip_err.clear();
      record_check("zip_contains_share_card", ShareZipContainsEntry(export_zip, "share_card.txt", &zip_err), zip_err.empty() ? "share_card.txt" : zip_err);
      zip_err.clear();
      record_check("zip_contains_layout", ShareZipContainsEntry(export_zip, "contents/workspace/layout.json", &zip_err), zip_err.empty() ? "contents/workspace/layout.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_env_metadata", ShareZipContainsEntry(export_zip, "contents/env/metadata.json", &zip_err), zip_err.empty() ? "contents/env/metadata.json" : zip_err);
      zip_err.clear();
      record_check("zip_contains_snapshots_index", ShareZipContainsEntry(export_zip, "contents/snapshots/index.json", &zip_err), zip_err.empty() ? "contents/snapshots/index.json" : zip_err);
      zip_err.clear();
      record_check("zip_excludes_template_db", !ShareZipContainsEntry(export_zip, "template.db", &zip_err), zip_err.empty() ? "template.db" : zip_err);

      ShareManifestIncludes expected_defaults;
      std::string manifest_err;
      record_check("manifest_defaults_off", ShareValidateManifest(export_default.manifest, expected_defaults, &manifest_err), manifest_err);
      ShareTemplateProjectionExpectations expected_projection_defaults;
      expected_projection_defaults.template_promotion_state = "published";
      manifest_err.clear();
      record_check("manifest_default_projection_fields",
                   ShareValidateTemplateProjectionManifest(export_default.manifest, expected_projection_defaults, &manifest_err),
                   manifest_err);
      record_check("manifest_default_source_asset_ref",
                   export_default.manifest.value("source_asset_ref", "") == "graph.asset.share-selfcheck",
                   export_default.manifest.value("source_asset_ref", ""));
      record_check("manifest_default_source_revision_ref",
                   export_default.manifest.value("source_revision_ref", "") == "graph.asset.share-selfcheck.rev-001",
                   export_default.manifest.value("source_revision_ref", ""));

      nlohmann::json layout_default;
      write_err.clear();
      record_check("default_layout_read", read_layout(export_default.output_dir, &layout_default, &write_err), write_err);
      const bool redacted_ok = !layout_has_field(layout_default, "url_last") &&
                               !layout_has_field(layout_default, "last_scroll") &&
                               !layout_has_field(layout_default, "offline_artifacts");
      record_check("default_layout_redacted", redacted_ok, redacted_ok ? "" : "found sensitive fields");

      bool zip_has_offline = false;
      zip_err.clear();
      record_check("default_zip_offline_absent", ShareZipHasPrefix(export_zip, "contents/offline/", &zip_has_offline, &zip_err) && !zip_has_offline, zip_err);

      std::string readme_text;
      write_err.clear();
      record_check("readme_read", ShareReadFileToString(export_readme, &readme_text, &write_err), write_err);
      std::string url;
      const bool readme_url_ok = !ShareFindUrlWithQueryHash(readme_text, &url);
      record_check("readme_url_sanitized", readme_url_ok, readme_url_ok ? "" : url);

      std::string share_card_text;
      write_err.clear();
      record_check("share_card_read", ShareReadFileToString(export_share_card, &share_card_text, &write_err), write_err);
      const bool share_card_url_ok = !ShareFindUrlWithQueryHash(share_card_text, &url);
      record_check("share_card_url_sanitized", share_card_url_ok, share_card_url_ok ? "" : url);

      const auto export_full_root = export_root / "export_full";
      aw::util::EnsureDir(export_full_root);
      aw::integrations::TemplateExportParams export_full_params = export_params;
      export_full_params.out_dir = export_full_root;
      export_full_params.include_urls = true;
      export_full_params.include_scroll = true;
      export_full_params.include_screenshot = true;
      export_full_params.include_mhtml = true;

      const auto export_full = aw::integrations::ExportTemplateSafe(export_full_params);
      if (!export_full.ok)
      {
        fail(export_full.error.empty() ? "template export full failed" : export_full.error);
      }

      ShareManifestIncludes expected_full;
      expected_full.urls = true;
      expected_full.scroll = true;
      expected_full.screenshot = true;
      expected_full.mhtml = true;
      manifest_err.clear();
      record_check("manifest_full_includes", ShareValidateManifest(export_full.manifest, expected_full, &manifest_err), manifest_err);
      ShareTemplateProjectionExpectations expected_projection_full;
      expected_projection_full.template_promotion_state = "published";
      manifest_err.clear();
      record_check("manifest_full_projection_fields",
                   ShareValidateTemplateProjectionManifest(export_full.manifest, expected_projection_full, &manifest_err),
                   manifest_err);
      record_check("manifest_has_workspace_snapshots", manifest_has_content_type(export_full.manifest, "snapshots_workspace"), "snapshots_workspace");
      record_check("manifest_has_pane_snapshots", manifest_has_content_type(export_full.manifest, "snapshots_pane"), "snapshots_pane");

      nlohmann::json layout_full;
      write_err.clear();
      record_check("full_layout_read", read_layout(export_full.output_dir, &layout_full, &write_err), write_err);
      std::string bad_url;
      const bool urls_ok = layout_urls_sanitized(layout_full, &bad_url);
      record_check("full_layout_urls_sanitized", urls_ok, urls_ok ? "" : bad_url);

      bool full_zip_has_offline = false;
      zip_err.clear();
      record_check("full_zip_offline_present", ShareZipHasPrefix(export_full.zip_path, "contents/offline/", &full_zip_has_offline, &zip_err) && full_zip_has_offline, zip_err);
      zip_err.clear();
      record_check("full_zip_contains_readme", ShareZipContainsEntry(export_full.zip_path, "README_share.md", &zip_err), zip_err.empty() ? "README_share.md" : zip_err);
      zip_err.clear();
      record_check("full_zip_contains_share_card", ShareZipContainsEntry(export_full.zip_path, "share_card.txt", &zip_err), zip_err.empty() ? "share_card.txt" : zip_err);
      zip_err.clear();
      record_check("full_zip_has_snapshots_index", ShareZipContainsEntry(export_full.zip_path, "contents/snapshots/index.json", &zip_err), zip_err.empty() ? "contents/snapshots/index.json" : zip_err);

      std::string first_tab_id;
      if (layout_full.contains("tabs") && layout_full.at("tabs").is_array() && !layout_full.at("tabs").empty())
      {
        const auto &tab0 = layout_full.at("tabs").front();
        if (tab0.is_object())
        {
          first_tab_id = tab0.value("tab_id", "");
        }
      }
      if (!first_tab_id.empty())
      {
        zip_err.clear();
        record_check("full_zip_has_mhtml", ShareZipContainsEntry(export_full.zip_path, "contents/offline/" + first_tab_id + ".mhtml", &zip_err), zip_err);
        zip_err.clear();
        record_check("full_zip_has_png", ShareZipContainsEntry(export_full.zip_path, "contents/offline/" + first_tab_id + ".png", &zip_err), zip_err);
      }

      const auto import_root = export_root / "import_appdata";
      const auto import_appdata_dir = import_root / "Integritellent";
      aw::util::EnsureDir(import_appdata_dir);
      aw::integrations::TemplateImportParams import_params;
      import_params.zip_path = export_full.zip_path;
      import_params.appdata_dir = import_appdata_dir;
      import_params.selected_content_types = {"workspace_layout", "env_metadata", "offline_assets", "snapshots_workspace", "snapshots_pane"};
      import_params.workspace_conflict_policy = "copy";
      import_params.env_conflict_policy = "copy";

      const auto import_result = aw::integrations::ImportTemplateSafe(import_params);
      if (!import_result.ok)
      {
        fail(import_result.error.empty() ? "template import failed" : import_result.error);
      }
      record_check("import_result_source_asset_ref",
                   import_result.source_asset_ref.has_value() &&
                       *import_result.source_asset_ref == "graph.asset.share-selfcheck",
                   import_result.source_asset_ref.value_or(""));
      record_check("import_result_source_revision_ref",
                   import_result.source_revision_ref.has_value() &&
                       *import_result.source_revision_ref == "graph.asset.share-selfcheck.rev-001",
                   import_result.source_revision_ref.value_or(""));
      record_check("import_result_template_promotion_state",
                   import_result.template_promotion_state.has_value() &&
                       *import_result.template_promotion_state == "published",
                   import_result.template_promotion_state.value_or(""));
      record_check("import_result_narrative_refs",
                   !import_result.narrative_refs.empty(),
                   import_result.narrative_refs.empty() ? "" : import_result.narrative_refs.front());
      record_check("import_result_readme_ref",
                   import_result.readme_ref.has_value() &&
                       *import_result.readme_ref == "README_share.md",
                   import_result.readme_ref.value_or(""));
      record_check("import_result_share_card_ref",
                   import_result.share_card_ref.has_value() &&
                       *import_result.share_card_ref == "share_card.txt",
                   import_result.share_card_ref.value_or(""));
      record_check("import_result_readme_path",
                   import_result.readme_path.has_value() && !import_result.readme_path->empty(),
                   import_result.readme_path.value_or(""));
      record_check("import_result_share_card_path",
                   import_result.share_card_path.has_value() && !import_result.share_card_path->empty(),
                   import_result.share_card_path.value_or(""));
      imported_workspace_id = import_result.workspace_id;
      auto has_imported_type = [&](const std::vector<std::string> &types, const std::string &target) -> bool
      {
        return std::find(types.begin(), types.end(), target) != types.end();
      };
      record_check("import_result_workspace_layout", has_imported_type(import_result.imported_content_types, "workspace_layout"), "workspace_layout");
      record_check("import_result_env_metadata", has_imported_type(import_result.imported_content_types, "env_metadata"), "env_metadata");
      record_check("import_result_offline_assets", has_imported_type(import_result.imported_content_types, "offline_assets"), "offline_assets");
      record_check("import_result_snapshots_workspace", has_imported_type(import_result.imported_content_types, "snapshots_workspace"), "snapshots_workspace");
      record_check("import_result_snapshots_pane", has_imported_type(import_result.imported_content_types, "snapshots_pane"), "snapshots_pane");

      aw::store::StoreDbConfig import_cfg;
      import_cfg.db_path = import_appdata_dir / "workspace" / "integritellent.db";
      aw::store::StoreDb import_db(import_cfg);
      const auto import_open = import_db.Open();
      if (!import_open.ok)
      {
        fail(import_open.error.empty() ? "failed to open imported db" : import_open.error);
      }
      aw::store::StoreApi import_api(&import_db);

      auto imported_ws = import_api.GetWorkspace(imported_workspace_id, &err);
      record_check("import_workspace_exists", imported_ws.has_value(), imported_ws ? "" : err);

      std::vector<aw::store::DesktopNodeRow> import_nodes;
      if (!import_api.ListDesktopNodes(imported_workspace_id, &import_nodes, &err))
      {
        fail(err.empty() ? "ListDesktopNodes failed" : err);
      }
      std::unordered_set<std::string> import_tab_ids;
      size_t import_pane_count = 0;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane")
        {
          continue;
        }
        import_pane_count += 1;
        import_tab_ids.insert(node.source_tab_id.value_or(node.node_id));
      }
      record_check("import_tab_count", import_tab_ids.size() == expected_tabs, "count=" + std::to_string(import_tab_ids.size()));
      record_check("import_pane_count", import_pane_count == expected_panes, "count=" + std::to_string(import_pane_count));

      std::vector<aw::store::RelationRow> imported_workspace_snapshot_rels;
      if (!import_api.ListRelationsFrom(aw::integrations::kWorkspaceRootBlockId,
                                        aw::integrations::kWorkspaceSnapshotRelation,
                                        &imported_workspace_snapshot_rels, &err))
      {
        fail(err.empty() ? "ListRelationsFrom workspace snapshots failed" : err);
      }
      record_check("import_workspace_snapshots_present",
                   imported_workspace_snapshot_rels.size() >= expected_workspace_snapshots,
                   "count=" + std::to_string(imported_workspace_snapshot_rels.size()));

      size_t imported_pane_snapshot_rel_count = 0;
      for (const auto &pane : import_nodes)
      {
        if (pane.node_type != "pane")
        {
          continue;
        }
        std::vector<aw::store::RelationRow> pane_rels;
        if (!import_api.ListRelationsFrom(pane.node_id,
                                          aw::integrations::kPaneSnapshotRelation,
                                          &pane_rels, &err))
        {
          fail(err.empty() ? "ListRelationsFrom pane snapshots failed" : err);
        }
        imported_pane_snapshot_rel_count += pane_rels.size();
      }
      record_check("import_pane_snapshots_present",
                   imported_pane_snapshot_rel_count >= expected_pane_snapshots,
                   "count=" + std::to_string(imported_pane_snapshot_rel_count));

      bool imported_snapshot_payload_found = false;
      const auto import_workspace_data_root = import_appdata_dir / "workspace";
      const auto runtime_workspace_data_root = aw::util::GetAppDataDir() / "workspace";
      for (const auto &rel : imported_workspace_snapshot_rels)
      {
        auto block = import_api.GetBlock(rel.to_id, &err);
        if (!block || block->block.type != "snapshot")
        {
          continue;
        }
        const auto payload_ref = ReadPropText(block->properties, "_payload_ref").value_or("");
        if (payload_ref.empty())
        {
          continue;
        }
        std::error_code payload_ec;
        const auto payload_path = import_workspace_data_root / aw::util::Utf8ToPath(payload_ref);
        if (std::filesystem::exists(payload_path, payload_ec) && !payload_ec)
        {
          imported_snapshot_payload_found = true;
          break;
        }
        payload_ec.clear();
        const auto runtime_payload_path = runtime_workspace_data_root / aw::util::Utf8ToPath(payload_ref);
        if (std::filesystem::exists(runtime_payload_path, payload_ec) && !payload_ec)
        {
          imported_snapshot_payload_found = true;
          break;
        }
      }
      record_check("import_snapshot_payload_files", imported_snapshot_payload_found,
                   imported_snapshot_payload_found ? "" : "missing snapshot payload files");

      bool import_urls_ok = true;
      std::string import_bad_url;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane" || !node.url || node.url->empty())
        {
          continue;
        }
        if (ShareFindUrlWithQueryHash(*node.url, &import_bad_url))
        {
          import_urls_ok = false;
          break;
        }
      }
      record_check("import_urls_sanitized", import_urls_ok, import_urls_ok ? "" : import_bad_url);

      bool offline_found = false;
      std::string offline_detail;
      const auto import_workspace_root = import_appdata_dir / "workspaces" / imported_workspace_id;
      for (const auto &node : import_nodes)
      {
        if (node.node_type != "pane" || !node.offline_artifacts_json)
        {
          continue;
        }
        nlohmann::json parsed;
        try
        {
          parsed = aw::util::ParseJsonStrict(*node.offline_artifacts_json);
        }
        catch (...)
        {
          continue;
        }
        if (!parsed.is_object())
        {
          continue;
        }
        const auto mhtml_rel = parsed.value("mhtml_relpath", "");
        if (mhtml_rel.empty())
        {
          continue;
        }
        std::error_code file_ec;
        const auto imported_mhtml_path = import_workspace_root / aw::util::Utf8ToPath(mhtml_rel);
        if (std::filesystem::exists(imported_mhtml_path, file_ec) && !file_ec)
        {
          offline_found = true;
          offline_detail = imported_mhtml_path.string();
          break;
        }
      }
      record_check("import_offline_files", offline_found,
                   offline_detail.empty() ? "missing offline files" : offline_detail);

      std::vector<aw::store::WorkspaceRow> workspaces_before_conflict;
      if (!import_api.ListWorkspaces(&workspaces_before_conflict, &err))
      {
        fail(err.empty() ? "ListWorkspaces failed" : err);
      }
      const size_t workspace_count_before_conflict = workspaces_before_conflict.size();

      aw::integrations::TemplateImportParams env_only_params = import_params;
      env_only_params.selected_content_types = {"env_metadata"};
      const auto env_only_result = aw::integrations::ImportTemplateSafe(env_only_params);
      record_check("import_env_only_ok", env_only_result.ok,
                   env_only_result.ok ? "" : env_only_result.error);
      record_check("import_env_only_no_workspace", env_only_result.workspace_id.empty(), env_only_result.workspace_id);
      record_check("import_env_only_type", has_imported_type(env_only_result.imported_content_types, "env_metadata"), "env_metadata");
      std::vector<aw::store::WorkspaceRow> workspaces_after_env_only;
      if (!import_api.ListWorkspaces(&workspaces_after_env_only, &err))
      {
        fail(err.empty() ? "ListWorkspaces after env-only failed" : err);
      }
      record_check("import_env_only_workspace_unchanged",
                   workspaces_after_env_only.size() == workspace_count_before_conflict,
                   "count=" + std::to_string(workspaces_after_env_only.size()));

      aw::integrations::TemplateImportParams copy_conflict_params = import_params;
      copy_conflict_params.selected_content_types = {"workspace_layout"};
      copy_conflict_params.workspace_conflict_policy = "copy";
      const auto copy_conflict_result = aw::integrations::ImportTemplateSafe(copy_conflict_params);
      record_check("import_workspace_conflict_copy_ok", copy_conflict_result.ok,
                   copy_conflict_result.ok ? "" : copy_conflict_result.error);
      std::vector<aw::store::WorkspaceRow> workspaces_after_copy;
      if (!import_api.ListWorkspaces(&workspaces_after_copy, &err))
      {
        fail(err.empty() ? "ListWorkspaces after copy failed" : err);
      }
      record_check("import_workspace_conflict_copy_created",
                   workspaces_after_copy.size() == workspace_count_before_conflict + 1,
                   "count=" + std::to_string(workspaces_after_copy.size()));

      aw::integrations::TemplateImportParams overwrite_conflict_params = import_params;
      overwrite_conflict_params.selected_content_types = {"workspace_layout"};
      overwrite_conflict_params.workspace_conflict_policy = "overwrite";
      const auto overwrite_conflict_result = aw::integrations::ImportTemplateSafe(overwrite_conflict_params);
      record_check("import_workspace_conflict_overwrite_ok", overwrite_conflict_result.ok,
                   overwrite_conflict_result.ok ? "" : overwrite_conflict_result.error);
      std::vector<aw::store::WorkspaceRow> workspaces_after_overwrite;
      if (!import_api.ListWorkspaces(&workspaces_after_overwrite, &err))
      {
        fail(err.empty() ? "ListWorkspaces after overwrite failed" : err);
      }
      record_check("import_workspace_conflict_overwrite_stable",
                   workspaces_after_overwrite.size() == workspaces_after_copy.size(),
                   "count=" + std::to_string(workspaces_after_overwrite.size()));

      if (auto repo_root = locate_repo_root())
      {
        for (const auto &template_id : {"getting-started", "research-reading"})
        {
          std::string template_err;
          const auto manifest_path = *repo_root / "templates" / template_id / "manifest.json";
          aw::engine::contracts::TemplateReleaseManifest release_manifest;
          record_check(std::string("checked_in_template_manifest_") + template_id,
                       aw::integrations::ReadTemplateReleaseManifestFile(manifest_path, &release_manifest, &template_err),
                       template_err.empty() ? manifest_path.string() : template_err);
          record_check(std::string("checked_in_template_manifest_promotion_") + template_id,
                       release_manifest.template_promotion_state == aw::engine::contracts::TemplatePromotionState::kPublished,
                       std::string(aw::engine::contracts::TemplatePromotionStateToString(release_manifest.template_promotion_state)));
          record_check(std::string("checked_in_template_manifest_source_workspace_") + template_id,
                       release_manifest.source_workspace_ref.has_value() && !release_manifest.source_workspace_ref->empty(),
                       release_manifest.source_workspace_ref.value_or(""));
          record_check(std::string("checked_in_template_manifest_narrative_") + template_id,
                       !release_manifest.narrative_refs.empty(),
                       release_manifest.narrative_refs.empty() ? "" : release_manifest.narrative_refs.front());

          const auto zip_path = *repo_root / "templates" / template_id /
                                (std::string(template_id) + ".integritellent-template.zip");
          const auto entry = aw::integrations::BuildTemplateRegistryEntryJson(
              template_id,
              release_manifest,
              zip_path,
              "built_in");
          record_check(std::string("checked_in_template_entry_kind_") + template_id,
                       entry.value("template_kind", "") == "template_release_projection",
                       entry.value("template_kind", ""));
          record_check(std::string("checked_in_template_entry_promotion_") + template_id,
                       !entry.value("template_promotion_state", "").empty(),
                       entry.value("template_promotion_state", ""));
          record_check(std::string("checked_in_template_entry_source_workspace_") + template_id,
                       !entry.value("source_workspace_ref", "").empty(),
                       entry.value("source_workspace_ref", ""));
          record_check(std::string("checked_in_template_entry_narrative_refs_") + template_id,
                       entry.contains("narrative_refs") && entry.at("narrative_refs").is_array() && !entry.at("narrative_refs").empty(),
                       entry.dump());
          std::string checked_in_zip_err;
          record_check(std::string("checked_in_template_zip_readme_") + template_id,
                       ShareZipContainsEntry(zip_path, "README_share.md", &checked_in_zip_err),
                       checked_in_zip_err.empty() ? "README_share.md" : checked_in_zip_err);
          checked_in_zip_err.clear();
          record_check(std::string("checked_in_template_zip_share_card_") + template_id,
                       ShareZipContainsEntry(zip_path, "share_card.txt", &checked_in_zip_err),
                       checked_in_zip_err.empty() ? "share_card.txt" : checked_in_zip_err);
        }
      }

      result.ok = true;
    }
    catch (const std::exception &e)
    {
      result.ok = false;
      result.error = e.what();
    }

    report_lines.clear();
    report_lines.push_back(std::string("share_selfcheck=") + (result.ok ? "PASS" : "FAIL"));
    if (!export_root.empty())
    {
      report_lines.push_back("export_dir=" + export_root.string());
    }
    if (!export_zip.empty())
    {
      report_lines.push_back("zip=" + export_zip.string());
    }
    if (!imported_workspace_id.empty())
    {
      report_lines.push_back("imported_workspace_id=" + imported_workspace_id);
    }
    for (const auto &check : checks)
    {
      std::string line = check.ok ? "PASS " : "FAIL ";
      line.append(check.name);
      if (!check.detail.empty())
      {
        line.append(" - ").append(check.detail);
      }
      report_lines.push_back(line);
    }
    if (!result.ok && !result.error.empty())
    {
      report_lines.push_back("error=" + result.error);
    }
    {
      std::string combined;
      for (size_t i = 0; i < report_lines.size(); ++i)
      {
        if (i > 0)
        {
          combined.append("\n");
        }
        combined.append(report_lines[i]);
      }
      result.report = combined;
    }
    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error;
    }
    if (!result.report.empty() && !export_root.empty())
    {
      std::string write_err;
      ShareWriteTextFile(export_root / "share_selfcheck_report.txt", result.report, &write_err);
      ShareWriteTextFile(export_root / "share_selfcheck.txt", result.report, &write_err);
    }
    return result.ok;
  }

} // namespace aw::runner::shared

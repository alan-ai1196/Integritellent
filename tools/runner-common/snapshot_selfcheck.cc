#include "runner-common/snapshot_selfcheck.h"

#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <vector>

#include "integrations/log_indexer.h"
#include "integrations/workspace_snapshot.h"
#include "runner-common/runner_support.h"
#include "runner-common/selfcheck_projection_support.h"
#include "runner-common/snapshot_selfcheck_support.h"
#include "store/store_api.h"
#include "store/store_db.h"
#include "store/store_seed.h"
#include "store/store_worker.h"
#include "util/app_paths.h"
#include "util/fs.h"
#include "util/json_canon.h"

namespace aw::runner::shared
{
  namespace
  {
    struct SnapshotSelfcheckOutput
    {
      bool ok = false;
      std::string report;
      std::string error;
    };
  } // namespace

  bool RunSnapshotSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                            std::string *report,
                            std::string *error)
  {
    const auto run_id =
        "snapshot_selfcheck_" + std::to_string(CurrentProcessIdPortable()) + "_" +
        std::to_string(NowUnixMs());
    const auto base = std::filesystem::temp_directory_path() / run_id;

    try
    {
      aw::util::EnsureDir(base);
    }
    catch (const std::exception &e)
    {
      if (error)
      {
        *error = e.what();
      }
      return false;
    }

    if (!SetAppDataForRun(base))
    {
      if (error)
      {
        *error = "failed to set APPDATA";
      }
      return false;
    }

    const auto actions_path = aw::util::GetActionsLogPath();
    {
      std::string err;
      if (!aw::util::EnsureActionsLogExists(actions_path, &err))
      {
        if (error)
        {
          *error = err.empty() ? "failed to create actions log" : err;
        }
        return false;
      }

      std::error_code ec;
      const auto size = std::filesystem::file_size(actions_path, ec);
      if (!ec && size == 0)
      {
        std::ofstream out(actions_path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!out.is_open())
        {
          if (error)
          {
            *error = "failed to write actions log";
          }
          return false;
        }

        const int64_t base_ts = 1000;
        out << aw::util::DumpCanonical(
                   nlohmann::json{{"kind", "run_start"}, {"ts_ms", base_ts}, {"run_id", run_id}})
            << "\n";
        out << aw::util::DumpCanonical(
                   nlohmann::json{{"kind", "run_success"}, {"ts_ms", base_ts + 1}, {"run_id", run_id}})
            << "\n";
        out << aw::util::DumpCanonical(
                   nlohmann::json{{"kind", "rebuild_enter"}, {"ts_ms", base_ts + 2}, {"run_id", run_id}})
            << "\n";
      }
    }

    aw::store::StoreWorker worker(aw::store::StoreDbConfig{});
    auto future = worker.Post([&](aw::store::StoreApi &api)
                              {
      SnapshotSelfcheckOutput out;
      std::vector<std::string> report_lines;
      std::vector<std::string> warnings;
      std::string err;

      std::string selfcheck_snapshot_id;
      std::string selfcheck_payload_ref;
      bool selfcheck_deleted = false;
      std::string selfcheck_pane_snapshot_id;
      bool selfcheck_pane_snapshot_deleted = false;
      auto cleanup = [&]()
      {
        if (!selfcheck_snapshot_id.empty() && !selfcheck_deleted)
        {
          aw::integrations::DeleteSnapshot(api, selfcheck_snapshot_id, nullptr);
        }
        if (!selfcheck_pane_snapshot_id.empty() && !selfcheck_pane_snapshot_deleted)
        {
          aw::integrations::DeleteSnapshot(api, selfcheck_pane_snapshot_id, nullptr);
        }
      };

      auto fail = [&](const std::string &msg)
      { throw std::runtime_error(msg); };

      try
      {
        if (!aw::store::SeedWorkspace(api, &err))
        {
          fail(err.empty() ? "SeedWorkspace failed" : err);
        }

        if (!api.GetSchema("snapshots", &err))
        {
          fail(err.empty() ? "snapshots schema missing" : err);
        }
        if (!api.GetView("snapshots_all", &err))
        {
          fail(err.empty() ? "snapshots_all view missing" : err);
        }
        if (!api.GetView("snapshots_auto", &err))
        {
          fail(err.empty() ? "snapshots_auto view missing" : err);
        }
        if (!api.GetView("snapshots_manual", &err))
        {
          fail(err.empty() ? "snapshots_manual view missing" : err);
        }

        const auto local_actions_path = aw::util::GetActionsLogPath();
        if (!std::filesystem::exists(local_actions_path))
        {
          fail("actions log missing: " + local_actions_path.string());
        }

        const std::string source = "snapshot_selfcheck";
        auto idx1 =
            aw::integrations::IndexActionsLogIncremental(api, local_actions_path, source, 0, 0, true, nullptr);
        if (!idx1.ok)
        {
          fail("indexer pass 1 failed: " + idx1.error);
        }
        auto idx2 =
            aw::integrations::IndexActionsLogIncremental(api, local_actions_path, source, 0, 0, true, nullptr);
        if (!idx2.ok)
        {
          fail("indexer pass 2 failed: " + idx2.error);
        }
        report_lines.push_back("indexer_pass1_events=" + std::to_string(idx1.stats.events_indexed));
        report_lines.push_back("indexer_pass2_events=" + std::to_string(idx2.stats.events_indexed));

        aw::integrations::SnapshotCreateParams manual_params;
        manual_params.title = "Manual Snapshot";
        manual_params.kind = "manual";
        manual_params.reason = "manual_freeze";
        manual_params.note = "selfcheck";
        manual_params.pinned = false;
        manual_params.payload = BuildSnapshotSelfcheckPayload("manual", "manual_freeze");

        aw::integrations::SnapshotRecord manual_record;
        if (!aw::integrations::CreateSnapshotBlock(api, manual_params, &manual_record, &err))
        {
          fail(err.empty() ? "CreateSnapshotBlock failed" : err);
        }
        selfcheck_snapshot_id = manual_record.snapshot_id;
        selfcheck_payload_ref = manual_record.payload_info.payload_ref;

        aw::store::WorkspaceRow pane_workspace;
        if (!api.CreateWorkspace("Pane Snapshot Selfcheck", std::nullopt, std::nullopt, false,
                                 &pane_workspace, &err))
        {
          fail(err.empty() ? "CreateWorkspace pane selfcheck failed" : err);
        }
        SelfcheckPaneProjection pane_projection;
        if (!CreateSelfcheckPaneProjection(api,
                                           pane_workspace.workspace_id,
                                           "pane_snapshot_selfcheck",
                                           "Pane Snapshot Tab",
                                           "https://example.com/pane-snapshot",
                                           "#0ea5e9",
                                           "unloaded",
                                           std::nullopt,
                                           std::nullopt,
                                           64.0,
                                           88.0,
                                           900.0,
                                           620.0,
                                           std::nullopt,
                                           true,
                                           &pane_projection,
                                           &err))
        {
          fail(err.empty() ? "CreateSelfcheckPaneProjection pane selfcheck failed" : err);
        }

        aw::integrations::SnapshotCreateParams pane_snapshot_params;
        pane_snapshot_params.title = "Pane Snapshot";
        pane_snapshot_params.kind = "manual";
        pane_snapshot_params.reason = "manual_freeze";
        pane_snapshot_params.note = "pane-selfcheck";
        pane_snapshot_params.scope = "pane";
        pane_snapshot_params.scope_id = pane_projection.pane.node_id;
        pane_snapshot_params.payload = BuildPaneSelfcheckPayload(pane_projection);
        aw::integrations::SnapshotRecord pane_snapshot_record;
        if (!aw::integrations::CreateSnapshotBlock(api, pane_snapshot_params, &pane_snapshot_record, &err))
        {
          fail(err.empty() ? "CreateSnapshotBlock pane failed" : err);
        }
        selfcheck_pane_snapshot_id = pane_snapshot_record.snapshot_id;

        std::vector<aw::store::RelationRow> pane_rels;
        if (!api.ListRelationsFrom(pane_projection.pane.node_id,
                                   aw::integrations::kPaneSnapshotRelation,
                                   &pane_rels,
                                   &err))
        {
          fail(err.empty() ? "ListRelationsFrom pane snapshot failed" : err);
        }
        bool pane_rel_found = false;
        for (const auto &rel : pane_rels)
        {
          if (rel.to_id == selfcheck_pane_snapshot_id)
          {
            pane_rel_found = true;
            break;
          }
        }
        if (!pane_rel_found)
        {
          fail("pane snapshot relation missing");
        }

        auto pane_block = api.GetBlock(selfcheck_pane_snapshot_id, &err);
        if (!pane_block || pane_block->block.type != "snapshot")
        {
          fail(err.empty() ? "pane snapshot block missing" : err);
        }
        const auto pane_scope = ReadPropText(pane_block->properties, "_scope").value_or("");
        const auto pane_scope_id = ReadPropText(pane_block->properties, "_scope_id").value_or("");
        if (pane_scope != "pane")
        {
          fail("pane snapshot _scope mismatch");
        }
        if (pane_scope_id != pane_projection.pane.node_id)
        {
          fail("pane snapshot _scope_id mismatch");
        }

        std::string pane_payload_text;
        if (!aw::integrations::ReadSnapshotPayloadFile(
                pane_snapshot_record.payload_info.payload_ref,
                &pane_payload_text,
                &err))
        {
          fail(err.empty() ? "pane snapshot payload read failed" : err);
        }
        nlohmann::json pane_payload;
        try
        {
          pane_payload = aw::util::ParseJsonStrict(pane_payload_text);
        }
        catch (const std::exception &e)
        {
          fail(std::string("pane snapshot payload parse failed: ") + e.what());
        }
        if (!pane_payload.is_object())
        {
          fail("pane snapshot payload invalid");
        }
        if (pane_payload.value("scope", "") != "pane")
        {
          fail("pane snapshot payload scope mismatch");
        }
        if (pane_payload.value("scope_id", "") != pane_projection.pane.node_id)
        {
          fail("pane snapshot payload scope_id mismatch");
        }
        const auto pane_payload_tab = pane_payload.value("tab", nlohmann::json::object());
        if (!pane_payload_tab.is_object() ||
            pane_payload_tab.value("tab_id", "") != pane_projection.tab_id)
        {
          fail("pane snapshot payload tab mismatch");
        }

        std::vector<ParsedSnapshotLogEvent> events;
        if (!ParseLogEventsForSnapshotSelfcheck(local_actions_path, &events, &err))
        {
          fail(err.empty() ? "failed to parse actions log" : err);
        }
        const auto create_stats = CreateAutoSnapshotsFromEvents(api, events, &err);
        if (!err.empty())
        {
          fail(err);
        }
        report_lines.push_back("auto_created=" + std::to_string(create_stats.created));
        report_lines.push_back("auto_skipped=" + std::to_string(create_stats.skipped));

        std::vector<std::string> snapshot_ids;
        if (!QuerySnapshotIdsFromView(api, &snapshot_ids, &err))
        {
          fail(err.empty() ? "QueryView snapshots_all failed" : err);
        }
        if (snapshot_ids.empty())
        {
          fail("no snapshots found in workspace scope");
        }

        std::vector<aw::store::RelationRow> rels;
        if (!api.ListRelationsFrom(aw::integrations::kWorkspaceRootBlockId,
                                   aw::integrations::kWorkspaceSnapshotRelation,
                                   &rels,
                                   &err))
        {
          fail(err.empty() ? "ListRelationsFrom failed" : err);
        }
        std::unordered_set<std::string> relation_ids;
        for (const auto &rel : rels)
        {
          relation_ids.insert(rel.to_id);
        }

        SnapshotValidationResult validation;
        if (!ValidateSnapshots(api, snapshot_ids, relation_ids, &validation, &warnings, &err))
        {
          fail(err.empty() ? "snapshot validation failed" : err);
        }

        if (validation.auto_count <= 0)
        {
          fail("no auto snapshots found");
        }
        if (validation.manual <= 0)
        {
          fail("no manual snapshots found");
        }
        if (!validation.has_auto_reason)
        {
          fail("no auto snapshots with trigger reason");
        }
        if (validation.selfcheck_manual_id.empty())
        {
          fail("selfcheck manual snapshot missing");
        }

        const int max_keep = aw::integrations::kAutoSnapshotRetentionMax;
        if (validation.auto_unpinned > max_keep)
        {
          fail("auto snapshot retention exceeded");
        }

        const int auto_before = validation.auto_count;
        const auto idems_before = validation.auto_idems;

        const auto create_stats2 = CreateAutoSnapshotsFromEvents(api, events, &err);
        if (!err.empty())
        {
          fail(err);
        }
        if (create_stats2.created != 0)
        {
          fail("idempotency failed: auto snapshots created on second pass");
        }

        std::vector<std::string> snapshot_ids_after;
        if (!QuerySnapshotIdsFromView(api, &snapshot_ids_after, &err))
        {
          fail(err.empty() ? "QueryView snapshots_all failed" : err);
        }
        SnapshotValidationResult validation_after;
        if (!ValidateSnapshots(api, snapshot_ids_after, relation_ids, &validation_after, nullptr, &err))
        {
          fail(err.empty() ? "snapshot validation failed" : err);
        }
        if (validation_after.auto_count != auto_before)
        {
          fail("idempotency failed: auto snapshot count changed");
        }
        if (validation_after.auto_idems != idems_before)
        {
          fail("idempotency failed: auto _idem set changed");
        }

        aw::store::RunQueryParams run_q;
        run_q.limit = 1;
        aw::store::RunQueryResult run_page;
        if (!api.QueryRuns(run_q, &run_page, &err))
        {
          fail(err.empty() ? "QueryRuns failed" : err);
        }
        const bool had_runs = !run_page.rows.empty();

        int64_t events_before = 0;
        if (!api.CountLogEventIndexBySource(source, &events_before, &err))
        {
          fail(err.empty() ? "CountLogEventIndexBySource failed" : err);
        }
        const bool had_events = events_before > 0;

        const auto payload_path =
            aw::util::GetAppDataDir() / "workspace" / aw::util::Utf8ToPath(selfcheck_payload_ref);
        if (!std::filesystem::exists(payload_path))
        {
          fail("selfcheck payload missing before delete");
        }

        if (!aw::integrations::DeleteSnapshot(api, selfcheck_snapshot_id, &err))
        {
          fail(err.empty() ? "DeleteSnapshot failed" : err);
        }
        selfcheck_deleted = true;

        auto deleted_block = api.GetBlock(selfcheck_snapshot_id, &err);
        if (deleted_block)
        {
          fail("selfcheck snapshot still exists after delete");
        }

        int64_t rel_from = 0;
        int64_t rel_to = 0;
        if (!api.CountRelationsForBlock(selfcheck_snapshot_id, &rel_from, &rel_to, &err))
        {
          fail(err.empty() ? "CountRelationsForBlock failed" : err);
        }
        if (rel_from != 0 || rel_to != 0)
        {
          fail("snapshot relations still present after delete");
        }

        if (std::filesystem::exists(payload_path))
        {
          fail("snapshot payload still present after delete");
        }

        if (had_runs)
        {
          aw::store::RunQueryResult run_check;
          if (!api.QueryRuns(run_q, &run_check, &err))
          {
            fail(err.empty() ? "QueryRuns failed" : err);
          }
          if (run_check.rows.empty())
          {
            fail("run blocks missing after delete");
          }
        }

        if (had_events)
        {
          int64_t events_after = 0;
          if (!api.CountLogEventIndexBySource(source, &events_after, &err))
          {
            fail(err.empty() ? "CountLogEventIndexBySource failed" : err);
          }
          if (events_after <= 0)
          {
            fail("log_event_index missing after delete");
          }
        }

        report_lines.push_back("snapshots_total=" + std::to_string(validation.total));
        report_lines.push_back("snapshots_manual=" + std::to_string(validation.manual));
        report_lines.push_back("snapshots_auto=" + std::to_string(validation.auto_count));
        report_lines.push_back("auto_unpinned=" + std::to_string(validation.auto_unpinned));
        report_lines.push_back("pane_snapshot_id=" + selfcheck_pane_snapshot_id);

        out.ok = true;
      }
      catch (const std::exception &e)
      {
        out.ok = false;
        out.error = e.what();
      }

      cleanup();

      if (!warnings.empty())
      {
        for (const auto &warning : warnings)
        {
          report_lines.push_back("warn: " + warning);
        }
      }

      std::string combined;
      for (size_t i = 0; i < report_lines.size(); ++i)
      {
        if (i > 0)
        {
          combined.append("\n");
        }
        combined.append(report_lines[i]);
      }
      out.report = combined;
      return out;
    });

    SnapshotSelfcheckOutput result;
    try
    {
      result = future.get();
    }
    catch (const std::exception &e)
    {
      worker.StopAndJoin();
      if (error)
      {
        *error = e.what();
      }
      return false;
    }
    worker.StopAndJoin();

    if (report)
    {
      *report = result.report;
    }
    if (!result.ok && error)
    {
      *error = result.error;
    }

    if (out_dir && report && !report->empty())
    {
      try
      {
        aw::util::EnsureDir(*out_dir);
        const auto report_path = *out_dir / "snapshot_selfcheck.txt";
        std::ofstream out_file(report_path, std::ios::binary | std::ios::trunc);
        if (out_file.is_open())
        {
          out_file.write(report->data(), static_cast<std::streamsize>(report->size()));
        }
      }
      catch (...)
      {
      }
    }

    return result.ok;
  }

} // namespace aw::runner::shared

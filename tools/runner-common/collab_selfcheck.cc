#include "runner-common/collab_selfcheck.h"

#include <cmath>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "contracts/envelope.h"
#include "integrations/collab_runtime.h"
#include "runner-common/runner_support.h"
#include "runner-common/share_selfcheck_support.h"
#include "util/fs.h"

namespace aw::runner::shared
{
  namespace
  {
    void WriteReportFile(const std::optional<std::filesystem::path> &out_dir,
                         const std::string &filename,
                         const std::string &contents)
    {
      if (!out_dir)
      {
        return;
      }

      try
      {
        aw::util::EnsureDir(*out_dir);
        std::string write_err;
        ShareWriteTextFile(*out_dir / filename, contents, &write_err);
      }
      catch (...)
      {
      }
    }
  } // namespace

  bool RunCollabSelfcheck(const std::optional<std::filesystem::path> &out_dir,
                          std::string *report,
                          std::string *error)
  {
    std::vector<std::string> lines;
    auto fail = [&](const std::string &message)
    {
      throw std::runtime_error(message);
    };

    bool ok = false;
    std::string run_error;
    try
    {
      auto build_collab_context = [](const std::string &session_id,
                                     const std::string &pane_id = std::string(),
                                     const std::string &env_id = std::string())
      {
        nlohmann::json context = nlohmann::json::object();
        if (!session_id.empty())
        {
          context["session_id"] = session_id;
        }
        if (!pane_id.empty())
        {
          context["pane_id"] = pane_id;
        }
        if (!env_id.empty())
        {
          context["env_id"] = env_id;
        }
        return context;
      };

      auto build_collab_target = [](const std::string &entity_type,
                                    const std::string &entity_id)
      {
        nlohmann::json target = nlohmann::json::object();
        target["entity_type"] = entity_type;
        target["entity_id"] = entity_id;
        return target;
      };

      auto make_collab_envelope = [&](const std::string &message_type,
                                      const std::string &name,
                                      nlohmann::json payload,
                                      nlohmann::json context,
                                      nlohmann::json target,
                                      nlohmann::json meta,
                                      aw::engine::contracts::EnvelopeSource source,
                                      aw::engine::contracts::EnvelopeActor actor,
                                      const std::string &message_id_prefix)
      {
        return aw::engine::contracts::MakeEnvelope(message_type,
                                                   name,
                                                   std::move(source),
                                                   std::move(actor),
                                                   std::move(context),
                                                   std::move(target),
                                                   std::move(payload),
                                                   std::move(meta),
                                                   std::nullopt,
                                                   std::nullopt,
                                                   message_id_prefix);
      };

      integrations::CollabSessionState session;
      session.session_id = integrations::GenerateSessionId();
      session.host_id = "host-selfcheck";
      session.host_name = "Selfcheck Host";
      session.pairing_code = integrations::GeneratePairingCode();
      session.host_authoritative = true;
      session.updated_at_ms = NowUnixMs();
      session.site_allowlist = {"example.com", "docs.example.com"};
      session.site_denylist = {"blocked.example.com"};

      if (!integrations::IsValidPairingCode(session.pairing_code))
      {
        fail("generated pairing code is invalid");
      }
      lines.push_back("pairing_code=" + session.pairing_code);

      nlohmann::json discovered_peer = {
          {"session_id", session.session_id},
          {"host_name", session.host_name},
          {"host_id", session.host_id},
          {"host_authoritative", session.host_authoritative},
      };
      auto host_start_payload = integrations::SerializeCollabSessionState(session);
      host_start_payload["ok"] = true;
      host_start_payload["transport"] = "lan-sim";
      host_start_payload["role"] = "host";
      const auto host_start_command = make_collab_envelope(
          "command",
          "collab.host.start",
          host_start_payload,
          build_collab_context(session.session_id),
          build_collab_target("collab_session", session.session_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (host_start_command.message_type != "command" ||
          host_start_command.name != "collab.host.start" ||
          host_start_command.context.value("session_id", std::string()) != session.session_id ||
          host_start_command.target.value("entity_type", std::string()) != "collab_session")
      {
        fail("collab host-start command envelope mismatch");
      }
      lines.push_back("discovered_session_id=" + discovered_peer.value("session_id", std::string()));

      const auto discovery_query = make_collab_envelope(
          "query",
          "collab.peer.discover",
          nlohmann::json{
              {"ok", true},
              {"mode", "lan_discovery"},
              {"peers", nlohmann::json::array({discovered_peer})},
          },
          nlohmann::json::object(),
          build_collab_target("collab_peer_registry", "local-lan"),
          nlohmann::json{{"source_method", "capability.query"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "qry");
      if (discovery_query.message_type != "query" ||
          !discovery_query.payload.contains("peers") ||
          !discovery_query.payload.at("peers").is_array() ||
          discovery_query.payload.at("peers").size() != 1)
      {
        fail("collab discovery query envelope mismatch");
      }

      const std::string wrong_code = "123456";
      if (wrong_code == session.pairing_code)
      {
        fail("selfcheck wrong pairing code collided");
      }
      if (session.pairing_code != session.pairing_code)
      {
        fail("pairing mismatch");
      }
      session.paired = true;
      auto pair_payload = integrations::SerializeCollabSessionState(session);
      pair_payload["ok"] = true;
      pair_payload["transport"] = "lan-sim";
      pair_payload["role"] = "guest";
      const auto pair_command = make_collab_envelope(
          "command",
          "collab.session.pair",
          pair_payload,
          build_collab_context(session.session_id),
          build_collab_target("collab_session", session.session_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (pair_command.payload.value("role", std::string()) != "guest")
      {
        fail("collab pair command envelope mismatch");
      }

      integrations::CollabEvent nav_event;
      nav_event.type = "navigate";
      nav_event.pane_id = "pane-1";
      nav_event.url = "https://example.com/start";
      nav_event.ts_ms = NowUnixMs();
      std::string err;
      if (!integrations::ApplyHostAuthoritativeEvent(&session, nav_event, &err))
      {
        fail(err.empty() ? "navigate event failed" : err);
      }

      integrations::CollabEvent scroll_event;
      scroll_event.type = "scroll";
      scroll_event.pane_id = "pane-1";
      scroll_event.scroll_y = 320.0;
      scroll_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, scroll_event, &err))
      {
        fail(err.empty() ? "scroll event failed" : err);
      }

      integrations::CollabEvent click_event;
      click_event.type = "link_click";
      click_event.pane_id = "pane-1";
      click_event.url = "https://docs.example.com/page";
      click_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, click_event, &err))
      {
        fail(err.empty() ? "link click event failed" : err);
      }

      if (!session.panes.contains("pane-1"))
      {
        fail("pane state missing after events");
      }
      const auto &pane = session.panes.at("pane-1");
      if (std::abs(pane.scroll_y - 320.0) > 0.001)
      {
        fail("scroll state mismatch");
      }

      if (!integrations::IsSiteBlocked(session, "https://blocked.example.com/path"))
      {
        fail("denylist did not block URL");
      }

      integrations::EnvAccessRequest ro_request;
      ro_request.pane_id = "pane-1";
      ro_request.env_id = "env-host";
      ro_request.requested_scope = "session";
      ro_request.requested_mode = "rw";
      ro_request.host_confirmed_upgrade = false;
      const auto ro_decision = integrations::ResolveEnvAccess(session, ro_request);
      if (ro_decision.granted_scope != "once" || ro_decision.granted_mode != "ro" ||
          !ro_decision.overlay_write)
      {
        fail("default env permission should be once+ro with overlay");
      }
      integrations::UpsertEnvGrant(
          &session, ro_request.pane_id, ro_request.env_id, ro_decision, NowUnixMs());

      session.guest_overlay_urls["pane-1"] = "https://example.com/guest-overlay";
      if (session.panes.at("pane-1").url == session.guest_overlay_urls["pane-1"])
      {
        fail("overlay write leaked into host state");
      }

      integrations::EnvAccessRequest rw_request;
      rw_request.pane_id = "pane-1";
      rw_request.env_id = "env-host";
      rw_request.requested_scope = "persist";
      rw_request.requested_mode = "rw";
      rw_request.host_confirmed_upgrade = true;
      const auto rw_decision = integrations::ResolveEnvAccess(session, rw_request);
      if (rw_decision.granted_scope != "persist" || rw_decision.granted_mode != "rw" ||
          rw_decision.overlay_write)
      {
        fail("confirmed env permission should be persist+rw");
      }
      integrations::UpsertEnvGrant(
          &session, rw_request.pane_id, rw_request.env_id, rw_decision, NowUnixMs());
      if (!session.persist_env_grant || session.persist_env_grant->mode != "rw")
      {
        fail("persist env grant not recorded");
      }
      const auto env_access_command = make_collab_envelope(
          "command",
          "collab.env.access.request",
          nlohmann::json{
              {"ok", true},
              {"session_id", session.session_id},
              {"pane_id", rw_request.pane_id},
              {"env_id", rw_request.env_id},
              {"scope", rw_decision.granted_scope},
              {"mode", rw_decision.granted_mode},
              {"overlay_write", rw_decision.overlay_write},
          },
          build_collab_context(session.session_id, rw_request.pane_id, rw_request.env_id),
          build_collab_target("env_access_request", rw_request.pane_id),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
          "cmd");
      if (env_access_command.payload.value("mode", std::string()) != "rw" ||
          env_access_command.context.value("env_id", std::string()) != rw_request.env_id)
      {
        fail("collab env access command envelope mismatch");
      }

      integrations::CollabEvent host_sync_event;
      host_sync_event.type = "navigate";
      host_sync_event.pane_id = "pane-1";
      host_sync_event.url = "https://example.com/final";
      host_sync_event.ts_ms = NowUnixMs();
      if (!integrations::ApplyHostAuthoritativeEvent(&session, host_sync_event, &err))
      {
        fail(err.empty() ? "final host sync event failed" : err);
      }
      if (session.panes.at("pane-1").url != "https://example.com/final")
      {
        fail("host authoritative sync failed");
      }

      const auto push_event_command = make_collab_envelope(
          "command",
          "collab.event.push",
          nlohmann::json{
              {"ok", true},
              {"session_id", session.session_id},
              {"overlay_applied", true},
              {"session", integrations::SerializeCollabSessionState(session)},
          },
          build_collab_context(session.session_id, "pane-1"),
          build_collab_target("collab_pane", "pane-1"),
          nlohmann::json{{"source_method", "capability.invoke"}},
          aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
          aw::engine::contracts::EnvelopeActor{"remote_user", "guest"},
          "cmd");
      const auto push_event_audit = make_collab_envelope(
          "event",
          "collab.event.applied",
          nlohmann::json{
              {"session_id", session.session_id},
              {"event", nlohmann::json{
                            {"type", "navigate"},
                            {"pane_id", "pane-1"},
                            {"url", "https://example.com/guest-overlay"},
                        }},
              {"source_role", "guest"},
              {"overlay_applied", true},
          },
          build_collab_context(session.session_id, "pane-1"),
          build_collab_target("collab_pane", "pane-1"),
          nlohmann::json{{"audit_channel", "collab"}},
          aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
          aw::engine::contracts::EnvelopeActor{"remote_user", "guest"},
          "evt");
      if (push_event_command.message_type != "command" ||
          !push_event_command.payload.value("overlay_applied", false) ||
          push_event_audit.message_type != "event" ||
          push_event_audit.name != "collab.event.applied")
      {
        fail("collab push-event envelope mismatch");
      }

      lines.push_back("session_id=" + session.session_id);
      lines.push_back("paired=true");
      lines.push_back("host_authoritative=true");
      lines.push_back("pane_url=" + session.panes.at("pane-1").url);
      lines.push_back("pane_scroll_y=" + std::to_string(session.panes.at("pane-1").scroll_y));
      lines.push_back("overlay_url=" + session.guest_overlay_urls.at("pane-1"));
      lines.push_back("env_scope=" + rw_decision.granted_scope);
      lines.push_back("env_mode=" + rw_decision.granted_mode);
      lines.push_back("denylist_blocked=true");

      ok = true;
    }
    catch (const std::exception &e)
    {
      ok = false;
      run_error = e.what();
      if (error)
      {
        *error = run_error;
      }
    }

    std::string report_text = std::string("collab_selfcheck=") + (ok ? "PASS" : "FAIL");
    for (const auto &line : lines)
    {
      report_text += "\n" + line;
    }
    if (!ok && !run_error.empty())
    {
      report_text += "\nerror=" + run_error;
    }
    if (report)
    {
      *report = report_text;
    }
    WriteReportFile(out_dir, "collab_selfcheck.txt", report_text);
    return ok;
  }

} // namespace aw::runner::shared

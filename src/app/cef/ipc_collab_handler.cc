#include "app/cef/ipc_collab_handler.h"

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "contracts/envelope.h"
#include "integrations/agent_runtime.h"
#include "integrations/collab_runtime.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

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

    nlohmann::json BuildCollabContext(const std::string &session_id = std::string(),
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
    }

    nlohmann::json BuildCollabTarget(const std::string &entity_type,
                                     const std::string &entity_id)
    {
      nlohmann::json target = nlohmann::json::object();
      if (!entity_type.empty())
      {
        target["entity_type"] = entity_type;
      }
      if (!entity_id.empty())
      {
        target["entity_id"] = entity_id;
      }
      return target;
    }

    nlohmann::json CollabSessionPayload(const integrations::CollabSessionState &session)
    {
      nlohmann::json out = integrations::SerializeCollabSessionState(session);
      out["ok"] = true;
      out["transport"] = "lan-sim";
      return out;
    }

    void SuccessEnvelope(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                         const std::string &message_type,
                         const std::string &name,
                         nlohmann::json payload,
                         nlohmann::json context = nlohmann::json::object(),
                         nlohmann::json target = nlohmann::json::object(),
                         nlohmann::json meta = nlohmann::json::object(),
                         aw::engine::contracts::EnvelopeSource source =
                             aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                         aw::engine::contracts::EnvelopeActor actor =
                             aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                         std::optional<std::string> correlation_id = std::nullopt,
                         std::optional<std::string> causation_id = std::nullopt,
                         const std::string &message_id_prefix = "msg")
    {
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          message_type,
          name,
          std::move(source),
          std::move(actor),
          std::move(context),
          std::move(target),
          std::move(payload),
          std::move(meta),
          std::move(correlation_id),
          std::move(causation_id),
          message_id_prefix);
      callback->Success(aw::util::DumpCanonical(
          aw::engine::contracts::EnvelopeToJson(envelope)));
    }

    void AppendCollabAuditIfEnabled(const nlohmann::json &settings,
                                    const std::string &name,
                                    nlohmann::json payload,
                                    nlohmann::json context = nlohmann::json::object(),
                                    nlohmann::json target = nlohmann::json::object(),
                                    aw::engine::contracts::EnvelopeSource source =
                                        aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
                                    aw::engine::contracts::EnvelopeActor actor =
                                        aw::engine::contracts::EnvelopeActor{"system", "collab-runtime"},
                                    std::optional<std::string> correlation_id = std::nullopt,
                                    std::optional<std::string> causation_id = std::nullopt)
    {
      const auto config = integrations::ParseAgentAuditConfig(settings);
      if (!config.audit_collab_events)
      {
        return;
      }
      const auto envelope = aw::engine::contracts::MakeEnvelope(
          "event",
          name,
          std::move(source),
          std::move(actor),
          std::move(context),
          std::move(target),
          std::move(payload),
          nlohmann::json{{"audit_channel", "collab"}},
          std::move(correlation_id),
          std::move(causation_id),
          "evt");
      nlohmann::json entry = nlohmann::json::object();
      entry["ts"] = envelope.timestamp;
      entry["level"] = "audit";
      entry["channel"] = "collab";
      entry["kind"] = name;
      entry["run_id"] = "collab_api";
      entry["origin"] = "";
      entry["url"] = "";
      entry["adapter_id"] = "";
      entry["state_id"] = "";
      entry["payload"] = aw::engine::contracts::EnvelopeToJson(envelope);
      std::string ignored;
      integrations::AppendAuditEntry(config, entry, &ignored);
    }

  } // namespace

  bool HandleCollabQuery(const std::string &method,
                         const nlohmann::json &params,
                         CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                         const CollabHandlerDeps &deps)
  {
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
      session.updated_at_ms = deps.now_unix_ms ? deps.now_unix_ms() : 0;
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
          deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object(),
          "collab.host.started",
          nlohmann::json{{"session_id", session.session_id},
                         {"host_name", session.host_name}},
          BuildCollabContext(session.session_id),
          BuildCollabTarget("collab_session", session.session_id),
          aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
          aw::engine::contracts::EnvelopeActor{"user", "local-shell"});

      auto resp = CollabSessionPayload(session);
      resp["role"] = "host";
      SuccessEnvelope(callback,
                      "command",
                      "collab.host.start",
                      std::move(resp),
                      BuildCollabContext(session.session_id),
                      BuildCollabTarget("collab_session", session.session_id),
                      nlohmann::json{{"source_method", "collab.hostStart"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "cmd");
      return true;
    }

    if (method == "collab.lanDiscover")
    {
      nlohmann::json resp = nlohmann::json::object();
      resp["ok"] = true;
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
      SuccessEnvelope(callback,
                      "query",
                      "collab.peer.discover",
                      std::move(resp),
                      nlohmann::json::object(),
                      BuildCollabTarget("collab_peer_registry", "local-lan"),
                      nlohmann::json{{"source_method", "collab.lanDiscover"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "qry");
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
      it->second.updated_at_ms = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      AppendCollabAuditIfEnabled(
          deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object(),
          "collab.session.paired",
          nlohmann::json{{"session_id", it->second.session_id}},
          BuildCollabContext(it->second.session_id),
          BuildCollabTarget("collab_session", it->second.session_id),
          aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
          aw::engine::contracts::EnvelopeActor{"remote_user", "guest"});
      auto resp = CollabSessionPayload(it->second);
      resp["role"] = "guest";
      SuccessEnvelope(callback,
                      "command",
                      "collab.session.pair",
                      std::move(resp),
                      BuildCollabContext(it->second.session_id),
                      BuildCollabTarget("collab_session", it->second.session_id),
                      nlohmann::json{{"source_method", "collab.pair"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "cmd");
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
      SuccessEnvelope(callback,
                      "query",
                      "collab.session.state",
                      CollabSessionPayload(it->second),
                      BuildCollabContext(it->second.session_id),
                      BuildCollabTarget("collab_session", it->second.session_id),
                      nlohmann::json{{"source_method", "collab.getState"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "qry");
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
      it->second.updated_at_ms = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      SuccessEnvelope(callback,
                      "command",
                      "collab.session.policy.set",
                      CollabSessionPayload(it->second),
                      BuildCollabContext(it->second.session_id),
                      BuildCollabTarget("collab_session", it->second.session_id),
                      nlohmann::json{{"source_method", "collab.setSitePolicies"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "cmd");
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
      integrations::UpsertEnvGrant(&it->second,
                                   pane_id,
                                   env_id,
                                   decision,
                                   deps.now_unix_ms ? deps.now_unix_ms() : 0);

      nlohmann::json resp = nlohmann::json::object();
      resp["ok"] = true;
      resp["session_id"] = session_id;
      resp["pane_id"] = pane_id;
      resp["env_id"] = env_id;
      resp["scope"] = decision.granted_scope;
      resp["mode"] = decision.granted_mode;
      resp["overlay_write"] = decision.overlay_write;
      SuccessEnvelope(callback,
                      "command",
                      "collab.env.access.request",
                      std::move(resp),
                      BuildCollabContext(session_id, pane_id, env_id),
                      BuildCollabTarget("env_access_request", pane_id),
                      nlohmann::json{{"source_method", "collab.requestEnvAccess"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "cmd");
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
      const bool pane_read_only =
          grant_it != it->second.pane_env_grants.end() && grant_it->second.mode == "ro";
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
      it->second.updated_at_ms = deps.now_unix_ms ? deps.now_unix_ms() : 0;
      AppendCollabAuditIfEnabled(
          deps.load_ui_settings ? deps.load_ui_settings() : nlohmann::json::object(),
          "collab.event.applied",
          nlohmann::json{{"session_id", session_id},
                         {"event", params.at("event")},
                         {"source_role", source_role},
                         {"overlay_applied", overlay_applied}},
          BuildCollabContext(session_id, event.pane_id),
          BuildCollabTarget("collab_pane", event.pane_id),
          aw::engine::contracts::EnvelopeSource{"collab", "local-collab-runtime"},
          aw::engine::contracts::EnvelopeActor{
              source_role == "guest" ? "remote_user" : "user",
              source_role == "guest" ? "guest" : "local-shell"});

      nlohmann::json resp = nlohmann::json::object();
      resp["ok"] = true;
      resp["session_id"] = session_id;
      resp["overlay_applied"] = overlay_applied;
      resp["session"] = integrations::SerializeCollabSessionState(it->second);
      SuccessEnvelope(callback,
                      "command",
                      "collab.event.push",
                      std::move(resp),
                      BuildCollabContext(session_id, event.pane_id),
                      BuildCollabTarget("collab_pane", event.pane_id),
                      nlohmann::json{{"source_method", "collab.pushEvent"}},
                      aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
                      aw::engine::contracts::EnvelopeActor{
                          source_role == "guest" ? "remote_user" : "user",
                          source_role == "guest" ? "guest" : "local-shell"},
                      std::nullopt,
                      std::nullopt,
                      "cmd");
      return true;
    }

    return false;
  }

} // namespace aw

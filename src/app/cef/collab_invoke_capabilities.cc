#include "app/cef/collab_invoke_capabilities.h"

#include <vector>

#include "integrations/collab_command_service.h"
#include "integrations/collab_runtime.h"
#include "integrations/collab_session_registry.h"

namespace aw
{
  namespace
  {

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

    nlohmann::json CollabSessionCommandResult(const integrations::CollabSessionState &session,
                                             const std::string &role = std::string())
    {
      nlohmann::json result = integrations::SerializeCollabSessionState(session);
      result["transport"] = "lan-sim";
      if (!role.empty())
      {
        result["role"] = role;
      }
      return result;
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

  } // namespace

  CollabCapabilityInvokeResult TryHandleCollabCapabilityInvoke(
      const std::string &capability_id,
      const nlohmann::json &input,
      const CapabilityHandlerDeps &deps)
  {
    CollabCapabilityInvokeResult output;

    if (capability_id == "builtin.collab.session.host.start")
    {
      output.handled = true;
      integrations::CollabSessionState session;
      std::string collab_err;
      output.ok = integrations::StartCollabSession(
          input.value("host_name", std::string("Host")),
          input.contains("site_allowlist") ? JsonArrayToStrings(input.at("site_allowlist"))
                                           : std::vector<std::string>{},
          input.contains("site_denylist") ? JsonArrayToStrings(input.at("site_denylist"))
                                          : std::vector<std::string>{},
          deps.now_unix_ms ? deps.now_unix_ms() : 0,
          &session,
          &collab_err);
      if (output.ok)
      {
        output.result = CollabSessionCommandResult(session, "host");
      }
      else
      {
        output.error_code = 400;
        output.invoke_error = collab_err.empty() ? std::optional<std::string>("collab host start failed")
                                                 : std::optional<std::string>(collab_err);
      }
      return output;
    }

    if (capability_id == "builtin.collab.session.pair")
    {
      output.handled = true;
      integrations::CollabSessionState session;
      std::string collab_err;
      output.ok = integrations::PairCollabSession(
          input.value("session_id", std::string()),
          input.value("guest_name", std::string("Guest")),
          deps.now_unix_ms ? deps.now_unix_ms() : 0,
          &session,
          &collab_err);
      if (output.ok)
      {
        output.result = CollabSessionCommandResult(session, "guest");
      }
      else
      {
        output.error_code = collab_err == "session not found" ? 404 : 400;
        output.invoke_error = collab_err.empty() ? std::optional<std::string>("collab pair failed")
                                                 : std::optional<std::string>(collab_err);
      }
      return output;
    }

    if (capability_id == "builtin.collab.session.policy.set")
    {
      output.handled = true;
      integrations::CollabSessionState session;
      std::string collab_err;
      output.ok = integrations::SetCollabSitePolicies(
          input.value("session_id", std::string()),
          input.contains("site_allowlist")
              ? std::optional<std::vector<std::string>>(JsonArrayToStrings(input.at("site_allowlist")))
              : std::nullopt,
          input.contains("site_denylist")
              ? std::optional<std::vector<std::string>>(JsonArrayToStrings(input.at("site_denylist")))
              : std::nullopt,
          deps.now_unix_ms ? deps.now_unix_ms() : 0,
          &session,
          &collab_err);
      if (output.ok)
      {
        output.result = CollabSessionCommandResult(session);
      }
      else
      {
        output.error_code = collab_err == "session not found" ? 404 : 400;
        output.invoke_error = collab_err.empty() ? std::optional<std::string>("collab policy update failed")
                                                 : std::optional<std::string>(collab_err);
      }
      return output;
    }

    if (capability_id == "builtin.collab.env.access.request")
    {
      output.handled = true;
      integrations::EnvAccessRequest request;
      request.pane_id = input.value("pane_id", std::string());
      request.env_id = input.value("env_id", std::string());
      request.requested_scope = input.value("scope", std::string("once"));
      request.requested_mode = input.value("mode", std::string("ro"));
      request.host_confirmed_upgrade = input.value("host_confirmed_upgrade", false);
      integrations::EnvAccessDecision decision;
      integrations::CollabSessionState session;
      std::string collab_err;
      output.ok = integrations::RequestCollabEnvAccess(
          input.value("session_id", std::string()),
          request,
          deps.now_unix_ms ? deps.now_unix_ms() : 0,
          &decision,
          &session,
          &collab_err);
      if (output.ok)
      {
        output.result = nlohmann::json{
            {"session_id", session.session_id},
            {"pane_id", request.pane_id},
            {"env_id", request.env_id},
            {"scope", decision.granted_scope},
            {"mode", decision.granted_mode},
            {"overlay_write", decision.overlay_write},
        };
      }
      else
      {
        output.error_code = collab_err == "session not found" ? 404 : 400;
        output.invoke_error = collab_err.empty() ? std::optional<std::string>("collab env access failed")
                                                 : std::optional<std::string>(collab_err);
      }
      return output;
    }

    if (capability_id == "builtin.collab.event.push")
    {
      output.handled = true;
      integrations::CollabEvent event;
      std::string parse_err;
      if (!input.contains("event") || !ParseCollabEvent(input.at("event"), &event, &parse_err))
      {
        output.ok = false;
        output.error_code = 400;
        output.invoke_error = parse_err.empty() ? std::optional<std::string>("collab event invalid")
                                                : std::optional<std::string>(parse_err);
        return output;
      }

      bool overlay_applied = false;
      integrations::CollabSessionState session;
      std::string collab_err;
      output.ok = integrations::PushCollabEvent(
          input.value("session_id", std::string()),
          event,
          input.value("source_role", std::string("guest")),
          deps.now_unix_ms ? deps.now_unix_ms() : 0,
          &overlay_applied,
          &session,
          &collab_err);
      if (output.ok)
      {
        output.result = nlohmann::json{
            {"session_id", session.session_id},
            {"overlay_applied", overlay_applied},
            {"session", integrations::SerializeCollabSessionState(session)},
        };
      }
      else
      {
        if (collab_err == "session not found")
        {
          output.error_code = 404;
        }
        else if (collab_err == "session not paired")
        {
          output.error_code = 409;
        }
        else if (collab_err == "site blocked by collab policy" ||
                 collab_err == "collab event rejected")
        {
          output.error_code = 403;
        }
        else
        {
          output.error_code = 400;
        }
        output.invoke_error = collab_err.empty() ? std::optional<std::string>("collab event push failed")
                                                 : std::optional<std::string>(collab_err);
      }
      return output;
    }

    return output;
  }

} // namespace aw

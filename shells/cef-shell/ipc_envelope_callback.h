#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "audit/action_log.h"
#include "contracts/envelope.h"
#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"
#include "spdlog/spdlog.h"
#include "util/json.h"
#include "util/json_canon.h"

namespace aw
{

  // Static description of how one IPC domain wraps handler responses into the
  // shared envelope contract (docs/contracts/command-query-event-envelope.md):
  // command vs query plane naming plus the audit channel the finished envelope
  // is appended to. A null audit_channel skips the audit append entirely.
  struct IpcEnvelopeSpec
  {
    const char *message_type;  // "command" or "query"
    const char *plane;         // e.g. "domain", "snapshot-domain"
    const char *audit_channel; // e.g. "snapshot"; nullptr = no audit append
    const char *audit_kind;    // e.g. "snapshot.command"
    const char *audit_run_id;  // e.g. "snapshot_command_api"
  };

  inline std::string BuildIpcEnvelopeJson(const IpcEnvelopeSpec &spec,
                                          const std::string &name,
                                          nlohmann::json payload,
                                          nlohmann::json context,
                                          nlohmann::json target,
                                          std::optional<std::string> correlation_id,
                                          std::optional<std::string> trace_id)
  {
    const bool is_query = std::string_view(spec.message_type) == "query";
    nlohmann::json meta = nlohmann::json{
        {"source_method", name},
        {is_query ? "query_plane" : "command_plane", spec.plane},
    };
    if (trace_id && !trace_id->empty())
    {
      meta["trace_id"] = *trace_id;
    }
    const auto envelope = aw::engine::contracts::MakeEnvelope(
        spec.message_type,
        name,
        aw::engine::contracts::EnvelopeSource{"shell", "cef-shell"},
        aw::engine::contracts::EnvelopeActor{"user", "local-shell"},
        std::move(context),
        std::move(target),
        std::move(payload),
        std::move(meta),
        std::move(correlation_id),
        std::nullopt,
        is_query ? "qry" : "cmd");
    const auto envelope_json = aw::engine::contracts::EnvelopeToJson(envelope);
    if (spec.audit_channel != nullptr)
    {
      audit::GlobalActionLog().Append(nlohmann::json{
          {"ts", envelope.timestamp},
          {"level", "audit"},
          {"channel", spec.audit_channel},
          {"kind", spec.audit_kind},
          {"run_id", spec.audit_run_id},
          {"origin", ""},
          {"url", ""},
          {"adapter_id", ""},
          {"state_id", ""},
          {"payload", envelope_json},
      });
    }
    return util::DumpCanonical(envelope_json);
  }

  // Wraps a router callback so every completion — success, failure, or an
  // unexpected binary payload — reaches the renderer as one `ok`-bearing
  // envelope delivered through Success(). Raw Failure() rejections would drop
  // the envelope, source_method, and correlation_id the contract requires.
  class IpcEnvelopeCallback final : public CefMessageRouterBrowserSide::Callback
  {
  public:
    IpcEnvelopeCallback(CefRefPtr<CefMessageRouterBrowserSide::Callback> inner,
                        const IpcEnvelopeSpec &spec,
                        std::string name,
                        nlohmann::json context,
                        nlohmann::json target,
                        std::optional<std::string> correlation_id,
                        std::optional<std::string> trace_id)
        : inner_(std::move(inner)),
          spec_(spec),
          name_(std::move(name)),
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
      inner_->Success(BuildIpcEnvelopeJson(spec_,
                                           name_,
                                           std::move(payload),
                                           context_,
                                           target_,
                                           correlation_id_,
                                           trace_id_)
                          .c_str());
    }

    void Success(const void */*data*/, size_t size) override
    {
      spdlog::warn("{}: unexpected binary response ({} bytes); emitting failure envelope",
                   name_,
                   size);
      Failure(500, "binary response cannot be delivered as an envelope");
    }

    void Failure(int error_code, const CefString &error_message) override
    {
      inner_->Success(BuildIpcEnvelopeJson(spec_,
                                           name_,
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
    IpcEnvelopeSpec spec_;
    std::string name_;
    nlohmann::json context_;
    nlohmann::json target_;
    std::optional<std::string> correlation_id_;
    std::optional<std::string> trace_id_;

    IMPLEMENT_REFCOUNTING(IpcEnvelopeCallback);
  };

} // namespace aw

#include "contracts/envelope.h"

#include <atomic>
#include <array>
#include <chrono>
#include <cstdio>

namespace aw::engine::contracts
{
  namespace
  {

    bool IsValidMessageType(const std::string &message_type)
    {
      static constexpr std::array<const char *, 3> kAllowed{
          "command",
          "query",
          "event",
      };
      for (const char *candidate : kAllowed)
      {
        if (message_type == candidate)
        {
          return true;
        }
      }
      return false;
    }

    std::optional<std::string> OptionalString(const nlohmann::json &input, const char *key,
                                              std::string *error)
    {
      if (!input.contains(key) || input.at(key).is_null())
      {
        return std::nullopt;
      }
      if (!input.at(key).is_string())
      {
        if (error)
        {
          *error = std::string(key) + " must be string or null";
        }
        return std::nullopt;
      }
      return input.at(key).get<std::string>();
    }

  } // namespace

  std::string NewEnvelopeTimestampUtc()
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

  std::string NewEnvelopeMessageId(const std::string &prefix)
  {
    static std::atomic<uint64_t> g_message_seq{1};
    return prefix + "_" + std::to_string(g_message_seq.fetch_add(1));
  }

  Envelope MakeEnvelope(const std::string &message_type,
                        const std::string &name,
                        EnvelopeSource source,
                        EnvelopeActor actor,
                        nlohmann::json context,
                        nlohmann::json target,
                        nlohmann::json payload,
                        nlohmann::json meta,
                        std::optional<std::string> correlation_id,
                        std::optional<std::string> causation_id,
                        const std::string &message_id_prefix)
  {
    Envelope envelope;
    envelope.message_type = message_type;
    envelope.name = name;
    envelope.message_id = NewEnvelopeMessageId(message_id_prefix);
    envelope.correlation_id = std::move(correlation_id);
    envelope.causation_id = std::move(causation_id);
    envelope.timestamp = NewEnvelopeTimestampUtc();
    envelope.source = std::move(source);
    envelope.actor = std::move(actor);
    envelope.context = std::move(context);
    envelope.target = std::move(target);
    envelope.payload = std::move(payload);
    envelope.meta = std::move(meta);
    return envelope;
  }

  bool ValidateEnvelope(const Envelope &envelope, std::string *error)
  {
    if (envelope.envelope_version != kEnvelopeVersion)
    {
      if (error)
      {
        *error = "unsupported envelope_version";
      }
      return false;
    }
    if (!IsValidMessageType(envelope.message_type))
    {
      if (error)
      {
        *error = "message_type must be command, query, or event";
      }
      return false;
    }
    if (envelope.name.empty() || envelope.message_id.empty() || envelope.timestamp.empty())
    {
      if (error)
      {
        *error = "name, message_id, and timestamp are required";
      }
      return false;
    }
    if (envelope.source.kind.empty() || envelope.source.id.empty())
    {
      if (error)
      {
        *error = "source.kind and source.id are required";
      }
      return false;
    }
    if (envelope.actor.actor_type.empty() || envelope.actor.actor_id.empty())
    {
      if (error)
      {
        *error = "actor.actor_type and actor.actor_id are required";
      }
      return false;
    }
    if (!envelope.context.is_object() || !envelope.target.is_object() ||
        !envelope.meta.is_object())
    {
      if (error)
      {
        *error = "context, target, and meta must be objects";
      }
      return false;
    }
    return true;
  }

  bool ParseEnvelope(const nlohmann::json &input, Envelope *out, std::string *error)
  {
    if (!out)
    {
      if (error)
      {
        *error = "output envelope is null";
      }
      return false;
    }
    if (!input.is_object())
    {
      if (error)
      {
        *error = "envelope input must be an object";
      }
      return false;
    }
    Envelope envelope;
    envelope.envelope_version = input.value("envelope_version", std::string());
    envelope.message_type = input.value("message_type", std::string());
    envelope.name = input.value("name", std::string());
    envelope.message_id = input.value("message_id", std::string());
    envelope.correlation_id = OptionalString(input, "correlation_id", error);
    if (error && !error->empty())
    {
      return false;
    }
    envelope.causation_id = OptionalString(input, "causation_id", error);
    if (error && !error->empty())
    {
      return false;
    }
    envelope.timestamp = input.value("timestamp", std::string());
    if (!input.contains("source") || !input.at("source").is_object())
    {
      if (error)
      {
        *error = "source must be an object";
      }
      return false;
    }
    envelope.source.kind = input.at("source").value("kind", std::string());
    envelope.source.id = input.at("source").value("id", std::string());
    if (!input.contains("actor") || !input.at("actor").is_object())
    {
      if (error)
      {
        *error = "actor must be an object";
      }
      return false;
    }
    envelope.actor.actor_type = input.at("actor").value("actor_type", std::string());
    envelope.actor.actor_id = input.at("actor").value("actor_id", std::string());
    envelope.context = input.value("context", nlohmann::json::object());
    envelope.target = input.value("target", nlohmann::json::object());
    envelope.payload = input.value("payload", nlohmann::json::object());
    envelope.meta = input.value("meta", nlohmann::json::object());
    if (!ValidateEnvelope(envelope, error))
    {
      return false;
    }
    *out = std::move(envelope);
    return true;
  }

  nlohmann::json EnvelopeToJson(const Envelope &envelope)
  {
    nlohmann::json out = nlohmann::json::object();
    out["envelope_version"] = envelope.envelope_version;
    out["message_type"] = envelope.message_type;
    out["name"] = envelope.name;
    out["message_id"] = envelope.message_id;
    out["correlation_id"] = envelope.correlation_id ? nlohmann::json(*envelope.correlation_id)
                                                    : nlohmann::json(nullptr);
    out["causation_id"] = envelope.causation_id ? nlohmann::json(*envelope.causation_id)
                                                : nlohmann::json(nullptr);
    out["timestamp"] = envelope.timestamp;
    out["source"] = nlohmann::json{
        {"kind", envelope.source.kind},
        {"id", envelope.source.id},
    };
    out["actor"] = nlohmann::json{
        {"actor_type", envelope.actor.actor_type},
        {"actor_id", envelope.actor.actor_id},
    };
    out["context"] = envelope.context;
    out["target"] = envelope.target;
    out["payload"] = envelope.payload;
    out["meta"] = envelope.meta;
    return out;
  }

} // namespace aw::engine::contracts

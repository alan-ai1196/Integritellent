#include "contracts/envelope.h"

#include <atomic>
#include <chrono>
#include <cstdio>

#include "util/time_utils.h"

namespace aw::engine::contracts
{

  std::string NewEnvelopeTimestampUtc()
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

  nlohmann::json EnvelopeToJson(const Envelope &envelope)
  {
    nlohmann::json out = nlohmann::json::object();
    out["envelope_version"] = envelope.envelope_version;
    out["message_type"] = envelope.message_type;
    out["name"] = envelope.name;
    out["message_id"] = envelope.message_id;
    if (envelope.correlation_id)
    {
      out["correlation_id"] = *envelope.correlation_id;
    }
    if (envelope.causation_id)
    {
      out["causation_id"] = *envelope.causation_id;
    }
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

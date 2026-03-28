#pragma once

#include <optional>
#include <string>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  inline constexpr char kEnvelopeVersion[] = "1.0";

  struct EnvelopeSource
  {
    std::string kind;
    std::string id;
  };

  struct EnvelopeActor
  {
    std::string actor_type;
    std::string actor_id;
  };

  struct Envelope
  {
    std::string envelope_version = kEnvelopeVersion;
    std::string message_type;
    std::string name;
    std::string message_id;
    std::optional<std::string> correlation_id;
    std::optional<std::string> causation_id;
    std::string timestamp;
    EnvelopeSource source;
    EnvelopeActor actor;
    nlohmann::json context = nlohmann::json::object();
    nlohmann::json target = nlohmann::json::object();
    nlohmann::json payload = nlohmann::json::object();
    nlohmann::json meta = nlohmann::json::object();
  };

  std::string NewEnvelopeTimestampUtc();
  std::string NewEnvelopeMessageId(const std::string &prefix);
  Envelope MakeEnvelope(const std::string &message_type,
                        const std::string &name,
                        EnvelopeSource source,
                        EnvelopeActor actor,
                        nlohmann::json context,
                        nlohmann::json target,
                        nlohmann::json payload,
                        nlohmann::json meta = nlohmann::json::object(),
                        std::optional<std::string> correlation_id = std::nullopt,
                        std::optional<std::string> causation_id = std::nullopt,
                        const std::string &message_id_prefix = "msg");
  bool ValidateEnvelope(const Envelope &envelope, std::string *error);
  bool ParseEnvelope(const nlohmann::json &input, Envelope *out, std::string *error);
  nlohmann::json EnvelopeToJson(const Envelope &envelope);

} // namespace aw::engine::contracts

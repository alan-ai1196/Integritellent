#pragma once

#include <optional>
#include <string>

#include "contracts/envelope.h"
#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  std::string ActionTypeToEventName(const std::string &action_type);
  nlohmann::json BuildActionContext(const nlohmann::json &action,
                                    const nlohmann::json &result);
  nlohmann::json BuildActionTarget(const std::string &action_type,
                                   const nlohmann::json &action,
                                   const nlohmann::json &result);
  std::optional<std::string> ResolveActionCorrelationId(const nlohmann::json &action,
                                                        const nlohmann::json &result);
  nlohmann::json BuildActionMessagePayload(const nlohmann::json &action,
                                           const nlohmann::json &result,
                                           bool ok,
                                           std::optional<int> error_code = std::nullopt,
                                           std::optional<std::string> error = std::nullopt,
                                           std::optional<std::string> agent_id = std::nullopt);
  Envelope MakeActionCommandEnvelope(const nlohmann::json &action,
                                     const nlohmann::json &result,
                                     bool ok,
                                     EnvelopeSource source,
                                     EnvelopeActor actor,
                                     nlohmann::json meta = nlohmann::json::object(),
                                     std::optional<int> error_code = std::nullopt,
                                     std::optional<std::string> error = std::nullopt,
                                     std::optional<std::string> correlation_id = std::nullopt,
                                     std::optional<std::string> causation_id = std::nullopt,
                                     std::optional<std::string> agent_id = std::nullopt);
  Envelope MakeActionEventEnvelope(const nlohmann::json &action,
                                   const nlohmann::json &result,
                                   bool ok,
                                   EnvelopeSource source,
                                   EnvelopeActor actor,
                                   nlohmann::json meta = nlohmann::json::object(),
                                   std::optional<int> error_code = std::nullopt,
                                   std::optional<std::string> error = std::nullopt,
                                   std::optional<std::string> correlation_id = std::nullopt,
                                   std::optional<std::string> causation_id = std::nullopt,
                                   std::optional<std::string> agent_id = std::nullopt);

} // namespace aw::engine::contracts

#pragma once

#include <string>
#include <string_view>

#include "nlohmann/json.hpp"

namespace aw::engine::contracts
{

  enum class ContractStringFieldState
  {
    kMissing,
    kEmpty,
    kInvalid,
    kValid,
  };

  std::string_view ContractStringFieldStateToString(ContractStringFieldState state);

  ContractStringFieldState ReadContractStringField(const nlohmann::json &input,
                                                   std::string_view key,
                                                   std::string *out);

  void SetContractParseError(std::string *error,
                             std::string_view field,
                             ContractStringFieldState state,
                             std::string_view expected);

} // namespace aw::engine::contracts

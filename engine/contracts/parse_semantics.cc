#include "contracts/parse_semantics.h"

namespace aw::engine::contracts
{

  std::string_view ContractStringFieldStateToString(ContractStringFieldState state)
  {
    switch (state)
    {
    case ContractStringFieldState::kMissing:
      return "missing";
    case ContractStringFieldState::kEmpty:
      return "empty";
    case ContractStringFieldState::kInvalid:
      return "invalid";
    case ContractStringFieldState::kValid:
    default:
      return "valid";
    }
  }

  ContractStringFieldState ReadContractStringField(const nlohmann::json &input,
                                                   std::string_view key,
                                                   std::string *out)
  {
    if (out)
    {
      out->clear();
    }

    if (!input.is_object())
    {
      return ContractStringFieldState::kInvalid;
    }

    const auto it = input.find(std::string(key));
    if (it == input.end())
    {
      return ContractStringFieldState::kMissing;
    }
    if (!it->is_string())
    {
      return ContractStringFieldState::kInvalid;
    }

    const auto value = it->get<std::string>();
    if (value.empty())
    {
      return ContractStringFieldState::kEmpty;
    }

    if (out)
    {
      *out = value;
    }
    return ContractStringFieldState::kValid;
  }

  void SetContractParseError(std::string *error,
                             std::string_view field,
                             ContractStringFieldState state,
                             std::string_view expected)
  {
    if (!error)
    {
      return;
    }

    *error = std::string(field) + " " +
             std::string(ContractStringFieldStateToString(state));
    if (!expected.empty())
    {
      *error += "; expected ";
      *error += expected;
    }
  }

} // namespace aw::engine::contracts

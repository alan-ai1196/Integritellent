#pragma once

#include <optional>
#include <string>
#include <vector>

#include "bridge/snapshot.h"
#include "nlohmann/json.hpp"

namespace aw::adapters {

struct FingerprintParts {
  std::string ax_struct_hash;
  std::string title_hash;
  std::string roles_hist_hash;
  std::string anchors_hash;
};

struct Fingerprint {
  std::string method;  // v0: "ax_tree_hash"
  std::string hash;
  std::optional<FingerprintParts> parts;
  std::optional<nlohmann::json> compat;
};

struct Match {
  std::string origin;
  std::vector<std::string> url_prefixes;
};

struct Timeouts {
  std::optional<int> state_ms;
  std::optional<int> transition_ms;
};

struct RetrySpec {
  int max_attempts = 1;
  int backoff_ms = 0;
};

struct LocatorAx {
  std::string role;
  std::string name;
};

struct LocatorText {
  std::string contains;
};

struct LocatorCss {
  std::string selector;
};

struct Locator {
  std::string type;  // "ax"|"text"|"css"
  std::optional<LocatorAx> ax;
  std::optional<LocatorText> text;
  std::optional<LocatorCss> css;
};

struct ElementSpec {
  std::string name;
  std::vector<Locator> locators;
};

struct AssertSpec {
  std::string kind;   // "url_contains"|"title_contains"|"element_exists"
  std::string value;  // v0: string
};

struct TransitionSpec {
  std::string on;       // "click"|"type"
  std::string element;  // element name
  nlohmann::json params;
  std::string then_goto;
  std::vector<AssertSpec> post_assert;
  std::optional<RetrySpec> retry;
};

struct StateSpec {
  std::string id;
  std::vector<AssertSpec> assert;
  std::vector<ElementSpec> elements;
  std::vector<TransitionSpec> transitions;
};

struct AdapterSpec {
  std::string adapter_id;
  std::string spec_version = "0.0";
  int version = 0;
  Match match;
  Fingerprint fingerprint;
  std::optional<Timeouts> timeouts;
  std::string entry_state;
  std::vector<StateSpec> states;
};

nlohmann::json ToJson(const AdapterSpec& spec);
std::optional<AdapterSpec> ParseAdapterSpec(const nlohmann::json& j, std::string* error);
FingerprintParts ComputeFingerprintParts(const bridge::Snapshot& snapshot);

}  // namespace aw::adapters

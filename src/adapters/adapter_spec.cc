#include "adapters/adapter_spec.h"

#include <algorithm>
#include <map>

#include "util/hash.h"

namespace aw::adapters {
namespace {

std::string NormalizeAsciiForHash(std::string s) {
  std::string out;
  out.reserve(s.size());
  bool last_space = false;
  for (unsigned char c : s) {
    if (c == '\r' || c == '\n' || c == '\t') {
      c = ' ';
    }
    if (c == ' ') {
      if (last_space) {
        continue;
      }
      last_space = true;
      out.push_back(' ');
      continue;
    }
    last_space = false;
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<unsigned char>(c - 'A' + 'a');
    }
    out.push_back(static_cast<char>(c));
  }
  if (!out.empty() && out.back() == ' ') {
    out.pop_back();
  }
  return out;
}

}  // namespace

nlohmann::json ToJson(const AdapterSpec& spec) {
  // Minimal JSON representation for MVP; schema validation is done by tools/ajv.
  nlohmann::json j;
  j["adapter_id"] = spec.adapter_id;
  j["spec_version"] = spec.spec_version.empty() ? "0.0" : spec.spec_version;
  j["version"] = spec.version;
  j["match"] = {{"origin", spec.match.origin}};
  if (!spec.match.url_prefixes.empty()) {
    j["match"]["url_prefixes"] = spec.match.url_prefixes;
  }
  j["fingerprint"] = {{"method", spec.fingerprint.method}, {"hash", spec.fingerprint.hash}};
  if (spec.fingerprint.parts) {
    j["fingerprint"]["parts"] = {
        {"ax_struct_hash", spec.fingerprint.parts->ax_struct_hash},
        {"title_hash", spec.fingerprint.parts->title_hash},
        {"roles_hist_hash", spec.fingerprint.parts->roles_hist_hash},
        {"anchors_hash", spec.fingerprint.parts->anchors_hash},
    };
  }
  if (spec.fingerprint.compat) {
    j["fingerprint"]["compat"] = *spec.fingerprint.compat;
  }
  if (spec.timeouts) {
    nlohmann::json tj = nlohmann::json::object();
    if (spec.timeouts->state_ms) {
      tj["state_ms"] = *spec.timeouts->state_ms;
    }
    if (spec.timeouts->transition_ms) {
      tj["transition_ms"] = *spec.timeouts->transition_ms;
    }
    j["timeouts"] = tj;
  }
  j["entry_state"] = spec.entry_state;
  j["states"] = nlohmann::json::array();
  for (const auto& st : spec.states) {
    nlohmann::json sj;
    sj["id"] = st.id;
    sj["assert"] = nlohmann::json::array();
    for (const auto& as : st.assert) {
      sj["assert"].push_back({{"kind", as.kind}, {"value", as.value}});
    }
    sj["elements"] = nlohmann::json::array();
    for (const auto& el : st.elements) {
      nlohmann::json ej;
      ej["name"] = el.name;
      ej["locators"] = nlohmann::json::array();
      for (const auto& loc : el.locators) {
        nlohmann::json lj;
        lj["type"] = loc.type;
        if (loc.ax) {
          lj["ax"] = {{"role", loc.ax->role}, {"name", loc.ax->name}};
        }
        if (loc.text) {
          lj["text"] = {{"contains", loc.text->contains}};
        }
        if (loc.css) {
          lj["css"] = {{"selector", loc.css->selector}};
        }
        ej["locators"].push_back(lj);
      }
      sj["elements"].push_back(ej);
    }
    sj["transitions"] = nlohmann::json::array();
    for (const auto& tr : st.transitions) {
      nlohmann::json tj;
      tj["on"] = tr.on;
      tj["element"] = tr.element;
      tj["params"] = tr.params.is_null() ? nlohmann::json::object() : tr.params;
      tj["then"] = {{"goto", tr.then_goto}};
      tj["post_assert"] = nlohmann::json::array();
      for (const auto& pa : tr.post_assert) {
        tj["post_assert"].push_back({{"kind", pa.kind}, {"value", pa.value}});
      }
      if (tr.retry) {
        tj["retry"] = {{"max_attempts", tr.retry->max_attempts},
                       {"backoff_ms", tr.retry->backoff_ms}};
      }
      sj["transitions"].push_back(tj);
    }
    j["states"].push_back(sj);
  }
  return j;
}

std::optional<AdapterSpec> ParseAdapterSpec(const nlohmann::json& j, std::string* error) {
  try {
    AdapterSpec spec;
    spec.adapter_id = j.at("adapter_id").get<std::string>();
    spec.spec_version = j.value("spec_version", "0.0");
    if (spec.spec_version.empty()) {
      spec.spec_version = "0.0";
    }
    spec.version = j.at("version").get<int>();
    spec.match.origin = j.at("match").at("origin").get<std::string>();
    if (j.at("match").contains("url_prefixes")) {
      for (const auto& p : j.at("match").at("url_prefixes")) {
        if (p.is_string()) {
          spec.match.url_prefixes.push_back(p.get<std::string>());
        }
      }
    }
    spec.fingerprint.method = j.at("fingerprint").at("method").get<std::string>();
    spec.fingerprint.hash = j.at("fingerprint").at("hash").get<std::string>();
    if (j.at("fingerprint").contains("parts")) {
      const auto& parts = j.at("fingerprint").at("parts");
      FingerprintParts out;
      out.ax_struct_hash = parts.value("ax_struct_hash", "");
      out.title_hash = parts.value("title_hash", "");
      out.roles_hist_hash = parts.value("roles_hist_hash", "");
      out.anchors_hash = parts.value("anchors_hash", "");
      spec.fingerprint.parts = out;
    }
    if (j.at("fingerprint").contains("compat")) {
      spec.fingerprint.compat = j.at("fingerprint").at("compat");
    }
    if (j.contains("timeouts")) {
      Timeouts t;
      const auto& to = j.at("timeouts");
      if (to.contains("state_ms")) {
        t.state_ms = to.at("state_ms").get<int>();
      }
      if (to.contains("transition_ms")) {
        t.transition_ms = to.at("transition_ms").get<int>();
      }
      spec.timeouts = t;
    }
    spec.entry_state = j.at("entry_state").get<std::string>();
    spec.states = {};
    for (const auto& st : j.at("states")) {
      StateSpec s;
      s.id = st.at("id").get<std::string>();
      if (st.contains("assert")) {
        for (const auto& a : st.at("assert")) {
          s.assert.push_back({a.at("kind").get<std::string>(), a.at("value").get<std::string>()});
        }
      }
      if (st.contains("elements")) {
        for (const auto& e : st.at("elements")) {
          ElementSpec el;
          el.name = e.at("name").get<std::string>();
          for (const auto& l : e.at("locators")) {
            Locator loc;
            loc.type = l.at("type").get<std::string>();
            if (l.contains("ax")) {
              loc.ax = LocatorAx{l.at("ax").at("role").get<std::string>(),
                                 l.at("ax").at("name").get<std::string>()};
            }
            if (l.contains("text")) {
              loc.text = LocatorText{l.at("text").at("contains").get<std::string>()};
            }
            if (l.contains("css")) {
              loc.css = LocatorCss{l.at("css").at("selector").get<std::string>()};
            }
            el.locators.push_back(std::move(loc));
          }
          s.elements.push_back(std::move(el));
        }
      }
      if (st.contains("transitions")) {
        for (const auto& t : st.at("transitions")) {
          TransitionSpec tr;
          tr.on = t.at("on").get<std::string>();
          tr.element = t.at("element").get<std::string>();
          tr.params = t.value("params", nlohmann::json::object());
          tr.then_goto = t.at("then").at("goto").get<std::string>();
          if (t.contains("post_assert")) {
            for (const auto& pa : t.at("post_assert")) {
              tr.post_assert.push_back({pa.at("kind").get<std::string>(),
                                        pa.at("value").get<std::string>()});
            }
          }
          if (t.contains("retry")) {
            RetrySpec rs;
            rs.max_attempts = t.at("retry").value("max_attempts", 1);
            rs.backoff_ms = t.at("retry").value("backoff_ms", 0);
            tr.retry = rs;
          }
          s.transitions.push_back(std::move(tr));
        }
      }
      spec.states.push_back(std::move(s));
    }
    return spec;
  } catch (const std::exception& e) {
    if (error) {
      *error = e.what();
    }
    return std::nullopt;
  }
}

FingerprintParts ComputeFingerprintParts(const bridge::Snapshot& snapshot) {
  FingerprintParts out;
  out.ax_struct_hash = snapshot.ax_tree_hash;
  out.title_hash = util::StableHashHex(NormalizeAsciiForHash(snapshot.title));

  std::map<std::string, int> roles;
  for (const auto& it : snapshot.interactables) {
    roles[it.role]++;
  }
  std::string roles_buf;
  for (const auto& [role, count] : roles) {
    roles_buf.append(role);
    roles_buf.push_back(':');
    roles_buf.append(std::to_string(count));
    roles_buf.push_back(';');
  }
  if (roles_buf.empty()) {
    roles_buf = "none";
  }
  out.roles_hist_hash = util::StableHashHex(roles_buf);

  constexpr size_t kAnchorCount = 10;
  std::string anchors_buf;
  size_t limit = std::min(kAnchorCount, snapshot.interactables.size());
  for (size_t i = 0; i < limit; i++) {
    const auto& it = snapshot.interactables[i];
    anchors_buf.append(it.role);
    anchors_buf.push_back('|');
    anchors_buf.append(it.name);
    anchors_buf.push_back(';');
  }
  if (anchors_buf.empty()) {
    anchors_buf = "none";
  }
  out.anchors_hash = util::StableHashHex(anchors_buf);
  return out;
}

}  // namespace aw::adapters

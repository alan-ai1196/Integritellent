#include "adapters/adapter_spec.h"

namespace aw::adapters {

nlohmann::json ToJson(const AdapterSpec& spec) {
  // Minimal JSON representation for MVP; schema validation is done by tools/ajv.
  nlohmann::json j;
  j["adapter_id"] = spec.adapter_id;
  j["version"] = spec.version;
  j["match"] = {{"origin", spec.match.origin}};
  j["fingerprint"] = {{"method", spec.fingerprint.method}, {"hash", spec.fingerprint.hash}};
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
    spec.version = j.at("version").get<int>();
    spec.match.origin = j.at("match").at("origin").get<std::string>();
    spec.fingerprint.method = j.at("fingerprint").at("method").get<std::string>();
    spec.fingerprint.hash = j.at("fingerprint").at("hash").get<std::string>();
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

}  // namespace aw::adapters


#include "bridge/actions.h"

#include <memory>
#include <utility>

namespace aw::bridge {
namespace {

std::string QuoteJs(const std::string& s) {
  return nlohmann::json(s).dump();
}

void ParseRectAndRun(const nlohmann::json& payload, Actions::Callback cb) {
  const auto value =
      payload.value("result", nlohmann::json::object()).value("value", nlohmann::json());
  if (!value.is_object() || !value.value("ok", false)) {
    cb(false, {}, "element not found");
    return;
  }
  const auto rect = value.value("rect", nlohmann::json::object());
  if (!rect.is_object()) {
    cb(false, {}, "missing rect");
    return;
  }
  cb(true, nlohmann::json{{"rect", rect}}, "");
}

}  // namespace

Actions::Actions(std::shared_ptr<shell_api::IDevtoolsHost> devtools)
    : devtools_(std::move(devtools)) {}

void Actions::GetRectByCss(const std::string& selector, Callback cb) {
  nlohmann::json p;
  p["expression"] =
      "(() => { const sel=" + QuoteJs(selector) +
      "; const el=document.querySelector(sel); if(!el) return {ok:false}; const r=el.getBoundingClientRect();"
      " if(r.width<=0||r.height<=0) return {ok:false}; return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}}; })()";
  p["returnByValue"] = true;
  p["awaitPromise"] = true;
  devtools_->Execute("Runtime.evaluate", p,
                     [cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                          const std::string& error) {
                       if (!ok) {
                         cb(false, {}, error);
                         return;
                       }
                       ParseRectAndRun(payload, cb);
                     });
}

void Actions::GetRectByTextContains(const std::string& needle, Callback cb) {
  nlohmann::json p;
  p["expression"] =
      "(() => { const needle=" + QuoteJs(needle) +
      "; const cands=[...document.querySelectorAll('button,a,[role=\"button\"],[role=\"link\"],input,textarea')];"
      " function nameOf(el){ return (el.getAttribute('aria-label')||el.innerText||el.value||el.placeholder||'').trim(); }"
      " for(const el of cands){ const n=nameOf(el); if(!n) continue; if(n.includes(needle)){ const r=el.getBoundingClientRect();"
      " if(r.width>0&&r.height>0) return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}, name:n}; } }"
      " return {ok:false}; })()";
  p["returnByValue"] = true;
  p["awaitPromise"] = true;
  devtools_->Execute("Runtime.evaluate", p,
                     [cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                          const std::string& error) {
                       if (!ok) {
                         cb(false, {}, error);
                         return;
                       }
                       ParseRectAndRun(payload, cb);
                     });
}

void Actions::GetRectByAx(const std::string& role, const std::string& name, Callback cb) {
  nlohmann::json p;
  p["expression"] =
      "(() => { const role=(" + QuoteJs(role) +
      ").toLowerCase(); const name=" + QuoteJs(name) +
      "; let sel='*';"
      " if(role==='button') sel='button,[role=\"button\"]';"
      " else if(role==='link') sel='a,[role=\"link\"]';"
      " else if(role==='textbox') sel='input,textarea,[role=\"textbox\"]';"
      " else if(role==='checkbox') sel='input[type=\"checkbox\"],[role=\"checkbox\"]';"
      " const cands=[...document.querySelectorAll(sel)];"
      " function nameOf(el){ return (el.getAttribute('aria-label')||el.innerText||el.value||el.placeholder||'').trim(); }"
      " for(const el of cands){ const n=nameOf(el); if(!n) continue; if(n===name){ const r=el.getBoundingClientRect();"
      " if(r.width>0&&r.height>0) return {ok:true, rect:{x:r.left,y:r.top,width:r.width,height:r.height}, name:n}; } }"
      " return {ok:false}; })()";
  p["returnByValue"] = true;
  p["awaitPromise"] = true;
  devtools_->Execute("Runtime.evaluate", p,
                     [cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                          const std::string& error) {
                       if (!ok) {
                         cb(false, {}, error);
                         return;
                       }
                       ParseRectAndRun(payload, cb);
                     });
}

void Actions::ClickAt(double x, double y, Callback cb) {
  auto event_params = [x, y](const char* type) {
    nlohmann::json p;
    p["type"] = type;
    p["x"] = x;
    p["y"] = y;
    p["button"] = "left";
    p["clickCount"] = 1;
    return p;
  };

  devtools_->Execute("Input.dispatchMouseEvent", event_params("mouseMoved"),
                     [this, event_params, cb = std::move(cb)](bool ok,
                                                              const nlohmann::json& payload,
                                                              const std::string& error) mutable {
                       if (!ok) {
                         cb(false, payload, error);
                         return;
                       }
                       devtools_->Execute(
                           "Input.dispatchMouseEvent", event_params("mousePressed"),
                           [this, event_params, cb = std::move(cb)](
                               bool ok2, const nlohmann::json& payload2,
                               const std::string& error2) mutable {
                             if (!ok2) {
                               cb(false, payload2, error2);
                               return;
                             }
                             devtools_->Execute(
                                 "Input.dispatchMouseEvent",
                                 event_params("mouseReleased"),
                                 [cb = std::move(cb)](bool ok3,
                                                      const nlohmann::json& payload3,
                                                      const std::string& error3) mutable {
                                   if (!ok3) {
                                     cb(false, payload3, error3);
                                     return;
                                   }
                                   cb(true, nlohmann::json::object(), "");
                                 });
                           });
                     });
}

void Actions::TypeText(const std::string& text, Callback cb) {
  // v0: send `char` events for each byte. Good enough for ASCII demo inputs.
  auto send_next = std::make_shared<std::function<void(size_t)>>();
  *send_next = [this, text, cb, send_next](size_t i) {
    if (i >= text.size()) {
      cb(true, nlohmann::json::object(), "");
      return;
    }
    const std::string ch(1, text[i]);
    nlohmann::json p;
    p["type"] = "char";
    p["text"] = ch;
    p["unmodifiedText"] = ch;
    devtools_->Execute("Input.dispatchKeyEvent", p,
                       [cb, send_next, i](bool ok, const nlohmann::json& payload,
                                          const std::string& error) {
                         if (!ok) {
                           cb(false, payload, error);
                           return;
                         }
                         (*send_next)(i + 1);
                       });
  };
  (*send_next)(0);
}

void Actions::ClickByCss(const std::string& selector, Callback cb) {
  GetRectByCss(selector, [this, cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                                    const std::string& error) mutable {
    if (!ok) {
      cb(false, payload, error);
      return;
    }
    const auto r = payload.value("rect", nlohmann::json::object());
    const double x = r.value("x", 0.0) + r.value("width", 0.0) / 2.0;
    const double y = r.value("y", 0.0) + r.value("height", 0.0) / 2.0;
    ClickAt(x, y, std::move(cb));
  });
}

void Actions::ClickByTextContains(const std::string& needle, Callback cb) {
  GetRectByTextContains(needle,
                        [this, cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                                   const std::string& error) mutable {
                          if (!ok) {
                            cb(false, payload, error);
                            return;
                          }
                          const auto r = payload.value("rect", nlohmann::json::object());
                          const double x = r.value("x", 0.0) + r.value("width", 0.0) / 2.0;
                          const double y = r.value("y", 0.0) + r.value("height", 0.0) / 2.0;
                          ClickAt(x, y, std::move(cb));
                        });
}

void Actions::ClickByAx(const std::string& role, const std::string& name, Callback cb) {
  GetRectByAx(role, name, [this, cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                                     const std::string& error) mutable {
    if (!ok) {
      cb(false, payload, error);
      return;
    }
    const auto r = payload.value("rect", nlohmann::json::object());
    const double x = r.value("x", 0.0) + r.value("width", 0.0) / 2.0;
    const double y = r.value("y", 0.0) + r.value("height", 0.0) / 2.0;
    ClickAt(x, y, std::move(cb));
  });
}

void Actions::TypeByCss(const std::string& selector, const std::string& text, Callback cb) {
  ClickByCss(selector, [this, text, cb = std::move(cb)](bool ok, const nlohmann::json& payload,
                                                        const std::string& error) mutable {
    if (!ok) {
      cb(false, payload, error);
      return;
    }
    TypeText(text, std::move(cb));
  });
}

}  // namespace aw::bridge

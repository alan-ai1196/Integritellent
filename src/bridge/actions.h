#pragma once

#include <functional>
#include <memory>
#include <string>

#include "nlohmann/json.hpp"
#include "shell_api/devtools_host.h"

namespace aw::bridge {

// Low-level input actions implemented via the DevTools protocol.
class Actions {
 public:
  using Callback =
      std::function<void(bool ok, const nlohmann::json& payload, const std::string& error)>;

  explicit Actions(std::shared_ptr<shell_api::IDevtoolsHost> devtools);

  // Locator helpers (return {rect:{x,y,width,height}} on success).
  void GetRectByCss(const std::string& selector, Callback cb);
  void GetRectByTextContains(const std::string& needle, Callback cb);
  void GetRectByAx(const std::string& role, const std::string& name, Callback cb);

  // Input primitives.
  void ClickAt(double x, double y, Callback cb);
  void TypeText(const std::string& text, Callback cb);  // types into focused element

  // Convenience wrappers.
  void ClickByCss(const std::string& selector, Callback cb);
  void ClickByTextContains(const std::string& needle, Callback cb);
  void ClickByAx(const std::string& role, const std::string& name, Callback cb);
  void TypeByCss(const std::string& selector, const std::string& text, Callback cb);

 private:
  std::shared_ptr<shell_api::IDevtoolsHost> devtools_;
};

}  // namespace aw::bridge

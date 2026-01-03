#pragma once

#include <filesystem>

#include "include/cef_scheme.h"

namespace aw {

// Serves app://ui/* from a resolved UI root on disk.
class UiSchemeHandlerFactory final : public CefSchemeHandlerFactory {
 public:
  explicit UiSchemeHandlerFactory(std::filesystem::path ui_dist_dir);

  UiSchemeHandlerFactory(const UiSchemeHandlerFactory&) = delete;
  UiSchemeHandlerFactory& operator=(const UiSchemeHandlerFactory&) = delete;

  CefRefPtr<CefResourceHandler> Create(CefRefPtr<CefBrowser> browser,
                                       CefRefPtr<CefFrame> frame,
                                       const CefString& scheme_name,
                                       CefRefPtr<CefRequest> request) override;

 private:
  std::filesystem::path ui_dist_dir_;

  IMPLEMENT_REFCOUNTING(UiSchemeHandlerFactory);
};

}  // namespace aw

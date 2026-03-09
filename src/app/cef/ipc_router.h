#pragma once

#include <mutex>
#include <unordered_set>

#include "include/cef_base.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{

  class MainWindow;

  // Browser-side message router handler for `app://ui` only.
  // UI calls: `window.nativeBridge.call(method, params) -> Promise<json>`.
  class IpcRouter final : public CefBaseRefCounted,
                          public CefMessageRouterBrowserSide::Handler
  {
  public:
    explicit IpcRouter(MainWindow *main_window);

    IpcRouter(const IpcRouter &) = delete;
    IpcRouter &operator=(const IpcRouter &) = delete;

    CefRefPtr<CefMessageRouterBrowserSide> router() const { return router_; }

    // CefMessageRouterBrowserSide::Handler
    bool OnQuery(CefRefPtr<CefBrowser> browser,
                 CefRefPtr<CefFrame> frame,
                 int64_t query_id,
                 const CefString &request,
                 bool persistent,
                 CefRefPtr<Callback> callback) override;
    void OnQueryCanceled(CefRefPtr<CefBrowser> browser,
                         CefRefPtr<CefFrame> frame,
                         int64_t query_id) override;

  private:
    bool IsQueryCanceled(int64_t query_id) const;
    void ForgetQueryCancellation(int64_t query_id);

    MainWindow *main_window_ = nullptr;
    CefRefPtr<CefMessageRouterBrowserSide> router_;
    mutable std::mutex canceled_queries_mu_;
    std::unordered_set<int64_t> canceled_queries_;

    IMPLEMENT_REFCOUNTING(IpcRouter);
  };

} // namespace aw

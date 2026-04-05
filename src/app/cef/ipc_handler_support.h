#pragma once

#include <functional>
#include <future>
#include <string>

#include "app/ipc_response.h"
#include "include/wrapper/cef_message_router.h"

namespace aw
{

  struct IpcAsyncDeps
  {
    std::function<bool()> is_query_canceled;
    std::function<void()> forget_query_cancellation;
  };

  void PostSuccess(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                   std::string payload);
  void PostFailure(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                   int code,
                   std::string message);
  void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                          std::future<IpcResponse> future,
                          IpcAsyncDeps deps);
  void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                          std::future<IpcResponse> future,
                          std::function<bool()> is_query_canceled,
                          std::function<void()> forget_query_cancellation);

} // namespace aw

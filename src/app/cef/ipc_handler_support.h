#pragma once

#include <functional>
#include <future>
#include <string>

#include "include/wrapper/cef_message_router.h"
#include "nlohmann/json.hpp"

namespace aw
{

  struct IpcResponse
  {
    bool ok = false;
    int error_code = 500;
    std::string payload;
    std::string error;
  };

  struct IpcAsyncDeps
  {
    std::function<bool()> is_query_canceled;
    std::function<void()> forget_query_cancellation;
  };

  IpcResponse OkResponse(const nlohmann::json &resp);
  IpcResponse ErrorResponse(int code, std::string message);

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

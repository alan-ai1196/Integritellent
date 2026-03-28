#include "app/cef/ipc_handler_support.h"

#include <exception>
#include <functional>
#include <utility>

#include "include/cef_task.h"
#include "util/json_canon.h"

namespace aw
{
  namespace
  {

    class LambdaTask final : public CefTask
    {
    public:
      explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
      void Execute() override { fn_(); }

    private:
      std::function<void()> fn_;
      IMPLEMENT_REFCOUNTING(LambdaTask);
    };

    void PostToUi(std::function<void()> fn)
    {
      CefPostTask(TID_UI, new LambdaTask(std::move(fn)));
    }

  } // namespace

  IpcResponse OkResponse(const nlohmann::json &resp)
  {
    IpcResponse out;
    out.ok = true;
    out.payload = util::DumpCanonical(resp);
    return out;
  }

  IpcResponse ErrorResponse(int code, std::string message)
  {
    IpcResponse out;
    out.ok = false;
    out.error_code = code;
    out.error = std::move(message);
    return out;
  }

  void PostSuccess(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                   std::string payload)
  {
    PostToUi([callback, payload = std::move(payload)]() mutable
             { callback->Success(payload); });
  }

  void PostFailure(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                   int code,
                   std::string message)
  {
    PostToUi([callback, code, message = std::move(message)]() mutable
             { callback->Failure(code, message.c_str()); });
  }

  void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                          std::future<IpcResponse> future,
                          IpcAsyncDeps deps)
  {
    std::thread([callback, future = std::move(future), deps = std::move(deps)]() mutable
                {
      IpcResponse resp;
      try {
        if (future.wait_for(std::chrono::seconds(30)) == std::future_status::timeout) {
          resp = ErrorResponse(504, "timeout waiting for async operation");
        } else {
          resp = future.get();
        }
      } catch (const std::exception& e) {
        resp = ErrorResponse(500, e.what());
      }
      if (deps.forget_query_cancellation) {
        deps.forget_query_cancellation();
      }
      if (deps.is_query_canceled && deps.is_query_canceled()) {
        return;
      }
      if (resp.ok) {
        PostSuccess(callback, std::move(resp.payload));
      } else {
        PostFailure(callback, resp.error_code, std::move(resp.error));
      } })
        .detach();
  }

  void StartAsyncResponse(CefRefPtr<CefMessageRouterBrowserSide::Callback> callback,
                          std::future<IpcResponse> future,
                          std::function<bool()> is_query_canceled,
                          std::function<void()> forget_query_cancellation)
  {
    StartAsyncResponse(callback,
                       std::move(future),
                       IpcAsyncDeps{std::move(is_query_canceled),
                                    std::move(forget_query_cancellation)});
  }

} // namespace aw

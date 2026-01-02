#include "app/cef/scheme_handler.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#include "include/cef_parser.h"
#include "include/cef_response.h"
#include "spdlog/spdlog.h"
#include "util/fs.h"

namespace aw
{
  namespace
  {

    std::string GuessMimeTypeFromPath(const std::filesystem::path &path)
    {
      const auto ext = util::ToLowerAscii(path.extension().string());
      if (ext == ".html" || ext == ".htm")
        return "text/html";
      if (ext == ".js")
        return "text/javascript";
      if (ext == ".css")
        return "text/css";
      if (ext == ".json")
        return "application/json";
      if (ext == ".svg")
        return "image/svg+xml";
      if (ext == ".png")
        return "image/png";
      if (ext == ".jpg" || ext == ".jpeg")
        return "image/jpeg";
      if (ext == ".gif")
        return "image/gif";
      if (ext == ".woff")
        return "font/woff";
      if (ext == ".woff2")
        return "font/woff2";
      if (ext == ".ttf")
        return "font/ttf";
      if (ext == ".wasm")
        return "application/wasm";
      return "application/octet-stream";
    }

    std::filesystem::path MapAppUiUrlToPath(const std::filesystem::path &ui_dist_dir,
                                            const std::string &url)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        return {};
      }
      if (CefString(&parts.scheme) != "app" || CefString(&parts.host) != "ui")
      {
        return {};
      }

      std::string path = CefString(&parts.path).ToString();
      if (path.empty() || path == "/")
      {
        path = "/index.html";
      }

      // Strip leading '/'
      while (!path.empty() && (path[0] == '/' || path[0] == '\\'))
      {
        path.erase(path.begin());
      }

      // Basic traversal guard (weakly_canonical check later).
      if (path.find("..") != std::string::npos)
      {
        return {};
      }

      return ui_dist_dir / util::Utf8ToPath(path);
    }

    class UiFileResourceHandler final : public CefResourceHandler
    {
    public:
      explicit UiFileResourceHandler(std::filesystem::path ui_dist_dir)
          : ui_dist_dir_(std::move(ui_dist_dir)) {}

      bool ProcessRequest(CefRefPtr<CefRequest> request,
                          CefRefPtr<CefCallback> callback) override
      {
        request_url_ = request->GetURL();

        spdlog::info("UiFileResourceHandler: request_url={}", request_url_);
        spdlog::info("UiFileResourceHandler: ui_dist_dir={}", ui_dist_dir_.string());

        const auto candidate = MapAppUiUrlToPath(ui_dist_dir_, request_url_);
        spdlog::info("UiFileResourceHandler: candidate={}", candidate.string());
        if (!candidate.empty())
        {
          const auto canonical = util::TryCanonicalize(candidate);
          const auto canonical_root = util::TryCanonicalize(ui_dist_dir_);
          spdlog::info("UiFileResourceHandler: canonical={}, canonical_root={}",
                       canonical ? canonical->string() : "nullopt",
                       canonical_root ? canonical_root->string() : "nullopt");
          if (canonical && canonical_root &&
              util::IsPathWithinRoot(*canonical, *canonical_root))
          {
            data_ = util::ReadFileBytes(*canonical);
            spdlog::info("UiFileResourceHandler: data_={}", data_.has_value() ? "loaded" : "nullopt");
            mime_type_ = GuessMimeTypeFromPath(*canonical);
          }
          else
          {
            spdlog::warn("UiFileResourceHandler: path not within root or canonicalize failed");
          }
        }

        if (!data_)
        {
          const std::string html =
              std::string(R"HTML(
<!doctype html>
<html>
  <head>
    <meta charset="utf-8" />
    <title>Integritellent UI</title>
    <style>
      body { font-family: Segoe UI, sans-serif; padding: 24px; }
      code { background: #f2f2f2; padding: 2px 6px; border-radius: 4px; }
    </style>
  </head>
  <body>
    <h2>UI build not found</h2>
    <p>Expected UI dist directory:</p>
    <pre><code>)HTML") +
              ui_dist_dir_.string() +
              std::string(R"HTML(</code></pre>
    <p>Run:</p>
    <pre><code>pnpm -C apps/ui install
pnpm -C apps/ui build</code></pre>
    <p>Then reload this window.</p>
    <p style="opacity: 0.7">Tip: If you launched the exe directly from <code>out/build/bin</code>, use <code>scripts/run.ps1</code> or pass <code>--root=&lt;repo&gt;</code>.</p>
  </body>
</html>
)HTML");
          data_ = std::vector<uint8_t>(html.begin(), html.end());
          mime_type_ = "text/html";
          status_ = 404;
        }
        else
        {
          status_ = 200;
        }

        offset_ = 0;
        callback->Continue();
        return true;
      }

      void GetResponseHeaders(CefRefPtr<CefResponse> response,
                              int64_t &response_length,
                              CefString &redirectUrl) override
      {
        (void)redirectUrl;
        response->SetMimeType(mime_type_);
        response->SetStatus(status_);
        response->SetStatusText(status_ == 200 ? "OK" : "Not Found");
        response_length = static_cast<int64_t>(data_ ? data_->size() : 0);
      }

      bool ReadResponse(void *data_out,
                        int bytes_to_read,
                        int &bytes_read,
                        CefRefPtr<CefCallback> callback) override
      {
        (void)callback;
        bytes_read = 0;
        if (!data_ || bytes_to_read <= 0)
        {
          return false;
        }

        const auto remaining = static_cast<int>(data_->size() - offset_);
        const auto to_copy = std::min(bytes_to_read, remaining);
        if (to_copy <= 0)
        {
          return false;
        }

        memcpy(data_out, data_->data() + offset_, static_cast<size_t>(to_copy));
        offset_ += static_cast<size_t>(to_copy);
        bytes_read = to_copy;
        return true;
      }

      void Cancel() override {}

    private:
      std::filesystem::path ui_dist_dir_;
      std::string request_url_;
      std::optional<std::vector<uint8_t>> data_;
      std::string mime_type_ = "application/octet-stream";
      int status_ = 200;
      size_t offset_ = 0;

      IMPLEMENT_REFCOUNTING(UiFileResourceHandler);
    };

  } // namespace

  UiSchemeHandlerFactory::UiSchemeHandlerFactory(std::filesystem::path ui_dist_dir)
      : ui_dist_dir_(std::move(ui_dist_dir)) {}

  CefRefPtr<CefResourceHandler> UiSchemeHandlerFactory::Create(
      CefRefPtr<CefBrowser> /*browser*/,
      CefRefPtr<CefFrame> /*frame*/,
      const CefString & /*scheme_name*/,
      CefRefPtr<CefRequest> /*request*/)
  {
    return new UiFileResourceHandler(ui_dist_dir_);
  }

} // namespace aw

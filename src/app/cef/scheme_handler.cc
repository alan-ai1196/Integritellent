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
      if (ext == ".mht" || ext == ".mhtml")
        return "multipart/related";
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

    std::optional<std::filesystem::path> MapAppOfflineUrlToPath(
        const std::filesystem::path &appdata_root,
        const std::string &url,
        std::filesystem::path *workspace_root,
        std::string *error)
    {
      CefURLParts parts;
      if (!CefParseURL(url, parts))
      {
        if (error)
          *error = "failed to parse url";
        return std::nullopt;
      }
      if (CefString(&parts.scheme) != "app" || CefString(&parts.host) != "offline")
      {
        if (error)
          *error = "scheme/host mismatch";
        return std::nullopt;
      }

      std::string path = CefString(&parts.path).ToString();
      while (!path.empty() && (path[0] == '/' || path[0] == '\\'))
      {
        path.erase(path.begin());
      }
      if (path.empty())
      {
        if (error)
          *error = "missing offline path";
        return std::nullopt;
      }
      if (path.find("..") != std::string::npos)
      {
        if (error)
          *error = "path traversal detected";
        return std::nullopt;
      }

      const auto slash = path.find_first_of("/\\");
      if (slash == std::string::npos)
      {
        if (error)
          *error = "missing workspace segment";
        return std::nullopt;
      }
      const std::string workspace_id = path.substr(0, slash);
      std::string rel = path.substr(slash + 1);
      if (workspace_id.empty() || rel.empty())
      {
        if (error)
          *error = "invalid offline path";
        return std::nullopt;
      }
      if (rel.find("..") != std::string::npos)
      {
        if (error)
          *error = "path traversal detected";
        return std::nullopt;
      }
      const std::string offline_prefix = "offline/";
      if (rel.size() < offline_prefix.size() ||
          rel.compare(0, offline_prefix.size(), offline_prefix) != 0)
      {
        if (error)
          *error = "offline path must start with offline/";
        return std::nullopt;
      }

      const auto root = appdata_root / "workspaces" / util::Utf8ToPath(workspace_id);
      const auto candidate = root / util::Utf8ToPath(rel);
      const auto canonical = util::TryCanonicalize(candidate);
      const auto canonical_root = util::TryCanonicalize(root / "offline");
      if (!canonical || !canonical_root)
      {
        if (error)
          *error = "failed to canonicalize offline path";
        return std::nullopt;
      }
      if (!util::IsPathWithinRoot(*canonical, *canonical_root))
      {
        if (error)
          *error = "offline path escapes workspace";
        return std::nullopt;
      }
      if (workspace_root)
      {
        *workspace_root = root;
      }
      return canonical;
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

    class OfflineFileResourceHandler final : public CefResourceHandler
    {
    public:
      explicit OfflineFileResourceHandler(std::filesystem::path appdata_root)
          : appdata_root_(std::move(appdata_root)) {}

      bool ProcessRequest(CefRefPtr<CefRequest> request,
                          CefRefPtr<CefCallback> callback) override
      {
        request_url_ = request->GetURL();
        CefURLParts parts;
        if (CefParseURL(request_url_, parts))
        {
          std::string path = CefString(&parts.path).ToString();
          while (!path.empty() && (path[0] == '/' || path[0] == '\\'))
          {
            path.erase(path.begin());
          }
          const auto slash = path.find_first_of("/\\");
          if (slash != std::string::npos)
          {
            const std::string workspace_id = path.substr(0, slash);
            const std::string rel = path.substr(slash + 1);
            const std::string preview_prefix = "preview/";
            if (rel.size() > preview_prefix.size() &&
                rel.compare(0, preview_prefix.size(), preview_prefix) == 0)
            {
              const std::string tab_id = rel.substr(preview_prefix.size());
              if (tab_id.find("..") == std::string::npos &&
                  tab_id.find_first_of("/\\") == std::string::npos)
              {
                const std::string query = CefString(&parts.query).ToString();
                double scroll_y = 0.0;
                double scroll_ratio = 0.0;
                bool have_y = false;
                bool have_ratio = false;
                size_t start = 0;
                while (start < query.size())
                {
                  const auto amp = query.find('&', start);
                  const auto segment = query.substr(
                      start, amp == std::string::npos ? std::string::npos : amp - start);
                  const auto eq = segment.find('=');
                  if (eq != std::string::npos)
                  {
                    const auto key = segment.substr(0, eq);
                    const auto val = segment.substr(eq + 1);
                    try
                    {
                      if (key == "y")
                      {
                        scroll_y = std::stod(val);
                        have_y = true;
                      }
                      else if (key == "ratio")
                      {
                        scroll_ratio = std::stod(val);
                        have_ratio = true;
                      }
                    }
                    catch (...)
                    {
                    }
                  }
                  if (amp == std::string::npos)
                    break;
                  start = amp + 1;
                }

                const std::string mhtml_url =
                    "app://offline/" + workspace_id + "/offline/" + tab_id + ".mhtml";
                const std::string html =
                    std::string(R"HTML(<!doctype html>
<html>
  <head>
    <meta charset="utf-8" />
    <title>Offline Preview</title>
    <style>
      html, body { margin: 0; padding: 0; height: 100%; }
      #frame { border: 0; width: 100%; height: 100%; }
    </style>
  </head>
  <body>
    <iframe id="frame" src=")HTML") +
                    mhtml_url +
                    std::string(R"HTML("></iframe>
    <script>
      (function() {
        const scrollY = )HTML") +
                    (have_y ? std::to_string(scroll_y) : "null") +
                    std::string(R"HTML(;
        const scrollRatio = )HTML") +
                    (have_ratio ? std::to_string(scroll_ratio) : "null") +
                    std::string(R"HTML(;
        const frame = document.getElementById('frame');
        function applyScroll() {
          try {
            const w = frame.contentWindow;
            if (!w) return;
            if (typeof scrollY === 'number') {
              w.scrollTo(0, scrollY);
              return;
            }
            if (typeof scrollRatio === 'number') {
              const doc = w.document.documentElement;
              const h = doc.scrollHeight;
              const vh = w.innerHeight || 1;
              const y = Math.max(0, (h - vh) * scrollRatio);
              w.scrollTo(0, y);
            }
          } catch (e) {}
        }
        frame.addEventListener('load', () => {
          setTimeout(applyScroll, 50);
          setTimeout(applyScroll, 300);
        });
      })();
    </script>
  </body>
</html>)HTML");

                data_ = std::vector<uint8_t>(html.begin(), html.end());
                mime_type_ = "text/html";
                status_ = 200;
                spdlog::info("OfflineSchemeHandler: preview workspace_id={} tab_id={}",
                             workspace_id, tab_id);
                offset_ = 0;
                callback->Continue();
                return true;
              }
            }
          }
        }

        std::filesystem::path workspace_root;
        std::string map_error;
        const auto mapped = MapAppOfflineUrlToPath(appdata_root_, request_url_,
                                                   &workspace_root, &map_error);
        if (mapped)
        {
          data_ = util::ReadFileBytes(*mapped);
          mime_type_ = GuessMimeTypeFromPath(*mapped);
          std::error_code ec;
          if (!data_ && !std::filesystem::exists(*mapped, ec))
          {
            status_ = 404;
          }
          else if (!data_)
          {
            status_ = 500;
          }
          else
          {
            status_ = 200;
          }
          if (workspace_root.empty())
          {
            spdlog::info("OfflineSchemeHandler: request_url={} status={}",
                         request_url_, status_);
          }
          else
          {
            std::string rel = mapped->string();
            try
            {
              rel = std::filesystem::relative(*mapped, workspace_root).string();
            }
            catch (...)
            {
            }
            spdlog::info("OfflineSchemeHandler: request_url={} file={} status={}",
                         request_url_, rel, status_);
          }
        }
        else
        {
          status_ = 404;
          spdlog::warn("OfflineSchemeHandler: reject url={} error={}",
                       request_url_, map_error);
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
      std::filesystem::path appdata_root_;
      std::string request_url_;
      std::optional<std::vector<uint8_t>> data_;
      std::string mime_type_ = "application/octet-stream";
      int status_ = 200;
      size_t offset_ = 0;

      IMPLEMENT_REFCOUNTING(OfflineFileResourceHandler);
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

  OfflineSchemeHandlerFactory::OfflineSchemeHandlerFactory(std::filesystem::path appdata_root)
      : appdata_root_(std::move(appdata_root)) {}

  CefRefPtr<CefResourceHandler> OfflineSchemeHandlerFactory::Create(
      CefRefPtr<CefBrowser> /*browser*/,
      CefRefPtr<CefFrame> /*frame*/,
      const CefString & /*scheme_name*/,
      CefRefPtr<CefRequest> /*request*/)
  {
    return new OfflineFileResourceHandler(appdata_root_);
  }

} // namespace aw

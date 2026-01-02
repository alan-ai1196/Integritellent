#include "app/win/main_window.h"

#include <utility>

#include "app/cef/ipc_router.h"
#include "app/cef/scheme_handler.h"
#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "integrations/log_indexer_service.h"
#include "integrations/snapshotter.h"
#include "integrations/workspace_snapshot.h"
#include "spdlog/spdlog.h"
#include "store/store_worker.h"
#include "util/fs.h"

namespace aw
{
  namespace
  {

    const wchar_t kWindowClassName[] = L"IntegritellentMainWindow";

  } // namespace

  MainWindow::MainWindow(AppStartupConfig config) : config_(std::move(config))
  {
    // MVP defaults: allow automation on local demo-site only.
    risk_policy_.origin_allowlist = {"http://localhost:5174", "http://127.0.0.1:5174"};
    risk_policy_.origin_denylist = {
        "https://pay.google.com",
        "https://www.paypal.com",
        "https://checkout.stripe.com",
    };
    store_worker_ = std::make_shared<store::StoreWorker>(store::StoreDbConfig{});
    const auto log_path = util::GetAppDataDir() / "logs" / "actions.jsonl";
    snapshotter_ = std::make_unique<integrations::Snapshotter>(store_worker_, this);
    log_indexer_ = std::make_unique<integrations::LogIndexerService>(
        store_worker_, log_path, "ui", snapshotter_.get());
    log_indexer_->Start();

    store_worker_->Post([](store::StoreApi& api) {
      int deleted = 0;
      std::string err;
      if (!integrations::EnforceAutoSnapshotRetention(
              api, integrations::kWorkspaceRootBlockId,
              integrations::kAutoSnapshotRetentionMax, &deleted, &err)) {
        if (!err.empty()) {
          spdlog::warn("Snapshot retention cleanup failed: {}", err);
        }
        return;
      }
      if (deleted > 0) {
        spdlog::info("Snapshot retention cleanup deleted {} auto snapshots", deleted);
      }
    });
  }

  MainWindow::~MainWindow() { StopStoreWorker(); }

  void MainWindow::StopStoreWorker()
  {
    if (log_indexer_)
    {
      log_indexer_->Stop();
      log_indexer_.reset();
    }
    if (!store_worker_)
    {
      return;
    }
    store_worker_->StopAndJoin();
    store_worker_.reset();
  }

  void MainWindow::RequestLogReindex(bool from_beginning)
  {
    if (!log_indexer_)
    {
      return;
    }
    log_indexer_->RequestReindex(from_beginning);
  }

  bool MainWindow::GetLogIndexerStatus(aw::integrations::LogIndexerStatus *out) const
  {
    if (!out)
    {
      return false;
    }
    if (!log_indexer_)
    {
      return false;
    }
    *out = log_indexer_->GetStatus();
    return true;
  }

  bool MainWindow::CreateAndShow()
  {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kWindowClassName, L"Integritellent (MVP)",
                            WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1400,
                            900, nullptr, nullptr, wc.hInstance, this);
    if (!hwnd_)
    {
      return false;
    }

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    return true;
  }

  void MainWindow::LoadUrlInWebPanel(const std::string &url)
  {
    spdlog::info("openUrl -> {}", url);
    if (web_browser_)
    {
      web_browser_->GetMainFrame()->LoadURL(url);
      return;
    }
    pending_web_url_ = url;
  }

  void MainWindow::OnBrowserCreated(BrowserRole role, CefRefPtr<CefBrowser> browser)
  {
    browser_count_++;
    if (role == BrowserRole::kUi)
    {
      ui_browser_ = browser;
    }
    else
    {
      web_browser_ = browser;
      web_devtools_ = new bridge::DevToolsClient(web_browser_);
      if (pending_web_url_)
      {
        web_browser_->GetMainFrame()->LoadURL(*pending_web_url_);
        pending_web_url_.reset();
      }
    }
    ResizeBrowsers();
  }

  void MainWindow::OnBrowserBeforeClose(BrowserRole role, CefRefPtr<CefBrowser> /*browser*/)
  {
    if (role == BrowserRole::kUi)
    {
      ui_browser_ = nullptr;
      ui_title_.clear();
    }
    else
    {
      web_browser_ = nullptr;
      web_devtools_ = nullptr;
      web_title_.clear();
    }

    browser_count_--;
    if (browser_count_ <= 0)
    {
      hwnd_ = nullptr;
      CefQuitMessageLoop();
    }
  }

  void MainWindow::OnBrowserTitleChange(BrowserRole role, const std::string &title)
  {
    if (role == BrowserRole::kUi)
    {
      ui_title_ = title;
    }
    else
    {
      web_title_ = title;
    }
  }

  LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
  {
    if (msg == WM_NCCREATE)
    {
      auto *cs = reinterpret_cast<CREATESTRUCTW *>(lparam);
      auto *self = reinterpret_cast<MainWindow *>(cs->lpCreateParams);
      SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
      self->hwnd_ = hwnd;
    }

    auto *self = reinterpret_cast<MainWindow *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (self)
    {
      return self->HandleMessage(msg, wparam, lparam);
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
  }

  LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam)
  {
    switch (msg)
    {
    case WM_CREATE:
    {
      CreateBrowsers();
      return 0;
    }
    case WM_SIZE:
    {
      ResizeBrowsers();
      return 0;
    }
    case WM_SETFOCUS:
    {
      if (web_browser_)
      {
        ::SetFocus(web_browser_->GetHost()->GetWindowHandle());
      }
      return 0;
    }
    case WM_CLOSE:
    {
      CloseBrowsers();
      return 0;
    }
    case WM_DESTROY:
    {
      PostQuitMessage(0);
      return 0;
    }
    default:
      return DefWindowProcW(hwnd_, msg, wparam, lparam);
    }
  }

  void MainWindow::CreateBrowsers()
  {
    CefRegisterSchemeHandlerFactory("app", "ui",
                                    new UiSchemeHandlerFactory(config_.ui_dist_dir));

    RECT client;
    GetClientRect(hwnd_, &client);
    const auto layout = ComputeSplitLayout(client, config_.ui_ratio);

    // UI browser (left).
    CefWindowInfo ui_info;
    ui_info.SetAsChild(hwnd_, CefRect(layout.ui.left, layout.ui.top,
                                      layout.ui.right - layout.ui.left,
                                      layout.ui.bottom - layout.ui.top));

    CefBrowserSettings ui_settings;
    auto ipc_router = new IpcRouter(this);
    ui_handler_ = new ClientHandler(BrowserRole::kUi, this, ipc_router);
    CefBrowserHost::CreateBrowser(ui_info, ui_handler_, "app://ui/index.html",
                                  ui_settings, nullptr, nullptr);

    // Web browser (right).
    CefWindowInfo web_info;
    web_info.SetAsChild(hwnd_, CefRect(layout.web.left, layout.web.top,
                                       layout.web.right - layout.web.left,
                                       layout.web.bottom - layout.web.top));

    CefBrowserSettings web_settings;
    web_handler_ = new ClientHandler(BrowserRole::kWeb, this, nullptr);
    CefBrowserHost::CreateBrowser(web_info, web_handler_, config_.initial_url,
                                  web_settings, nullptr, nullptr);
  }

  void MainWindow::ResizeBrowsers()
  {
    if (!hwnd_)
    {
      return;
    }
    RECT client;
    GetClientRect(hwnd_, &client);
    const auto layout = ComputeSplitLayout(client, config_.ui_ratio);

    if (ui_browser_)
    {
      const auto hwnd = ui_browser_->GetHost()->GetWindowHandle();
      ::SetWindowPos(hwnd, nullptr, layout.ui.left, layout.ui.top,
                     layout.ui.right - layout.ui.left,
                     layout.ui.bottom - layout.ui.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (web_browser_)
    {
      const auto hwnd = web_browser_->GetHost()->GetWindowHandle();
      ::SetWindowPos(hwnd, nullptr, layout.web.left, layout.web.top,
                     layout.web.right - layout.web.left,
                     layout.web.bottom - layout.web.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }

  void MainWindow::CloseBrowsers()
  {
    if (closing_)
    {
      return;
    }
    closing_ = true;

    if (web_devtools_)
    {
      web_devtools_->Detach();
      web_devtools_ = nullptr;
    }

    if (ui_browser_)
    {
      ui_browser_->GetHost()->CloseBrowser(false);
    }
    if (web_browser_)
    {
      web_browser_->GetHost()->CloseBrowser(false);
    }

    if (!ui_browser_ && !web_browser_)
    {
      DestroyWindow(hwnd_);
    }
  }

} // namespace aw

# Troubleshooting（v0）

本项目的 Release 默认会关闭 DevTools（安全/一致性考虑）。因此当 UI 操作失败时，应依赖：
- UI 内置的 **Copy diagnostics**（复制诊断信息到剪贴板）
- `Integritellent.log` / `IntegritellentRunner.log`（在 AppData 的 `logs/` 下）

## Freeze Snapshot（Timeline → Freeze）

### 预期行为
- 点击 Freeze 后 0–1 秒内应看到 UI 进入进行中状态。
- 该操作必须在 **有限时间内**到达终态：成功或失败（带可读错误）。
- 即使正在保存，**Cancel 也必须可用**，UI 不应出现无限“Saving…”卡死。

### 常见失败原因（以及含义）
- `web_panel_unavailable`：当前没有可用的 WebPanel（例如尚未创建或已关闭）。
  - 行为：会退化为“仅元数据”快照（仍应完成），或在未来版本中可能改为快速失败。
- `scheme_disallowed`：WebPanel URL 不是 `http/https`（例如 `about:blank`）。
  - 行为：同上，快照仍应完成（含错误标记）。
- `evaluate_timeout` / `capture_timeout`：等待 WebPanel 捕获（DevTools evaluate）超时。
  - 行为：快照仍应完成（含错误标记），或以明确错误终止。
- `timeout writing snapshot`：写入快照（DB/文件）超时。
  - 行为：操作应失败并可复制诊断信息。

### 日志关键字
在 `Integritellent.log` 中搜索：
- `FreezeSnapshot request received`
- `FreezeSnapshot started`
- `FreezeSnapshot completed`
- `FreezeSnapshot failed`

## Quick Resume / Offline Cache

### 预期行为
- 触发 Cache Now 后应立即显示进行中状态，并在有限时间内完成或失败。
- 成功后 Tab/Panes 进入 Offline Ready（可离线阅读）。
- 失败时 UI 必须显示“Offline unavailable”+原因（不会静默失败）。

### 常见失败原因
- `TOO_LARGE`: MHTML 超出上限，截图仍会保存。
- `TIMEOUT`: 捕获/写入超时（应可重试，并可复制诊断信息）。
- `NO_CONTEXT`: 当前没有可用 Live WebView / DevTools。

### 日志关键字
在 `Integritellent.log` 中搜索：
- `OfflineCache start`
- `OfflineCache completed`
- `OfflineCache failed`
- `OfflineCache mhtml too large`

## Offline Preview（离线预览）

### 预期行为
- 地址栏显示 `offline://...`，不泄露原始 URL。
- 预览模式禁止 http/https 导航（必须被阻止）。
- 点击 “Load Live” 才会进入联网 Live 模式。

### 常见失败原因
- `Offline unavailable`: MHTML 不存在或读取失败（但截图可能可用）。
- `Blocked navigation`: 离线预览阻止了 http/https 资源。

### 日志关键字
在 `Integritellent.log` 中搜索：
- `OfflinePreview navigation blocked`
- `OfflinePreview resource blocked`
- `OfflineSchemeHandler:`

## Single-instance（单实例）

### 预期行为
- 第二次启动应转发 URL 到主实例并退出，不出现第二个窗口。

### 日志关键字
在 `Integritellent.log` 中搜索：
- `SingleInstance server listening`
- `SingleInstance received`
- `SingleInstance forward`

## Reindex logs（Workspace → Reindex logs）

### 预期行为
- 点击 Reindex 后应立即显示进行中状态（例如 `Reindexing...` / op 状态）。
- 该操作必须在有限时间内到达终态：成功或失败（带错误）。
- UI 必须保持可导航；超时后应提示“仍在进行/已超时”并允许 Retry + Copy diagnostics。

### 日志关键字
在 `Integritellent.log` 中搜索：
- `ReindexLogs request received`
- `ReindexLogs started`
- `ReindexLogs completed`
- `ReindexLogs failed`

## 收集诊断信息（无 DevTools）
1) 在 UI 中点击 **Copy diagnostics**。
2) 将剪贴板内容粘贴到 issue/bug 报告中。
3) 同时附上 `logs/` 目录下的最新 `Integritellent.log`（或 Runner 的 `IntegritellentRunner.log`）。

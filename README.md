# Integritellent (Windows) — Public Release v0

Integritellent 是一个单窗口的 Windows 桌面端 Workspace：左侧 React UI，右侧 CEF WebPanel。通过 CEF DevTools/CDP Bridge 获取结构化快照、识别可交互元素，并以运行日志与快照链路支撑可回放的工作流。

## 30-second overview

Integritellent is a single-window Windows workspace that combines a left-side UI and a CEF WebPanel to capture structured evidence, runs, and snapshots so you can freeze, restore, and rebuild workflows safely.

What it does today:
- View-driven workspace (schemas, views, pages)
- Runs/Rebuilds evidence chain with action logs
- Snapshots with timeline, freeze/restore, and auto-snapshotter
- Safe-by-default Share Template export/import

## 3-minute quickstart

1. Download and unzip the portable package.
2. Launch `Integritellent.exe`.
3. Import a template: Settings -> Share -> Import Template..., then pick `templates/getting-started/getting-started.integritellent-template.zip`.
4. Use Timeline: Freeze before a context switch, Restore when resuming.
5. Open Runs/Rebuilds to review the evidence chain.

## 10-minute habit

- Freeze before a context switch
- Restore when resuming
- Pin important snapshots
- Use Runs/Rebuilds as your evidence chain

## Templates included

- Getting Started (core workflow)
- Research Reading (sources and claims)

## Non-goals / Safety

- No payment automation
- Commit barrier: no irreversible commit-type actions without confirmation
- Share Template is safe-by-default and does not include sessions or credentials

## Troubleshooting

- Logs: `%APPDATA%\Integritellent\logs`
- Support bundle: Settings -> Support -> Export Support Bundle (URLs redacted by default)

## 目录结构

本仓库严格按需求创建：

```
Integritellent/
  scripts/                # 一键脚本
  third_party/cef/         # CEF 预编译二进制（脚本下载）
  apps/ui/                 # React + TS + Vite（Workspace UI）
  src/                     # C++20 + CEF + 核心服务
  tools/                   # 本地工具脚本
  docs/                    # 规范/格式文档
```

## 先决条件

- Windows 11
- Visual Studio / MSVC（VS2026 或兼容版本），CMake ≥ 3.26
- vcpkg（需设置 `VCPKG_ROOT` 环境变量，见下方配置说明）
- Node.js ≥ 18 + pnpm

### vcpkg 配置

本项目使用 vcpkg 管理 C++ 依赖。请确保设置了 `VCPKG_ROOT` 环境变量：

**方法 1：使用系统环境变量（推荐）**
```powershell
# 如果使用 Visual Studio 自带的 vcpkg
$env:VCPKG_ROOT = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\vcpkg"
[System.Environment]::SetEnvironmentVariable('VCPKG_ROOT', $env:VCPKG_ROOT, 'User')

# 如果使用独立安装的 vcpkg
$env:VCPKG_ROOT = "C:\path\to\your\vcpkg"
[System.Environment]::SetEnvironmentVariable('VCPKG_ROOT', $env:VCPKG_ROOT, 'User')
```

**方法 2：使用 CMakeUserPresets.json（适合团队协作）**

复制示例文件并修改为你的本地路径：
```powershell
Copy-Item CMakeUserPresets.json.example CMakeUserPresets.json
# 然后编辑 CMakeUserPresets.json，修改 VCPKG_ROOT 为你的实际路径
```

`CMakeUserPresets.json` 不会被提交到 Git，适合本地配置。

## 一键构建运行（推荐路径）

### 1) 获取 CEF（二进制发行版）

```powershell
cd Integritellent
.\scripts\fetch_cef.ps1
```

默认固定版本（可通过参数覆盖），并校验 SHA1（来自 CEF 官方构建索引）。

### 2) 配置与构建（CMake + vcpkg）

```powershell
.\scripts\configure.ps1
.\scripts\build.ps1 -Config Debug
```

### 3) 构建 UI（app://ui/）

```powershell
pnpm -C apps/ui install
pnpm -C apps/ui build
```

### 4) 运行主程序

```powershell
.\scripts\run.ps1 -Config Debug
```

## 自动化 Runner（非交互）

Runner 用于执行 workspace / snapshot / UI 等自检流程。

> 说明：Runner 在 Debug/Release 下均可运行，CI 仍以 Release 为准。

### 1) 构建 Runner（Release）

```powershell
.\scripts\build.ps1 -Config Release
```

### 2) 运行自检

```powershell
.\out\build\bin\Release\IntegritellentRunner.exe --workspace-selfcheck --out-dir=.\out\e2e_runs\base
```

## 安全基线（MVP）

默认 SAFE MODE：
- 高风险语义动作（支付/转账等）在 Bridge 层直接 `denied`。
- 高风险域名 denylist 上禁止 `type/click`（可配置 allowlist/denylist）。
- 所有拦截/解除限制写入审计日志（ActionLog 里也可追踪）。

## 文档

- ActionLog JSONL：`docs/LOG_FORMAT.md`
- CI / E2E：`docs/CI.md`
- Share Template：`docs/SHARE_TEMPLATE.md`
- Support bundles：`docs/SUPPORT.md`
- Release packaging：`docs/RELEASE.md`
- Plugin system (v0.1 plan)：`docs/PLUGIN_SYSTEM.md`

## Roadmap（按任务拆分）

- [x] Step1：初始化结构与脚本
- [x] Step2：CEF Shell（双 Browser + app://ui + IPC）
- [x] Step3：React UI（openUrl + 状态/日志）
- [x] Step4：DevTools/CDP Bridge（AXTree + interactables）
- [x] Step5：ActionLog + Workspace 自检

# Historical Architecture Audit

**Status**: Historical review snapshot
**Superseded by**:
- `docs/architecture/world-kernel-and-shell-architecture.md`
- `docs/remediation/spec-to-code-mapping.md`
- `docs/contracts/capability-plane.md`
- `docs/architecture/plugin-runtime-and-manifest.md`

This document records an earlier audit snapshot from before the current contract, registry, and shell-decomposition work completed.
It is kept for historical context only.

Do not use this file as the current source of truth for active architecture decisions.

# Integritellent 系统级架构审查（CEF + C++20 + React + SQLite）

> 审查方式：先扫描仓库，再下结论；尽量基于实际代码路径、符号、调用链，而非命名猜测。  
> 审查范围：原生宿主 / CEF 生命周期 / React UI shell / SQLite 持久化 / plugin-agent-collab-share-snapshot / runner 与 CI。  
> 审查结论时间点：基于当前仓库 `f:\Integritellent` 工作区代码状态。

---

## 一、总评

### 总体评级

- **架构成熟度**：**B-**
- **可演进性**：**C+**
- **运行期风险**：**B-/C+ 边缘**
- **发布信心**：**中等偏上**（前提是继续依赖当前较强的 selfcheck 体系）
- **主要判断**：这是一个**工程投入明显、目标清晰、但正处于“新旧双栈过渡期”的桌面系统**。它已经具备不少好骨架：真实的 env `RequestContext` 隔离、较丰富的 runner selfcheck、快照/分享/治理等基础设施。但同时也存在几个架构级风险集中点：**超大 IPC 中枢、超大 React 壳层、legacy tab/pane 与 vnext desktop-node 双栈并存、事件通道未统一、部分治理语义存在“定义了但没彻底 enforce”问题**。

### 一句话结论

**这不是“烂尾式原型”，而是“已经进入复杂产品期、但仍未完成架构收口”的系统。** 目前最危险的不是单点 bug，而是：**同一业务意图仍经由多种模型、多条通道和多个所有者表达**，这会在需求继续增长时放大维护成本和回归风险。

---

## 二、执行摘要

### 最危险的 5 个问题

1. **双栈模型长期共存**：UI 与 native 同时使用 legacy `desktop.*`（tab/pane）和 `vnext.*`（node/edge）接口，状态语义已经出现分叉风险。  
   - 证据：`apps/ui/src/App.tsx` 中仍大量调用 `desktop.createTab`、`desktop.createPane`、`desktop.updateTab`、`desktop.updatePane`、`desktop.deletePane`、`desktop.deleteTab`，同时又调用 `vnext.applyAction`。  
   - 证据：`src/app/cef/ipc_router.cc` `BuildVnextStateResponse` 返回 `compat_mode = "dual-stack"`。  
   - 证据：`src/store/dtos.h` 同时定义 `TabRow`、`PaneRow`、`DesktopNodeRow`、`FolderItemRow`、`DesktopEdgeRow`。

2. **IPC 路由器过于中心化**：`src/app/cef/ipc_router.cc` 已演变为系统总线 + 命令分发 + 协调器，成为 native 侧 god object。  
   - 风险：新增功能容易继续塞入同一入口，导致权限边界、事务边界、测试隔离和 API 生命周期管理越来越差。

3. **React 壳层过大且承担系统协调职责**：`apps/ui/src/App.tsx` 不只是 UI 组合层，而是在做桌面编排、乐观更新、pane 生命周期、插件/分享/快照/环境等多域逻辑。  
   - 风险：重渲染、状态重复、功能互相污染、难以做模块级回归。

4. **事件通道未统一，订阅语义不完整**：native 请求调用、native 推送 UI 消息、注入式事件桥、vnext 订阅 stub 并存。  
   - 证据：`apps/ui/src/lib/nativeBridge.ts` 使用 `window.nativeBridge.call/subscribe`；`nativeUiMessageDispatch.ts` 处理 `popup-open-url`、`link-click-open-url`、`external-open-url`、`live-state-changed`；`src/app/cef/ipc_router.cc` 中 `vnext.subscribeEvents` 返回 `mode = "poll_stub"`。

5. **模块边界尚未彻底收口到“能力层”**：plugin / agent / collab / share / storage governance 都已存在，但更多是“并行挂接能力”，不是统一 contract-first capability plane。  
   - 风险：未来功能扩展容易绕过统一审计、隔离、回放和权限控制面。

### 最值得肯定的 5 个优点

1. **CEF 环境隔离不是口头承诺，已有实际落地**。  
   - 证据：`MainWindow::GetOrCreateEnvRequestContext` in `src/app/win/main_window.cc`，按 env 创建并缓存 `env_cache/<env>` 下的 `CefRequestContext`。

2. **原生生命周期处理有明显防御性设计**。  
   - 证据：`LiveBrowserManager` 管理 attach generation / close_requested / stale destroy；`MainWindow` 使用 `TryCloseBrowser()` 和 `OnBrowserBeforeClose` 协调关闭。

3. **持久化层并非玩具级**。  
   - 证据：`src/store/store_db.cc` 使用 `PRAGMA journal_mode=WAL;` 与 `PRAGMA foreign_keys=ON;`，还有迁移、损坏备份与重建逻辑。

4. **selfcheck 文化明显强于一般桌面仓库**。  
   - 证据：`.github/workflows/e2e.yml` 已串起大量 runner selfcheck：workspace、snapshot、node migration、desktop perf、native lifecycle、env isolation、storage gc、share、livepane、quick resume、plugin 等。

5. **快照 / 分享 / 存储治理 / 审计 已经形成产品级雏形**。  
   - 证据：`snapshotter.cc`、`workspace_snapshot.cc`、`snapshot_payload.cc`、`template_share.cc`、`storage_governance.cc`、`audit/action_log.cc`。

### 最高优先级整改顺序（建议 90 天内）

1. **冻结并收敛 legacy tab/pane 写路径**，明确 vnext 为唯一真相模型。  
2. **拆分 `ipc_router.cc`** 为 capability-oriented handlers。  
3. **拆分 `App.tsx`**，将桌面编排、live pane、share/plugin/internal 页面协调分层。  
4. **定义统一事件流 contract**，替换 `poll_stub` 与分散 UI message 通道。  
5. **把 storage / env / audit / plugin 的 enforcement 从“存在”升级为“默认必经”**。

---

## 三、审查维度与结论（12 类典型架构错误）

> 状态枚举：**已规避 / 部分存在 / 明显存在 / 高危存在**

### 1. 生命周期与资源所有权失控

- **状态**：**部分存在**
- **严重度**：高
- **风险类型**：崩溃 / 关闭卡死 / 残留浏览器对象 / 生命周期竞态

#### 证据

- `src/app/win/main_window.cc`
  - `GetOrCreateEnvRequestContext`
  - live browser 创建处使用 `CefBrowserHost::CreateBrowserSync`
  - 顶层关闭使用 `host->TryCloseBrowser()`
- `src/app/live_browser_manager.cc`
  - 管理 `browser`、`devtools`、`close_requested`、`attach_generation`
- `src/app/cef/client_handler.cc`
  - 生命周期回调参与关闭流程

#### 判断

该仓库**不是完全没有生命周期设计**，相反，它已经做了不少正确动作：

- 基于 `CefRefPtr` 的引用计数对象持有；
- `TryCloseBrowser()` 路径符合 CEF 推荐关闭方式；
- `OnBeforeClose` / browser destroyed 路径已有 stale close 防护；
- live browser 与 main browser 至少在结构上被显式管理。

但问题在于：**live pane 生命周期不是单点真相，而是 UI、`MainWindow`、`LiveBrowserManager` 三方协作结果**。这使得“谁拥有创建权、谁拥有销毁权、何时允许忽略迟到回调”变得不够直观。

#### 与最佳实践的差距

- **CEF 官方注释**强调：
  - `CefBrowserHost::TryCloseBrowser()` / `CloseBrowser(false)` 应是顶层窗口关闭主入口；
  - `OnBeforeClose()` 之后不要再对 browser 做正常调用；
  - 应在所有 browser 都完成 `OnBeforeClose()` 后再退出。  
- **C++ Core Guidelines**强调：资源必须有清晰 owner，优先 RAII 和单点释放语义，避免“跨层共享但无明确所有者”的状态机。

当前实现的问题不在“没用 RAII”，而在**业务级对象图所有权仍跨多层分散**。

#### 建议

- 将 live pane 生命周期明确收口为：**UI 发意图，native 单点状态机执行**；
- 给 live browser 增加更明确的状态枚举（creating/attached/closing/closed/aborted）；
- 统一所有 late callback 的代际校验策略；
- 在关闭路径输出结构化 trace（pane_id / browser_id / generation / reason）。

#### 建议回归检查

- 重复 attach/detach 同一 pane；
- 关闭顶层窗口时存在多个 live browsers + DevTools；
- renderer crash 后对象清理；
- shutdown 期间迟到 `OnBeforeClose` / `OnLoadEnd` 事件。

---

### 2. IPC / 事件总线失控

- **状态**：**高危存在**
- **严重度**：极高
- **风险类型**：协议分裂 / 调试困难 / 行为不一致 / 权限边界失真

#### 证据

- `src/app/cef/ipc_router.cc`
  - 巨型 `if (method == "...")` 分发中心
  - `BuildVnextStateResponse`
  - `ApplyVnextAction`
  - `if (method == "vnext.subscribeEvents")` 返回 `poll_stub`
- `apps/ui/src/lib/nativeBridge.ts`
  - `window.nativeBridge.call`
  - `window.nativeBridge.subscribe`
- `apps/ui/src/lib/nativeUiMessageDispatch.ts`
  - `popup-open-url`
  - `link-click-open-url`
  - `external-open-url`
  - `live-state-changed`
- `src/app/cef/client_app.cc`
  - renderer 注入桥与 link click reporting

#### 判断

这是目前全仓最需要警惕的问题之一。系统里至少存在以下几种“跨边界通信方式”：

1. `nativeBridge.call(method, params)` 请求-响应；
2. `nativeBridge.subscribe(...)` native -> UI 推送；
3. 由 native 发送的 UI message type 分发；
4. 注入式 link-click/reporting 机制；
5. `vnext.subscribeEvents` 的轮询占位实现；
6. agent 审计 / replay 的 cursor-based 事件读取。

这说明系统**已经有事件驱动需求**，但尚未形成统一 contract：

- 哪些是 command；
- 哪些是 domain event；
- 哪些是 transport event；
- 哪些可回放；
- 哪些具备顺序和幂等语义。

#### 与最佳实践的差距

- CEF 官方语义要求宿主明确 browser process / renderer process / UI thread 职责；
- 架构上更推荐 **command/query/event 分层**，而不是所有消息都平铺在同一 method space；
- `poll_stub` 说明你们已经意识到订阅流的重要性，但目前 contract 还没收口。

#### 建议

- 定义统一的 IPC schema：
  - `query.*`
  - `command.*`
  - `event.*`
- 将 `ipc_router.cc` 拆分为按 capability 的 handler：desktop / live / env / plugin / snapshot / share / storage / agent / collab；
- 统一 event envelope：`event_id`、`source`、`entity_type`、`entity_id`、`version`、`ts`、`correlation_id`；
- 明确哪些事件可审计回放，哪些只是 UI hint；
- 尽快将 `vnext.subscribeEvents` 从 stub 升级为真实增量流。

#### 建议回归检查

- UI 和 native 对同一删除操作是否收到重复事件；
- 同一 pane 的 live-state-changed 顺序性；
- plugin/agent/collab 是否都走统一 envelope；
- `desktop.*` 与 `vnext.*` 并发操作时的一致性。

---

### 3. 领域模型双栈长期并存

- **状态**：**高危存在**
- **严重度**：极高
- **风险类型**：状态漂移 / 删除不完整 / 历史兼容负债滚雪球

#### 证据

- `src/store/dtos.h`
  - `TabRow`
  - `PaneRow`
  - `DesktopNodeRow`
  - `FolderItemRow`
  - `DesktopEdgeRow`
- `src/store/store_db.cc`
  - migration 12 中 `DROP TABLE IF EXISTS panes;` 与 `DROP TABLE IF EXISTS tabs;`
- `src/app/cef/ipc_router.cc`
  - `resp["compat_mode"] = "dual-stack"`
- `apps/ui/src/App.tsx`
  - 仍显著使用 `desktop.createTab` / `desktop.createPane` / `desktop.updateTab` / `desktop.deleteTab` 等 legacy API
  - 但删除/连接等动作又调用 `vnext.applyAction`

#### 判断

这是本仓库的**主架构矛盾**。

表面上你们已经在迁移到 `desktop_node / edge / folder_item` 模型；但实际上：

- UI 仍在大量操作 tab/pane；
- native 同时提供 legacy 和 vnext API；
- 状态响应中明确返回 `dual-stack`；
- 数据模型 DTO 仍并存两套结构。

这意味着**系统当前很可能没有单一真相模型**，而是在依赖“映射 + 同步 + 兼容层”维持一致性。

#### 与最佳实践的差距

- React 官方关于状态结构的建议强调：避免重复、避免冗余、避免并列真相源；复杂层级状态应扁平化并以 ID 引用。  
- 当前仓库已经有 vnext graph 模型，但 legacy UI 路径仍在直接写另一套对象语义，违背了“single source of truth”。

#### 建议

- 明确宣布：**vnext graph 是唯一写模型**；
- legacy `desktop.*` 降级为只读兼容层或彻底下线；
- 在 native 端构造明确的 compatibility adapter，而不是让 UI 自己混用两套 API；
- 为“删除 tab/pane -> 删除 node/edge”的映射建立强约束和专项 selfcheck；
- 输出一份 legacy removal burn-down 清单。

#### 建议回归检查

- 删除 tab 后 node/edge/folder_item 是否残留；
- 导入/导出后双模型是否一致；
- quick resume / snapshot / share / audit replay 后 legacy 与 vnext 是否分叉；
- graph link spawn / auto newtab / livepane attach 是否都只依赖 vnext 真相源。

---

### 4. React 状态源重复与壳层过大

- **状态**：**明显存在**
- **严重度**：高
- **风险类型**：难维护 / 重渲染 / 局部修复引起跨域回归

#### 证据

- `apps/ui/src/App.tsx` 是超大协调层，涉及：
  - tab/pane 创建删除更新
  - vnext graph action
  - live pane 生命周期
  - 内部页 / 插件页 / web 页协调
  - share / snapshot / env / storage / dock 等行为
- `apps/ui/src/lib/desktopGraphState.ts`
- `apps/ui/src/lib/livePaneState.ts`
- `apps/ui/src/lib/nativeBridge.ts`

#### 判断

`App.tsx` 已不是“页面根组件”，而是**系统控制面板**。这通常意味着：

- 过多临时状态集中于单文件；
- 乐观更新与 native 确认交织；
- 业务边界难按 feature 切片；
- 难以做到组件级、hook 级、state-slice 级回归测试。

同时，UI 当前还存在**先本地改，再调用 native，再局部补救**的路径，虽然响应更快，但在双栈过渡期更容易制造“看起来成功、真实状态没收口”的假一致。

#### 与最佳实践的差距

React 官方最佳实践中，与你们最相关的 3 条是：

1. **避免重复状态**；
2. **层级数据应扁平化，以 ID/关系表达**；
3. **不要把可派生值再存一份 state**。

仓库中已有 `desktopGraphState.ts` 这种更合理的图状态载体，但 `App.tsx` 仍保留大量 legacy orchestration，说明分层还没完成。

#### 建议

- 将 `App.tsx` 拆为：
  - desktop-shell orchestration
  - livepane orchestration
  - share/snapshot/settings surface
  - routing/plugin/internal surface
- 将“native 交互 + optimistic reducer + reconciliation”抽到专门 hooks/store 层；
- 用 feature store 替代根组件里的大状态袋；
- 对 node/edge、pane live state、plugin registry、internal page state 分别设 slice owner。

#### 建议回归检查

- 删除 pane / 删除 tab / graph link spawn 时 UI 与 native 最终一致性；
- 插件页与内部页切换时的 state 保留/重置行为；
- 大工作区下拖动/聚焦/缩放的 render cost；
- 乐观更新失败后的 UI 回滚完整性。

---

### 5. 模块边界塌缩为 God Object / God File

- **状态**：**明显存在**
- **严重度**：高
- **风险类型**：扩展困难 / 审查困难 / 安全边界模糊

#### 证据

- `src/app/cef/ipc_router.cc`：几乎贯穿 app/plugin/storage/share/live/desktop/vnext/agent/collab/env/snapshot 等全部能力
- `apps/ui/src/App.tsx`：承载桌面主壳大量跨域逻辑
- `src/runner/main.cc`：巨大自检/修复/导出/验证入口
- `src/integrations/template_share.cc`：分享导入导出逻辑高度集中

#### 判断

这类文件在早期很高效；但一旦系统变为“桌面平台 + 浏览器内核 + 插件 + agent + snapshot + share + governance”的复杂度，继续扩展就会让：

- 代码 review 粒度失效；
- ownership 不清；
- 某个模块的变更牵出无关行为；
- 单文件冲突成为常态。

#### 与最佳实践的差距

C++ Core Guidelines 和更一般的模块化原则都强调：

- 接口先于实现；
- 边界清晰；
- owner 明确；
- 减少全局协调器承担的领域知识。

#### 建议

- `ipc_router.cc` 按 capability 拆目录与 handler；
- `App.tsx` 拆 feature shell；
- `runner/main.cc` 用 registry + 独立 selfcheck module；
- `template_share.cc` 再分 archive packing / workspace materialization / env policy / snapshot policy。

#### 建议回归检查

- 统计单文件 churn / PR 冲突率；
- 任一 feature 新增是否必须改 `App.tsx` 或 `ipc_router.cc`；
- 模块级单元测试能否脱离巨型入口运行。

---

### 6. SQLite 模式迁移与持久化兼容治理不足

- **状态**：**部分存在**
- **严重度**：中高
- **风险类型**：升级失败 / 历史数据偏差 / 迁移后兼容层混乱

#### 证据

- `src/store/store_db.cc`
  - `PRAGMA journal_mode=WAL;`
  - `PRAGMA foreign_keys=ON;`
  - 多轮 schema migration
  - 数据库损坏备份与重建
  - migration 12 drop old `panes` / `tabs`
- `src/store/store_worker.cc`
  - 后台 worker 执行 store 任务

#### 判断

SQLite 使用姿势总体是好的：

- 开启 WAL；
- 开启外键；
- 有 migration 版本演进；
- 有 corruption backup/recreate 兜底。

但当前最大风险不在 SQLite 本身，而在：**schema 已经向新模型推进，但上层 API / UI 仍在双栈兼容**。这会让“数据库 schema 已收口”与“业务模型仍未收口”之间出现长期拉扯。

#### 与最佳实践的差距

- SQLite 官方最佳实践强调：
  - 使用事务包裹批量更新；
  - WAL/foreign_keys 是正确基础；
  - 复杂迁移要有明确版本与兼容策略；
  - 需要完整性检查与维护操作。  
- 当前仓库在基础 pragma 上做得对，但还应把**模型收口策略**和**迁移后兼容层退出策略**更系统化。

#### 建议

- 所有跨表结构变更统一在事务内完成；
- 将 compatibility adapter 与 schema migration 文档化绑定；
- 增加“迁移后 graph-state 一致性检查”；
- 对 share/import/quick-resume/snapshot 恢复后的 schema state 做专项验证。

#### 建议回归检查

- 从旧版本 DB 升级到当前版本；
- 迁移被中断后的恢复；
- share 导入后再迁移；
- runner 的 node migration selfcheck 覆盖 legacy 数据形态。

---

### 7. 并发 / 线程语义与跨线程调用边界不够显式

- **状态**：**部分存在**
- **严重度**：中高
- **风险类型**：偶发竞态 / UI 线程违规 / 隐式异步

#### 证据

- `MainWindow::GetOrCreateEnvRequestContext` 在非 UI 线程调用时会 warn
- CEF browser host / close / zoom / visible navigation 等接口本身带 UI thread 约束
- `store_worker` 使用后台线程处理持久化
- audit / collab / plugin / snapshot 等模块都存在跨层异步行为

#### 判断

系统已经意识到线程语义问题，但目前更多表现为**“在关键点补 warning / 用局部锁保护”**，而不是**全局性线程 contract**。

#### 与最佳实践的差距

- **CEF 官方**大量 API 都明确了 UI thread 约束；
- **C++ Core Guidelines**建议用 RAII 包装锁、减少共享可变状态、缩短锁范围。

当前代码的风险点不一定是“已经错误”，而是**当功能继续叠加时，很容易变成错误**。

#### 建议

- 给关键 native capability 标注 thread contract；
- 封装统一的 UI-thread dispatch helper；
- 将跨线程共享状态尽量改为消息传递；
- 对 `store_worker`、live browser、audit replay 等路径增加 trace correlation。

#### 建议回归检查

- 压力下并发 attach/detach/navigate live pane；
- 大量 snapshot/share 导入导出与 UI 同时操作；
- runner 并行 selfcheck 时的状态隔离。

---

### 8. RequestContext / 环境隔离语义做了，但未完全形成系统级隔离模型

- **状态**：**部分存在**
- **严重度**：高
- **风险类型**：cookie/cache 泄露 / env 语义名存实亡 / 合规问题

#### 证据

- `src/app/win/main_window.cc`
  - `GetOrCreateEnvRequestContext`
  - cache path: `%APPDATA%/.../env_cache/<env>`
- `.github/workflows/e2e.yml`
  - 已有 `env isolation selfcheck`
- `template_share.cc`
  - env 相关元数据与冲突策略处理
- `storage_governance.cc`
  - env packages metadata / session blobs / related roots 纳入治理分类

#### 判断

这部分是仓库的**亮点之一**：你们真的在做 env 级请求上下文隔离，而不是只在 UI 上挂个标签。

但从系统级架构角度看，当前还欠一步：**将 env 隔离变为全局 contract，而不只是浏览器缓存隔离**。例如：

- 插件是否总能感知并遵守 env boundary？
- 审计、分享、快照、collab 是否都在同一 isolation 规则下？
- 非网络层缓存/临时文件/下载内容是否也强绑定 env？

#### 与最佳实践的差距

CEF 官方 `CefRequestContext` 文档明确指出：

- 不同 request context 的 browser 不会在同一 renderer process 中托管；
- cache path 为空则是 incognito；
- context 可共享存储，也可完全隔离。  
这意味着你们已经踩在正确轨道上，但还需把其扩展为**更上层的 capability boundary**。

#### 建议

- 将 env_id 变成跨 plugin / snapshot / audit / share / collab 的显式一等字段；
- 做全链路 env provenance 追踪；
- 对导入导出时 env 复制/重映射/覆盖策略再细化；
- 建立“env boundary breaker” CI 规则。

#### 建议回归检查

- 两个 env 下同域 cookie/session/permission 是否泄露；
- share/import 后 env 绑定是否正确重建；
- collab 与 agent 操作是否带 env 上下文。

---

### 9. 插件 / Agent / 审计 / 协作架构缺乏统一能力平面

- **状态**：**明显存在**
- **严重度**：高
- **风险类型**：功能能加但难治理 / 审计与权限不统一 / 回放范围受限

#### 证据

- `src/integrations/plugin_runtime.cc`
- `src/integrations/agent_runtime.cc`
- `src/integrations/collab_runtime.cc`
- `src/audit/action_log.cc`
- `src/app/cef/ipc_router.cc` 中 `agent.*`、`plugin.*`、`collab.*` 入口

#### 判断

这些能力都已经存在，但从架构形态看更像：

- plugin：manifest + pane/command/menu/settings 注册层；
- agent：基于 JSONL 审计流的状态读取与 replay；
- collab：偏模拟/内存 authority overlay；
- audit：追加日志 + cursor 读取。

也就是说，**它们是可工作的子系统，但还没有被统一为同一“能力合同”**。这会造成：

- 哪些动作必须被审计，不够统一；
- 哪些动作允许 agent / plugin 发起，不够统一；
- 哪些状态变更可 replay / 可协作传播，不够统一。

#### 与最佳实践的差距

理想的桌面平台架构会把 plugin / agent / collab 都建立在同一 action/event schema 上，再由 capability policy 决定可见性与可执行性。

当前实现更像“多个成熟中的子系统并排接入”。

#### 建议

- 定义统一 capability model：
  - resource
  - action
  - event
  - permission
  - auditability
  - replayability
- agent / plugin / collab 都走同一 action envelope；
- audit log 升级为结构化事件流，而不是主要依赖 ad hoc JSONL cursor 语义；
- 让 replay 和 collab 尽量复用同一 reducer/apply contract。

#### 建议回归检查

- agent replay 后的 UI/native 一致性；
- plugin action 是否都能被 audit；
- collab overlay 合并是否保留 env 和权限语义。

---

### 10. 存储治理 / 快照 / 分享 功能强，但 enforce 不够统一

- **状态**：**部分存在**
- **严重度**：中高
- **风险类型**：磁盘膨胀 / 数据陈旧 / 恢复语义不一致

#### 证据

- `src/integrations/storage_governance.cc`
  - 分类统计与 GC 候选
  - degraded mode
- `src/integrations/snapshotter.cc`
  - 自动快照
- `src/integrations/workspace_snapshot.cc`
- `src/integrations/snapshot_payload.cc`
- `src/integrations/template_share.cc`
  - `.integrishare` 导入导出、offline assets、env 元数据、snapshot 处理

#### 判断

这部分成熟度其实不错，远高于“只有导出按钮”的桌面应用。但问题是：

- governance 已经会算、会给计划、会降级；
- snapshot/share 已经会落文件、搬资产、做 manifest；
- 可是**是否所有相关子系统都必经治理面**，目前看还不够强。

#### 与最佳实践的差距

最佳实践不是“有 GC 和 quota”，而是：**所有可产生持久化副产物的能力都默认进入治理面**。目前仓库在这条线上还像“覆盖率不错，但不是绝对约束”。

#### 建议

- 把治理钩子做成写路径默认中间层；
- 对 snapshot/share/import/export 建立统一 quota accounting；
- 把 audit / plugin storage / collab cache 的清理策略再标准化；
- 将 degraded mode 纳入 UI 明示和 API 响应语义。

#### 建议回归检查

- 快照频繁生成后 GC 是否正确清理；
- share 导入导出是否重复拷贝大资源；
- degraded mode 下哪些功能被限制，是否一致。

---

### 11. 观测性、审计性与可回放性不足以支撑复杂平台长期演进

- **状态**：**部分存在**
- **严重度**：中高
- **风险类型**：问题难追踪 / 难定位多层时序 bug

#### 证据

- `src/audit/action_log.cc`：JSONL append-only
- `src/integrations/agent_runtime.cc`：cursor-based 读取与 replay
- `MainWindow` / native 层存在日志输出
- runner selfcheck 很多，但运行时跨层 correlation 还不够统一

#### 判断

仓库已经拥有“审计”和“回放”的雏形，这是很强的信号。但对一个 CEF + native + React + plugin + agent + snapshot 系统来说，仅有 JSONL action log 还不足以构成完整 observability 面。

#### 与最佳实践的差距

理想状态下，应能把：

- UI action
- native command
- browser lifecycle
- persistence mutation
- plugin/agent 发起源  
统一串在同一 correlation id 链路里。

#### 建议

- 定义全链路 correlation id；
- 将 action log 与 IPC event envelope 对齐；
- 为关键跨层操作输出结构化 tracing；
- runner 失败时默认收集对应 artifacts。

#### 建议回归检查

- 任一 selfcheck 失败是否能快速定位到 native/UI/store 哪一层；
- replay 的事件能否映射回具体 entity 和 capability。

---

### 12. CI / 自检体系虽强，但仍缺少若干关键门禁与工作流治理

- **状态**：**部分存在**
- **严重度**：中
- **风险类型**：回归漏检 / 工作流浪费 / 失败调查困难

#### 证据

- `.github/workflows/e2e.yml`
  - windows-latest
  - CEF cache / vcpkg / CMake build
   - `scripts/check_boundaries.ps1`
  - 大量 runner selfcheck
- `docs/CI.md`
  - 已有 CI 策略说明

#### 判断

你们的 CI 比很多桌面仓库都强，尤其是 native + selfcheck 的广度非常好。但从 GitHub Actions 最佳实践看，还缺几件很实用的事：

- workflow/job concurrency；
- 更系统的 artifact 上传；
- 失败时最小复现材料自动留存；
- 更细粒度 job 拆分与 fail-fast 策略；
- PR 层与 nightly 层职责区分。

#### 与最佳实践的差距

GitHub Actions 官方建议中与你们最相关的点：

- 使用 `concurrency` 避免同一分支重复执行浪费资源；
- 上传构建产物与测试报告 artifacts 便于诊断；
- cache 与 matrix 配合使用；
- 依据 workflow/job 特性做分层，而不是把所有检查长期堆在一个 job 里。

#### 建议

- 给 `e2e.yml` 增加 workflow-level `concurrency`；
- 上传 `out/e2e_runs`、关键 stdout、自检报告、崩溃 dump/日志为 artifacts；
- 把 build / smoke / heavy selfcheck 拆成分层 jobs；
- 增加 nightly 深度回归与 PR 快速回归分流；
- 对 flaky selfcheck 增加 quarantine 策略而不是静默跳过。

#### 建议回归检查

- 同一分支快速多次 push 时是否重复跑满所有重任务；
- 失败后是否无需复现即可下载 artifacts 分析。

---

## 四、跨领域综合判断

### 1. 这是“过渡期双栈系统”，不是“纯新架构系统”

`dual-stack` 不是注释，而是当前事实。只要这点不结束，很多局部优化都只能算止痛片。

### 2. 真正的风险中心不是某个库，而是“同一意图经过多层多模型表达”

例如删除 pane / tab / node 的语义在 UI、native、store、snapshot、audit 中都必须收口，否则 bug 会变成“看起来偶现，实则结构性”。

### 3. 仓库最强资产是 selfcheck 和工程纪律，最弱点是边界收口速度不够

这意味着：**项目有能力继续修好，但必须主动做架构收敛，而不是只靠新增 selfcheck 压住复杂度。**

---

## 五、最可能在生产出现的 5 个热点缺陷

1. **删除类操作出现双栈残留**  
   - 场景：UI 删除 tab/pane 后 legacy 层和 vnext graph 层状态不完全同步，导致 quick resume / snapshot / reload 后“幽灵节点”或“空壳 pane”。

2. **live pane attach/detach 竞态导致错误复用旧 browser**  
   - 场景：快速切换/关闭/重开同一 pane，迟到关闭回调与新 attach generation 交错。

3. **env 隔离在非浏览器缓存层面被绕过**  
   - 场景：插件存储、分享导入、session blob、审计/协作缓存没有完全跟随 env contract。

4. **React 乐观更新成功但 native 落地失败，最终状态长时间漂移**  
   - 场景：`App.tsx` 先本地改、后 nativeCall，如果补偿路径不完全，会出现视觉成功 / 实际未持久化。

5. **IPC 事件顺序问题导致 UI 呈现与 native 实际状态短暂或长期不一致**  
   - 场景：`live-state-changed`、link-click、popup-open-url、vnext/poll 事件混杂时出现顺序错觉。

---

## 六、建议立即补上的 8 个 CI 门禁

1. **workflow-level concurrency**  
   - 同分支新的推送取消旧的重型 e2e。

2. **artifact 上传**  
   - 上传 `out/e2e_runs/**`、关键 stdout、selfcheck 报告、日志、失败截图/状态文件。

3. **legacy/vnext 一致性专项 selfcheck**  
   - 删除、迁移、恢复、导入后检查 graph 与 legacy 影子状态是否一致。

4. **IPC contract gate**  
   - 对 method 名称、event envelope、弃用接口进行 schema 校验，禁止新增未分层的 ad hoc 命令。

5. **App.tsx / ipc_router.cc 体积与变更门禁**  
   - 超阈值提示或阻止继续膨胀，推动拆分。

6. **env boundary gate**  
   - 扫描新增持久化路径是否声明 env 归属，防止旁路缓存。

7. **snapshot/share round-trip gate**  
   - 导出 -> 删除本地 -> 导入 -> 运行一致性自检。

8. **failure triage bundle**  
   - workflow 失败时自动打包 runner logs、数据库、manifest、selfcheck 输出，便于离线分析。

> 可继续扩展：
> - nightly 深度回归 job；
> - stress/fuzz delete-attach-navigate job；
> - DB migration corpus gate；
> - plugin capability audit gate。

---

## 七、建议的整改路线图

### P0：必须先做（1~3 周内确定方案）

1. **宣布 vnext graph 为唯一写模型**  
2. **冻结新增 legacy `desktop.*` 写接口**  
3. **给 `ipc_router.cc` 做 capability 拆分设计**  
4. **给 `App.tsx` 做 feature shell 拆分设计**  
5. **定义统一 event envelope 与 correlation id**

### P1：1~2 个迭代内完成

1. 将 delete/create/update 主路径全部收口到 vnext action；
2. 实现真实 `vnext.subscribeEvents`；
3. 让 plugin / agent / collab 接入统一 action/event contract；
4. runner 新增 legacy-vnext consistency suite；
5. CI 增加 artifact 和 concurrency。

### P2：中期优化

1. storage governance 默认接管所有持久化副产物；
2. observability 升级为结构化 trace；
3. 对 import/export/snapshot/replay 做统一 capability policy；
4. 清理 legacy DTO 和兼容路径。

---

## 八、Legacy 移除检查清单

- [ ] `apps/ui/src/App.tsx` 不再直接写 `desktop.createTab/createPane/updateTab/updatePane/delete*`
- [ ] `src/app/cef/ipc_router.cc` 中 legacy desktop 写接口标记弃用或只读
- [ ] `src/store/dtos.h` 中 legacy row 类型退出核心写路径
- [ ] runner 增加双栈残留检查
- [ ] snapshot/share/import/replay 全部只对 vnext 真相模型负责
- [ ] 文档中明确 migration cutoff 版本与兼容终止点

---

## 九、Context7 / 官方文档对本仓库最有用的 10 条最佳实践

1. **CEF：顶层关闭流程优先走 `TryCloseBrowser()` / `CloseBrowser(false)`，并以 `OnBeforeClose()` 作为 browser 最终销毁边界。**  
   - 来源：CEF `cef_browser.h`、`cef_life_span_handler.h`

2. **CEF：`OnBeforeClose()` 之后不要再把 browser 当成可正常操作对象；应用应在所有 browser 完成关闭后再退出。**  
   - 来源：CEF `cef_life_span_handler.h`

3. **CEF：不同 `CefRequestContext` 的 browser 不会托管在同一 render process；context 隔离是真实进程/缓存边界，不只是配置项。**  
   - 来源：CEF `cef_request_context.h`

4. **C++：资源和锁应由 RAII 持有，不要依赖手工 `lock/unlock` 或跨层隐式释放。**  
   - 来源：C++ Core Guidelines RAII / mutex locking guidance

5. **C++：所有权必须可读、可追踪；用 owner / handle / smart pointer 表达资源生命周期。**  
   - 来源：C++ Core Guidelines ownership/lifetime guidance

6. **React：避免重复状态与镜像状态；能由现有 state 计算出来的值不要再存一份。**  
   - 来源：React `choosing-the-state-structure`

7. **React：复杂层级数据应扁平化，用 ID 与关系表达，而不是深层嵌套重复结构。**  
   - 来源：React `choosing-the-state-structure`

8. **React：组件状态的保留/重置取决于树中的位置与 identity，结构切换会导致 state reset。**  
   - 来源：React `preserving-and-resetting-state`

9. **SQLite：WAL + foreign_keys 是正确基础，但 schema 迁移、批量更新与兼容策略仍需显式事务化管理。**  
   - 来源：SQLite docs / PRAGMA / transaction guidance

10. **GitHub Actions：重型工作流应使用 `concurrency` 控制并在失败时上传 artifacts，以降低浪费并提高诊断效率。**  
   - 来源：GitHub Actions workflow syntax / concurrency / artifacts docs

---

## 十、结论

### 最终判断

**当前仓库已经具备继续演进成稳定桌面平台的基本条件，但必须把“过渡态”尽快结束。**

如果继续保持：

- native 巨型路由中心；
- React 巨型壳层；
- legacy + vnext 双写；
- 事件通道多头并存；
- capability enforcement 不统一；

那么未来每新增一个功能，都会让复杂度以**乘法**而不是**加法**增长。

反过来，如果优先完成：

- **模型收口**（vnext 唯一真相源）
- **通道收口**（统一 IPC/event envelope）
- **边界收口**（拆 god files，能力化 handler）

那么现有的 selfcheck、env isolation、snapshot/share/governance 这些优势会真正转化为长期壁垒，而不是“复杂系统里少数做得不错的模块”。

---

## 十一、审查中引用的关键仓库证据（非完整列表）

- `src/app/main.cc`
- `src/app/win/main_window.h`
- `src/app/win/main_window.cc`
- `src/app/cef/client_app.cc`
- `src/app/cef/client_handler.cc`
- `src/app/cef/ipc_router.h`
- `src/app/cef/ipc_router.cc`
- `src/app/live_browser_manager.h`
- `src/app/live_browser_manager.cc`
- `src/app/operation_manager.h`
- `src/app/operation_manager.cc`
- `src/app/workspace_layout.h`
- `src/app/workspace_layout.cc`
- `src/store/dtos.h`
- `src/store/store_api.h`
- `src/store/store_db.h`
- `src/store/store_db.cc`
- `src/store/store_worker.h`
- `src/store/store_worker.cc`
- `src/integrations/workspace_snapshot.cc`
- `src/integrations/snapshot_payload.cc`
- `src/integrations/snapshotter.cc`
- `src/integrations/template_share.cc`
- `src/integrations/plugin_runtime.cc`
- `src/integrations/agent_runtime.cc`
- `src/integrations/collab_runtime.cc`
- `src/integrations/storage_governance.cc`
- `src/audit/action_log.cc`
- `apps/ui/src/App.tsx`
- `apps/ui/src/lib/desktopGraphState.ts`
- `apps/ui/src/lib/livePaneState.ts`
- `apps/ui/src/lib/nativeBridge.ts`
- `apps/ui/src/lib/nativeUiMessageDispatch.ts`
- `apps/ui/src/routing/internalPages.tsx`
- `apps/ui/src/routing/pluginRegistry.tsx`
- `apps/ui/src/routing/paneUrl.ts`
- `src/runner/main.cc`
- `.github/workflows/e2e.yml`
- `docs/CI.md`

---

## 十二、审查中参考的外部最佳实践来源

- CEF 官方头文件与生命周期/RequestContext 注释：
  - `cef_browser.h`
  - `cef_life_span_handler.h`
  - `cef_request_context.h`
- React 官方文档：
  - `choosing-the-state-structure`
  - `preserving-and-resetting-state`
  - `useReducer`
- SQLite 官方文档与 PRAGMA / transaction guidance
- GitHub Actions 官方 workflow syntax / concurrency / artifacts 文档
- C++ Core Guidelines（RAII / ownership / lifetime / concurrency）

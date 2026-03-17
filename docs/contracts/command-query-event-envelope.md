# Integritellent Command / Query / Event Envelope 草案

**Status**: Draft  
**Authors**: Integritellent  
**Last Updated**: 2026-03-16  
**Audience**: Core maintainers, shell/runtime implementers, plugin authors, agent/runtime engineers, CI/tooling contributors

---

## 1. 摘要

Integritellent 需要一套统一的 Command / Query / Event Envelope，用于替代零散、不可组合、不可审计、不可回放的 ad-hoc IPC 调用。

这套 Envelope 的目标是：

- 统一壳层与内核/运行时之间的通信形态
- 统一用户、插件、智能体、协作节点、系统任务的动作表达
- 统一查询、执行、订阅、审计、回放的协议基础
- 为多壳层、多运行时、世界服务化演进预留稳定契约

本文档定义：

- 为什么需要统一 Envelope
- Command / Query / Event 三类消息的职责边界
- Envelope 字段规范
- 生命周期与错误处理约定
- 审计、回放、CI、自检与兼容演进方式

---

## 2. 设计目标

统一 Envelope 必须满足以下目标：

1. **统一动作表达**  
   用户操作、插件调用、agent 行为、协作行为、系统后台行为都应能落在同一种 envelope 模型上。

2. **可审计**  
   任一重要行为都应具备 correlation 能力，支持从 UI 操作追踪到 runtime 执行，再到 artifact、audit 和回放。

3. **可回放**  
   Command/Event 至少要具备重建关键行为序列的可能性。

4. **可多壳层消费**  
   CEF shell、未来 Web shell、Unity shell 等都应消费同一协议，而不是各自发明一套。

5. **可服务化**  
   本地 shell ↔ runtime 以及未来 shell ↔ world service 都应能共享同一消息形状。

6. **可渐进迁移**  
   允许从现有 IPC 路径迁移，但最终运行时只保留一套统一 contract。

---

## 3. 非目标

当前阶段，这套 Envelope 不负责：

1. 定义所有领域对象的字段细节
2. 替代所有内部函数调用
3. 强制每一个极细粒度状态变化都走 Event
4. 成为通用分布式消息系统
5. 解决所有离线冲突同步问题

它的职责是定义系统级交互协议，而不是替代内部所有实现细节。

---

## 4. 为什么需要统一 Envelope

如果没有统一 Envelope，系统会自然退化为：

- 前端要什么就加一个 IPC 方法
- 插件和 agent 各自有不同调用方式
- 协作事件单独定义
- 审计只能靠外围补日志
- Runner/selfcheck 不知道应该检查哪套真路径
- 回放和调试成本极高
- 多壳层和未来 world service 难以共享语义

统一 Envelope 的意义，是把 Integritellent 的“行为”变成可声明、可追踪、可组合、可验证的系统对象。

---

## 5. 三类消息的职责边界

### 5.1 Command
Command 表示“请求系统执行一件可能改变状态的事情”。

特点：

- 有意图
- 可能失败
- 可能需要权限检查
- 可能产生副作用
- 成功后通常会产生一个或多个 Event
- 应当进入审计链

示例：

- `workspace.create`
- `pane.create`
- `pane.minimize`
- `edge.create`
- `env.select`
- `share.export`
- `share.import`
- `template.instantiate`
- `plugin.invoke`
- `run.start`
- `gc.approve`
- `audit.configure`

### 5.2 Query
Query 表示“请求系统返回某种当前状态或计算结果”，不应直接改变核心状态。

特点：

- 只读
- 可缓存（视情况）
- 可权限过滤
- 可审计（按配置）
- 不应直接产生命令性副作用

示例：

- `world.getState`
- `workspace.getSummary`
- `pane.getDetails`
- `registry.listCapabilities`
- `plugin.listInstalled`
- `audit.search`
- `governance.getQuotaStatus`

### 5.3 Event
Event 表示“系统已经发生的事实”。

特点：

- 已发生
- 只追加、不回滚语义
- 可订阅、可广播、可审计
- 不应被当成直接执行入口
- 可以来自用户、系统、plugin、agent、collab、runtime

示例：

- `workspace.created`
- `pane.created`
- `pane.minimized`
- `edge.created`
- `run.started`
- `capability.invoked`
- `artifact.produced`
- `policy.denied`
- `gc.proposed`
- `gc.approved`
- `audit.recorded`

---

## 6. Envelope 总体结构

所有消息类型共享一套顶层 envelope 结构。

建议基础字段如下：

- `envelope_version`
- `message_type` (`command` / `query` / `event`)
- `name`
- `message_id`
- `correlation_id`
- `causation_id`
- `timestamp`
- `source`
- `actor`
- `context`
- `target`
- `payload`
- `meta`

---

## 7. 顶层字段定义

### 7.1 `envelope_version`
当前 envelope schema 版本。  
用于协议升级、兼容和回放。

示例：
```json
{ "envelope_version": "1.0" }
7.2 message_type

可取：

command

query

event

7.3 name

消息的稳定语义名，建议使用 kebab-case 或点分命名。

建议使用点分层级，例如：

workspace.create

pane.create

pane.restore

edge.create

capability.invoke

plugin.install

gc.propose

audit.recorded

7.4 message_id

当前消息唯一 ID。

7.5 correlation_id

同一高层事务链上的消息共享一个 correlation id。
例如用户点击一次按钮，触发 command、多个 event、一个 audit record，都应共享同一 correlation id。

7.6 causation_id

当前消息由哪条上游消息直接引发。
用于重建事件链。

7.7 timestamp

消息产生时间，建议使用 ISO-8601 UTC。

7.8 source

消息来源系统组件。建议结构：

{
  "kind": "shell|plugin|agent|runtime|collab|system|service",
  "id": "cef-shell|plugin.com.example.foo|agent.local.default|..."
}
7.9 actor

行为主体。建议结构：

{
  "actor_type": "user|agent|plugin|system|remote_user|remote_agent",
  "actor_id": "u_123|agent_writer|plugin.com.example.foo|..."
}
7.10 context

行为上下文。至少建议包括：

world_id

workspace_id

run_id（可选）

template_id（可选）

env_id（可选）

shell_id（可选）

session_id（可选）

7.11 target

行为目标。建议结构：

{
  "entity_type": "workspace|pane|node|edge|template|capability|plugin|env|run|artifact|policy",
  "entity_id": "..."
}
7.12 payload

消息主体负载。
应尽量结构化、版本化，不要把任意 blob 混进去。

7.13 meta

附加元数据，例如：

priority

retryable

expected_side_effect_profile

audit_level

tags

debug refs

8. Command Envelope 规范
8.1 Command 的基本语义

Command 表示“请求做一件事”。
它不是事实，也不保证成功。

8.2 Command 最小结构示例
{
  "envelope_version": "1.0",
  "message_type": "command",
  "name": "pane.create",
  "message_id": "cmd_01",
  "correlation_id": "corr_1001",
  "causation_id": null,
  "timestamp": "2026-03-16T10:00:00Z",
  "source": { "kind": "shell", "id": "cef-shell" },
  "actor": { "actor_type": "user", "actor_id": "u_1" },
  "context": {
    "world_id": "world_local",
    "workspace_id": "ws_42"
  },
  "target": {
    "entity_type": "pane",
    "entity_id": null
  },
  "payload": {
    "url": "app://newtab",
    "initial_geometry": { "x": 0, "y": 0, "w": 1280, "h": 720 }
  },
  "meta": {
    "audit_level": "normal"
  }
}
8.3 Command 处理结果

一个 Command 通常会产生以下之一：

成功 + 一个或多个 Event

失败 + 一个 *.rejected / policy.denied / command.failed 类事件

成功但需要后续异步完成（则需要明确运行状态）

8.4 Command 设计原则

Command 必须清晰表达意图，不应混成“通用 setState”

Command 应尽量粗粒度到可审计、可回放的业务动作级别

不应把 UI 临时状态变更大量包装成 Command

9. Query Envelope 规范
9.1 Query 的基本语义

Query 表示“读取或计算当前状态”。

9.2 Query 最小结构示例
{
  "envelope_version": "1.0",
  "message_type": "query",
  "name": "world.getState",
  "message_id": "qry_01",
  "correlation_id": "corr_2001",
  "causation_id": null,
  "timestamp": "2026-03-16T10:00:05Z",
  "source": { "kind": "shell", "id": "cef-shell" },
  "actor": { "actor_type": "user", "actor_id": "u_1" },
  "context": {
    "world_id": "world_local",
    "workspace_id": "ws_42"
  },
  "target": {
    "entity_type": "world",
    "entity_id": "world_local"
  },
  "payload": {
    "include": ["graph", "selection", "runs"]
  },
  "meta": {
    "audit_level": "read_optional"
  }
}
9.3 Query 结果

Query 应返回：

ok

result

errors（若失败）

partial（如适用）

cursor / page_info（如适用）

9.4 Query 设计原则

Query 不应偷偷改状态

Query 不应承担“顺手初始化”之类副作用

Query 结果应尽量稳定、可缓存、可调试

10. Event Envelope 规范
10.1 Event 的基本语义

Event 表示“事实已经发生”。

10.2 Event 最小结构示例
{
  "envelope_version": "1.0",
  "message_type": "event",
  "name": "pane.created",
  "message_id": "evt_01",
  "correlation_id": "corr_1001",
  "causation_id": "cmd_01",
  "timestamp": "2026-03-16T10:00:01Z",
  "source": { "kind": "runtime", "id": "world-runtime" },
  "actor": { "actor_type": "user", "actor_id": "u_1" },
  "context": {
    "world_id": "world_local",
    "workspace_id": "ws_42"
  },
  "target": {
    "entity_type": "pane",
    "entity_id": "pane_99"
  },
  "payload": {
    "url": "app://newtab"
  },
  "meta": {
    "audit_level": "normal"
  }
}
10.3 Event 设计原则

Event 必须是过去式事实

Event 不应承担“命令”语义

Event 应可进入订阅流、审计流、回放流

Event 名称应稳定且不随 UI 改动漂移

11. Source / Actor / Context 的工程意义

这三个字段不是装饰，而是核心。

11.1 Source

告诉系统这条消息来自哪个技术面：

shell

plugin runtime

agent runtime

collab peer

world service

background task

11.2 Actor

告诉系统谁应承担责任或被记录到审计中。

11.3 Context

告诉系统这条消息发生在哪个世界/工作区/运行上下文中。
它对 policy、audit、replay、multiplayer、world service 都非常关键。

12. Correlation / Causation 规则
12.1 Correlation ID

用于表示同一个逻辑事务链。
例如一次“从用户拖线到 AI 生成边并落盘”的过程，可能包含：

edge.create command

edge.created event

capability.invoke command

capability.invoked event

artifact.produced event

audit.recorded event

这些都应共享同一个 correlation_id。

12.2 Causation ID

表示直接上游。
用于明确：

这个事件是由哪个 command 触发的

这个 command 是由哪个 event 或哪个上层 command 推导出来的

12.3 原则

correlation 用于串事务链

causation 用于串直接因果链

不应混用

13. Error Model

Envelope 必须有统一错误模型。

建议至少分三层：

13.1 Transport Error

协议无法被解析、消息不合法、版本不支持等。

13.2 Domain Error

业务规则不满足，例如：

pane 不存在

edge 冲突

env 不可用

snapshot 格式不兼容

13.3 Policy Error

权限/治理拒绝，例如：

无权调用某 capability

host env 访问被拒

audit policy 不允许此操作

建议统一错误返回结构：

error_code

error_type

message

details

recoverable

suggested_action

14. Idempotency 与 Retry

不是所有 command 都适合重试，但 envelope 应能表达重试语义。

建议 meta 中支持：

idempotency_key

retryable

retry_policy_hint

这对以下操作尤其重要：

share export/import

plugin install

audit ingestion

collab sync

remote capability invoke

15. Subscription Model

统一 Event Envelope 后，订阅模型必须真实存在，不能再是 stub。

至少应支持：

按 workspace_id 订阅

按 run_id 订阅

按 target.entity_type/entity_id 订阅

按 name 前缀订阅

按 correlation_id 过滤

按 source / actor_type 过滤（如需要）

Event subscription 必须是 Capability Plane、Agent、Collab、Audit 的共同基础。

16. 审计与回放
16.1 Audit

并不是所有 envelope 都必须完整落 audit，但系统应明确：

哪些 Command 必记

哪些 Event 必记

哪些 Query 可选记

哪些 Actor 类型需要高等级审计

16.2 Replay

可回放不等于事件溯源，但 envelope 至少要支持：

重建关键动作链

重建审批/override 过程

重建失败路径

支持 runner/selfcheck 的 deterministic replay 场景

17. 与 Plugin / Agent / Collab 的关系
17.1 Plugin

插件不应私有发明调用协议，而应：

发 Command

响应 Event

提供 Query-able 元数据

进入审计链

17.2 Agent

Agent 应通过统一 Envelope：

读状态（Query）

发动作（Command）

订阅世界变化（Event）

进入 Audit

17.3 Collaboration

协作不应直接“改 store”，而应通过统一 Envelope 进入系统。
远端动作也应被当作合法 actor/source 处理。

18. Envelope 与 CI / Selfcheck

统一 Envelope 后，至少应新增以下门禁：

IPC contract gate

command/event schema validation

event stream selfcheck（不再允许 stub）

correlation chain selfcheck

audit completeness selfcheck

replay smoke test

legacy ad-hoc IPC ban

19. 兼容与迁移策略

当前仓库若存在 legacy IPC，应遵循：

19.1 迁移期

允许在迁移文档中保留对照关系

允许通过 adapter 暂时转接，但仅在短期迁移阶段

19.2 目标态

运行时只剩统一 Envelope

legacy IPC 名称不再出现在核心代码路径

CI 通过 legacy symbol ban 防止回流

20. 推荐目录与文件

建议逐步形成：

/engine/contracts/envelope/

/engine/contracts/envelope/command-schema.json

/engine/contracts/envelope/query-schema.json

/engine/contracts/envelope/event-schema.json

/docs/contracts/command-query-event-envelope.md

/docs/contracts/ipc-contract-vnext.md

21. 结语

统一 Envelope 不是形式主义，也不是“为了规范而规范”。
它是 Integritellent 从“能跑的桌面应用”走向“可审计、可回放、可多壳层、可服务化、可生态化的世界系统”的必要基础。

Command 让系统知道“要做什么”，
Query 让系统知道“当前是什么”，
Event 让系统知道“已经发生了什么”。
没有统一 Envelope，能力平面、审计平面、协作平面和未来世界服务都无法真正收口。
# Integritellent Capability Plane 草案

**Status**: Draft  
**Authors**: Integritellent  
**Last Updated**: 2026-03-16  
**Audience**: Core maintainers, plugin authors, agent/runtime implementers, shell designers

---

## 1. 摘要

Capability Plane 是 Integritellent 中用于统一接入、声明、治理、调用、审计和组合能力的基础平面。

它的目标是解决以下问题：

- 插件不再只是“挂一个页面”
- 智能体不再只是“暴露几个函数”
- 协作不再绕过系统状态直接改本地
- 审计、权限、治理不再是外挂
- 不同来源的能力可以被统一声明、发现、选择、调用、约束和复用

在 Integritellent 中，Capability Plane 是连接以下要素的桥梁：

- Node
- Interface
- Edge
- Plugin
- Agent
- External System
- Policy
- Audit
- Run

它既是运行时编排的重要基础，也是未来生态成立的前提之一。

---

## 2. 设计目标

Capability Plane 必须满足以下要求：

1. **统一能力表示**
   - 不同来源的能力（内建、插件、智能体、外部系统）必须能被放入同一套模型中。

2. **统一发现与调用**
   - 用户、智能体、模板、运行时都应能通过一致方式理解“有哪些能力可用”。

3. **统一权限与治理**
   - 任一能力被调用前，都应可被 policy 检查、被 capability rule 限制、被审计系统记录。

4. **统一可审计性**
   - 任何通过 Capability Plane 执行的行为都应具备可追溯性。

5. **统一与 Workflow Graph 集成**
   - 能力不是孤立函数，而是图中节点、接口与边的执行基础。

6. **支持未来生态**
   - 插件生态、模板生态、agent 生态都应围绕 Capability Plane 扩展，而不是各自发明一套旁路协议。

---

## 3. 非目标

Capability Plane 当前不负责：

1. 定义最终 UI 长什么样
2. 替代 Workflow Graph 本身
3. 负责所有底层执行实现细节
4. 强制所有能力都远程执行
5. 在 v1 中引入复杂市场、付费、远程沙盒等完整平台能力

它的首要任务是**统一表达和统一接入**，而不是一次性做成完整能力市场。

---

## 4. 核心概念

### 4.1 Capability
Capability 表示一个可被系统调用、组合、治理和审计的能力单元。

Capability 可以来自：

- 内建内核能力
- Shell 提供的本地交互能力
- 插件
- 智能体
- 外部 API / 服务
- 子流程 / 模板
- 未来远程执行环境

Capability 不是 UI 组件，也不是菜单项。  
它是“这个世界里某件事能被做”的声明化表示。

---

### 4.2 Capability Provider
Capability Provider 是能力的实际提供方。

Provider 可以是：

- `core_builtin`
- `plugin`
- `agent`
- `external_system`
- `workflow_template`
- `runtime_service`

Provider 负责说明：

- 它是谁
- 它提供哪些能力
- 这些能力需要什么输入
- 会产生什么输出
- 有什么副作用
- 需要什么权限
- 如何被审计

---

### 4.3 Capability Descriptor
Capability Descriptor 是能力的声明对象，是 Capability Plane 的核心契约。

它应当是稳定、可版本化、可序列化、可导出、可审计的。

建议字段包括：

- `capability_id`
- `provider_kind`
- `provider_id`
- `display_name`
- `description`
- `category`
- `version`
- `required_permissions`
- `audit_level`
- `policy_tags`
- `capability_refs`
- `storage_profile`
- `input_schema_ref`
- `output_schema_ref`
- `side_effect_profile`
- `execution_modes`
- `env_requirements`
- `ui_hints`
- `documentation_ref`
- `examples_ref`
- `source_manifest_ref`
- `source_builtin_metadata_ref`
- `deprecation_status`

---

### 4.4 Capability Invocation
Invocation 表示一次能力调用。

一次调用应至少具备：

- 谁发起
- 调用哪个 capability
- 输入是什么
- 处于哪个 workspace / run / edge 上下文
- 是否需要人工确认
- 是否通过 policy 检查
- 结果是什么
- 产生了哪些 artifact
- 审计记录是什么

---

### 4.4.1 Non-Capability Surface Descriptors

Capability Plane 中并非所有 surface 都是 capability 本体。

以下 surface 使用各自的正式 descriptor，而不是伪装成 capability：

- `CommandDescriptor`
- `ContextActionDescriptor`
- `SettingsDescriptor`

这些 surface 在进入策略层前，会统一投影成 `PolicySubjectDescriptor`。

---

### 4.5 Capability Registry
Registry 是能力注册表。

它用于：

- 注册能力
- 发现能力
- 查询能力元信息
- 做 capability resolution
- 做版本选择
- 做冲突检测
- 供 Dock、Template、Agent、Plugin、Runtime 查找可用能力

Registry 是 Capability Plane 的索引层，不等于执行器。

Registry discovery is still policy-scoped.
`registry.listCapabilities` and `registry.getCapability` must evaluate discovery visibility for the current actor/context rather than exposing the raw full descriptor set unfiltered.
The shared reporting contract for registry discovery is defined in `docs/contracts/discovery-report.md`.

---

## 5. 为什么需要 Capability Plane

如果没有统一 Capability Plane，系统通常会退化成下面几种坏形态：

### 5.1 插件各挂各的
- 有的只加菜单
- 有的只加页面
- 有的偷偷调 native bridge
- 有的自带私有协议
- 有的根本无法审计

### 5.2 智能体调用旁路工具
- 智能体只能看到散乱函数
- 没有清晰输入输出约束
- 审计只能在外围补日志
- 无法做统一权限检查

### 5.3 模板无法真正复用能力
- 模板只能记住一些“操作意图”
- 真正执行时还是人工/硬编码 glue
- 模板无法知道自己依赖哪些能力、权限、插件

### 5.4 协作与治理无法落地
- 某些能力可被调用但不可见
- 某些调用能成功但不进入 audit
- policy 无法作用于“调用动作”本身

Capability Plane 的存在，就是为了让这些问题在系统层被收口。

---

## 6. Capability Plane 在整体架构中的位置

Capability Plane 位于以下几层之间：

- 上游：Workflow Graph / Templates / User Intent / Agent Intent
- 中游：Capability Registry / Policy Enforcement / Audit Hooks / Runtime Orchestration
- 下游：Plugin Runtime / Builtin Runtime / External Adapters / Agent Executors / Workflow Runs

换句话说：

- Graph 决定“为什么做”
- Capability Plane 决定“能用什么做”
- Runtime 决定“怎么做、什么时候做、做成什么样”

---

## 7. 能力的分类模型

v1 建议至少支持以下 capability category：

- `content_generation`
- `data_fetch`
- `analysis`
- `transformation`
- `communication`
- `approval`
- `execution`
- `automation`
- `browser_action`
- `workspace_action`
- `template_action`
- `governance_action`
- `audit_action`
- `external_integration`

这些 category 主要用于：
- Registry 分类检索
- UI 展示
- 模板匹配
- Agent 选择能力时的上下文引导
- Policy 批量约束

---

## 8. 执行模式（Execution Modes）

一个 capability 可以支持多种执行模式：

- `manual`
- `assisted`
- `automated`
- `hybrid`
- `approval_required`

### 8.1 Manual
必须由人触发并完成。

### 8.2 Assisted
人触发，AI 或系统帮忙补全/加速。

### 8.3 Automated
系统可在满足条件时自动执行。

### 8.4 Hybrid
部分自动，部分人工确认或收尾。

### 8.5 Approval Required
即使能力本身自动化，也必须经审批节点确认。

Execution Mode 不是 UI 样式，而是 runtime contract 的一部分。

---

## 9. Side Effect Profile

Capability 必须明确自己的副作用，不允许“黑盒能力”。

建议副作用维度至少包括：

- `read_only`
- `local_state_write`
- `workspace_write`
- `env_state_write`
- `external_network_call`
- `external_system_write`
- `user_visible_output`
- `artifact_generation`
- `audit_sensitive`
- `policy_sensitive`

这决定：

- 能否自动执行
- 是否需要审批
- 是否允许 guest overlay 模式调用
- 是否允许某些 agent 使用
- 是否必须强审计

---

## 10. Capability 与 Node / Interface / Edge 的关系

### 10.1 Capability 与 Node
Node 可绑定多个 capability。  
Node 是世界中的主体；capability 是主体可用的动作资源。

### 10.2 Capability 与 Interface
Interface 暴露“这个节点怎么被别人用”；  
Capability 提供“这个节点底层能怎么做”。

### 10.3 Capability 与 Edge
Edge 代表意图连接。  
AI 或 runtime 会把 Edge 编译成一个或多个 capability invocations。

因此：

- Edge 是意图层
- Capability 是实现层

这两个不能混。

---

## 11. Capability 与 Plugin

### 11.1 插件不是 Capability，但插件可以提供 Capability
插件本身是载体，capability 是插件暴露出来的能力单元。

### 11.2 插件至少应声明
- 自己提供了哪些 capability
- 每个 capability 的输入输出
- 副作用
- 权限要求
- 审计要求
- 是否可被 agent 调用
- 是否能进入模板 / workflow compile

### 11.3 插件文档要求
插件不应只给代码和 UI，而必须提供完整智能体文档，至少包括：

- 功能说明
- 输入输出说明
- 失败语义
- 审计与权限要求
- 示例
- 适用边界
- 不建议使用场景

这不是附加项，而是 Capability Plane 正常工作所必需的元信息。

---

## 12. Capability 与 Agent

### 12.1 Agent 不应直接看见一堆裸函数
Agent 应通过 Capability Plane 理解：

- 哪些能力可用
- 哪些能力适合当前任务
- 哪些能力需要审批
- 哪些能力会有副作用
- 哪些能力不可在当前 env / policy 下使用

### 12.2 Agent 的职责
Agent 可以：
- 发现能力
- 选择能力
- 组合能力
- 生成调用计划
- 提交 invocation
- 观察事件与结果

Agent 不应：
- 绕过 capability plane 直接调私有 runtime
- 绕过 policy/audit
- 假装能力无副作用

### 12.3 Agent 文档 / Tool Schema
Capability Descriptor 应作为 agent tool schema 的基础来源，而不是平行维护两份定义。

---

## 13. Capability 与 Policy

Policy 必须能约束 capability invocation。  
至少应支持：

- 谁可以调用某类能力
- 谁可以在某种上下文下调用
- 哪些 capability 只能人工触发
- 哪些 capability 在某些 env 中禁用
- 哪些 capability 必须带审批
- 哪些 capability 必须高等级审计

也就是说，policy 的作用对象不仅是节点和边，也包括能力调用本身。

---

## 14. Capability 与 Audit

每一次 capability invocation 都必须是可审计的。

审计至少要记录：

- actor（user / agent / plugin / system / collab peer）
- capability_id
- provider_id
- invocation_id
- input_ref（敏感输入可脱敏引用）
- result summary
- status
- artifact refs
- policy decision refs
- correlation_id
- timestamp

能力平面是审计接入最自然的地方，因为它是执行发生的位置。

---

## 15. Capability Registry 的职责

Registry 负责：

1. 注册
2. 发现
3. 分类
4. 版本选择
5. 冲突检测
6. 文档索引
7. UI / Dock / Agent / Template 的能力候选提供

Registry 不负责：

- 直接执行业务逻辑
- 存储所有运行历史
- 替代 runtime orchestration

Registry 更像目录和解析器，而不是执行器。

---

## 16. Runtime 与 Capability Plane 的关系

Runtime 是能力平面的执行侧。

它负责：

- invocation scheduling
- dependency ordering
- retries
- human handoff
- run-state updates
- artifact emission
- event emission
- audit hook dispatch

一个好的 Runtime 必须完全理解 Capability Plane 的 contract，但不应绕过它自行发明能力语义。

---

## 17. Capability Resolution

当系统需要解决“某条边应该由哪些能力实现”时，应经过 capability resolution。

Resolution 的输入可以包括：

- Edge intent
- source/target interface
- policy constraints
- available capabilities
- user preferences
- template defaults
- env constraints
- audit requirements

Resolution 的输出可以包括：

- 一个 capability invocation plan
- 多个候选能力
- 需要人工确认的决策点
- 无法解析时的降级建议

这是未来 AI 编译边的重要基础。

---

## 18. v1 最小可用能力面

v1 不需要做成完整 capability marketplace，但必须至少支持：

1. Builtin capability registration
2. Plugin capability registration
3. Capability discovery by Dock / Internal UI
4. Capability discovery by Agent
5. Invocation path with audit
6. Policy-aware invocation
7. Template references to capabilities

如果这 7 点不成立，Capability Plane 只能算概念，不算落地。

---

## 19. 推荐的契约文件与目录

建议在仓库中维护如下内容：

- `docs/contracts/capability-plane.md`
- `docs/contracts/capability-descriptor-schema.md`
- `docs/contracts/capability-invocation-schema.md`
- `docs/contracts/plugin-manifest.md`
- `docs/contracts/agent-tool-schema.md`

代码上建议逐步形成：

- `/engine/contracts/capability`
- `/engine/runtime/capability`
- `/engine/policy/capability`
- `/plugins/*/manifest`
- `/plugins/*/capabilities`

---

## 20. 未来扩展方向

Capability Plane 后续可扩展到：

- 远程 capability providers
- 企业能力市场
- 能力推荐与自动匹配
- 能力质量评分
- 能力版本兼容策略
- 能力沙盒与隔离执行
- 行业能力包
- 计费与配额（若未来需要）

但这些都应建立在 v1 的统一声明、统一调用、统一审计之上。

---

## 21. 结语

Capability Plane 是 Integritellent 的“能力世界规则”。

它的任务不是给系统再加一层抽象，而是让：

- 插件不再是黑盒挂件
- 智能体不再是私有脚本调用器
- 模板不再是无法执行的静态图
- 审计与治理不再是事后补丁

> Capability Plane 让这个世界中的“能做什么”变得可声明、可发现、可调用、可约束、可审计。  
> 它是 Integritellent 从工具集合走向生态平台的必要基础。

# Integritellent Workflow Graph 领域模型草案

**Status**: Draft  
**Authors**: Integritellent  
**Last Updated**: 2026-03-16  
**Audience**: Core maintainers, runtime implementers, plugin authors, shell designers, agent/runtime engineers

---

## 1. 摘要

本文档定义 Integritellent 的核心 Workflow Graph 领域模型，用于统一以下能力：

- 世界状态建模
- 人类工作方法外化
- 团队协作结构表达
- 智能体与插件能力接入
- 审计与权限治理
- 快照 / 模板 / Share / 运行实例 / 回放

本模型不绑定具体 UI，也不绑定具体壳层。  
CEF/React 只是当前参考实现。  
未来不同 shell（Web / Unity / MR）都应消费同一套领域模型和协议。

---

## 2. 设计目标

本模型应满足以下要求：

1. **统一个人、团队、企业三种视角**
2. **支持人、智能体、插件、系统等多种节点**
3. **支持从经验到模板、从模板到运行、从运行到复盘**
4. **支持边的语义化，不把边退化成普通连线**
5. **支持权限、审计、治理的底层嵌入**
6. **支持插件和 agent 的统一能力接入**
7. **支持快照、导入导出、回放和版本迁移**
8. **支持不同 shell 对同一世界进行不同呈现**

---

## 3. 模型总览

Workflow Graph 的核心对象包括：

- `World`
- `Workspace`
- `Node`
- `Interface`
- `Edge`
- `Capability`
- `Policy`
- `Template`
- `Run`
- `Artifact`
- `AuditRecord`

这些对象共同构成“可视化世界 + 可执行流程 + 可治理运行”的统一模型。

---

## 4. World

### 4.1 定义
`World` 是最顶层语义容器，代表一组共享规则下的工作世界。  
在单机基础版中，`World` 可以表现为一个本地实例；在未来服务化架构中，`World` 可以表现为一个组织、租户或协作空间。

### 4.2 职责
`World` 负责承载：

- 全局配置
- 能力注册表
- 权限与治理根规则
- 全局审计策略
- 世界级模板与共享资源
- 跨 workspace 的协作与互联关系

### 4.3 非职责
`World` 不直接负责具体 UI 布局，也不等同于某个桌面窗口。

---

## 5. Workspace

### 5.1 定义
`Workspace` 是用户在某个世界中的一个工作上下文。  
它是图结构、视图状态、局部节点集合和工作场景的承载体。

### 5.2 职责
一个 Workspace 至少包含：

- 节点集合
- 边集合
- 文件夹集合
- 视图元数据（camera、selection、layout）
- 局部运行上下文
- 局部模板实例
- 局部审计引用
- 局部治理配置覆盖（若允许）

### 5.3 语义约束
- 一个 Workspace 可以为空，但系统应提供默认起点
- Workspace 是图编辑和图运行的主要空间单位
- Workspace 可以被快照、导出、分享、恢复

---

## 6. Node

### 6.1 定义
`Node` 是世界中的基本工作单元，是一等对象。  
Node 可以代表：

- 个人
- 角色
- 团队
- 部门
- 智能体
- 插件能力
- 外部系统
- 子流程
- 页面 / pane / folder / 工作块

### 6.2 核心属性（建议）
- `node_id`
- `node_type`
- `title`
- `description`
- `status`
- `visibility`
- `owner`
- `capability_refs`
- `policy_refs`
- `artifact_refs`
- `template_origin`
- `env_binding`（如适用）
- `ui_metadata`
- `runtime_metadata`

### 6.3 Node 类型建议
至少保留以下抽象类型：

- `human`
- `role`
- `team`
- `agent`
- `plugin_capability`
- `external_system`
- `workflow_block`
- `workspace_surface`
- `folder`
- `internal_surface`

注意：这些类型是领域层抽象，而不是必须一一映射到 UI 外观。

### 6.4 设计原则
- Node 必须是一等对象，而不是 tab/pane 的副产物
- Node 必须可被审计、快照、导出、分享、实例化
- Node 必须可以暴露接口与能力，而不是仅作为视觉块存在

---

## 7. Interface

### 7.1 定义
`Interface` 是节点对外暴露的抽象接口。  
它描述节点如何被其他节点、智能体、插件或系统连接与使用。

### 7.2 作用
一个接口应回答：

- 这个节点能接收什么输入
- 它会产出什么输出
- 它在哪些条件下可以被调用
- 是否需要审批/确认
- 是否支持自动执行
- 是否只暴露摘要而不暴露细节
- 是否受特定 policy 约束

### 7.3 核心属性（建议）
- `interface_id`
- `node_id`
- `name`
- `description`
- `input_schema_ref`
- `output_schema_ref`
- `visibility_scope`
- `required_capabilities`
- `policy_refs`
- `execution_mode`（manual / assisted / automated / hybrid）
- `audit_level`

### 7.4 设计原则
- Interface 是系统中“连接”的真正对象，不应只由边的文本说明代替
- Interface 应可被 AI 理解、被插件匹配、被用户阅读、被策略控制

---

## 8. Edge

### 8.1 定义
`Edge` 是两个节点/接口之间的意图连接。  
它不是单纯的视觉连线，而是系统中的语义关系与执行关系承载体。

### 8.2 Edge 的本质
一条边至少表达以下之一：

- 依赖关系
- 输入/输出关系
- 调用关系
- 协作关系
- 监督关系
- 审批关系
- 升级/回退关系
- 来源关系

### 8.3 核心属性（建议）
- `edge_id`
- `source_node_id`
- `source_interface_id`（可选）
- `target_node_id`
- `target_interface_id`（可选）
- `edge_type`
- `intent_description`
- `trigger_mode`
- `execution_mode`
- `policy_refs`
- `audit_refs`
- `fallback_strategy`
- `human_handoff_points`
- `created_by`
- `created_at`
- `last_updated_at`
- `runtime_state`

### 8.4 重要原则
- Edge 必须可解释
- Edge 必须可审计
- Edge 必须可由 AI 补全为执行结构
- Edge 必须能表达“边为什么存在”，而不仅是“边连了谁”

### 8.5 Edge 的运行语义
一条边在运行时可进一步被编译为：

- 输入映射
- 插件调用链
- agent 提示上下文
- 人机分工策略
- 权限检查
- 失败处理逻辑
- 产物落点
- 审计记录要求

---

## 9. Capability

### 9.1 定义
`Capability` 表示节点或系统可提供的实际能力来源。  
它回答“这个节点到底能做什么”。

### 9.2 可能来源
- 内建功能
- 插件
- 外部 API
- 本地工具
- 智能体技能
- 子流程
- 脚本 / 运行时工具

### 9.3 核心属性（建议）
- `capability_id`
- `provider_type`
- `provider_ref`
- `name`
- `description`
- `input_contract`
- `output_contract`
- `side_effect_profile`
- `permission_scope`
- `audit_requirements`
- `execution_constraints`

### 9.4 设计原则
- Capability 不是 UI 按钮
- Capability 必须可声明、可枚举、可治理、可审计
- 插件能力和 agent 能力都应统一映射到 Capability 模型

---

## 10. Policy

### 10.1 定义
`Policy` 定义谁可以看什么、做什么、修改什么、审批什么、审计什么。

### 10.2 适用范围
Policy 可以约束：

- 节点可见性
- 接口暴露范围
- 边的建立与执行
- agent 行为
- 插件能力调用
- 审计级别
- 数据访问范围
- env 访问方式
- host/guest overlay 行为

### 10.3 核心属性（建议）
- `policy_id`
- `scope_type`
- `scope_ref`
- `subjects`
- `actions`
- `constraints`
- `approval_rules`
- `override_rules`
- `audit_rules`

### 10.4 原则
Policy 不是高级功能，而是领域模型的基础组成部分。

---

## 11. Template

### 11.1 定义
`Template` 是一种可复用的方法结构。  
它将原本经验化的流程、块、边、接口与能力组合，沉淀为可分享、可 fork、可实例化的资产。

### 11.2 Template 的价值
Template 不是静态文档，而是：

- 可运行的方法模板
- 可修改的方法模板
- 可共享的方法模板
- 可优化的方法模板

### 11.3 核心属性（建议）
- `template_id`
- `title`
- `description`
- `version`
- `graph_snapshot`
- `parameter_schema`
- `required_capabilities`
- `default_policy_refs`
- `recommended_human_handoff_points`
- `audit_profile`
- `author`
- `lineage`

### 11.4 原则
- Template 是核心资产，不是导出时顺便附带的东西
- 模板应可被实例化为 Run，也应可被 fork 成新的模板分支

---

## 12. Run

### 12.1 定义
`Run` 表示一次工作结构的执行实例。  
它对应“某个模板/图结构被真正运行了一次”。

### 12.2 核心属性（建议）
- `run_id`
- `source_template_id`（可选）
- `workspace_id`
- `trigger`
- `status`
- `started_at`
- `ended_at`
- `participant_refs`
- `artifact_refs`
- `audit_refs`
- `failure_state`
- `handoff_log`

### 12.3 原则
- Run 是执行态，不应与模板态混淆
- 同一个模板可对应多个 Run
- Run 应当可审计、可复盘、可回放

---

## 13. Artifact

### 13.1 定义
`Artifact` 是运行过程中生成或消费的产物。

### 13.2 示例
- 文档
- 报告
- 代码
- 审批单
- 截图
- 结构化数据
- 消息
- 快照
- 导出包引用

### 13.3 核心属性（建议）
- `artifact_id`
- `artifact_type`
- `origin_run_id`
- `owner_ref`
- `storage_ref`
- `schema_ref`
- `visibility_scope`
- `audit_refs`
- `governance_class`

### 13.4 原则
Artifact 既是工作结果，也是方法优化和审计的重要依据。

---

## 14. AuditRecord

### 14.1 定义
`AuditRecord` 是系统行为的审计记录。  
它记录谁在什么上下文中，对什么对象，做了什么动作，产生了什么结果。

### 14.2 记录对象
至少包括：

- 用户动作
- agent 动作
- 插件调用
- 协作事件
- 关键状态变化
- 权限决策
- 审批与 override
- 导入导出
- 删除/恢复/GC

### 14.3 核心属性（建议）
- `audit_id`
- `actor_type`
- `actor_ref`
- `action_type`
- `target_type`
- `target_ref`
- `context_ref`
- `timestamp`
- `payload_ref`
- `result`
- `policy_ref`
- `correlation_id`

### 14.4 原则
- 审计不是附加日志，而是系统运行的一部分
- 审计必须可查询、可过滤、可关联、可回放

---

## 15. 节点、接口、边的关系

Workflow Graph 的最核心关系是：

- Node 通过 Interface 对外暴露能力
- Edge 连接 Node 或 Interface
- Capability 为 Node/Interface 提供底层实现
- Policy 约束 Node / Interface / Edge 的可见性与执行
- Run 实例化某些 Edge 的执行
- Artifact 记录执行产物
- AuditRecord 记录行为链路

用一句话概括：

> **Node 是主体，Interface 是边界，Edge 是意图，Capability 是能力，Policy 是规则，Run 是执行，Artifact 是结果，Audit 是证据。**

---

## 16. 与 UI 的关系

本模型是 UI 无关的。

不同 shell 可以对同一组对象做不同呈现：

- 2D pane / graph / folder
- 3D spatial node / edge
- 只读观察板
- 审批板
- 调试视图
- 审计视图

但 UI 不应改变：

- Node 的核心语义
- Edge 的核心语义
- Interface / Capability / Policy / Run / Audit 的语义

---

## 17. 与插件和智能体的关系

### 17.1 插件
插件不应绕过领域模型。  
插件应被建模为：

- Capability provider
- Internal surface provider
- Settings/schema provider
- Command provider
- Context menu / toolbar provider

### 17.2 智能体
智能体不应作为外部魔法存在。  
智能体应当：

- 读取世界状态
- 提交动作
- 订阅事件
- 在审计规则下运行
- 在 policy 限制下调用 capability

---

## 18. 与快照、分享和导入导出的关系

### 18.1 Snapshot
Snapshot 是世界/工作区/节点在某个时间点的静态捕获。

### 18.2 Share
Share 是统一的导入导出容器，用于传递：
- workspace
- template
- snapshot
- env metadata
- artifacts
- related settings
- lineage metadata

### 18.3 原则
- Share / Snapshot 不应定义新的领域语义，只应承载领域语义的序列化表示
- 导入导出必须围绕领域模型，而不是围绕 UI 临时结构

---

## 19. 版本化与迁移

所有领域对象及其 schema 都必须支持：

- `schema_version`
- migration strategy
- backward cutoff policy
- import/export compatibility rule

特别是：
- Template
- Snapshot
- ShareManifest
- CapabilityDescriptor
- AuditRecord
必须避免随壳层实现随意漂移。

---

## 20. 当前阶段最小闭环

基础版并不要求一次性实现完整企业网络。  
但本模型在当前阶段至少应支持以下闭环：

### 20.1 个人闭环
- 用户创建节点与边
- 用户把经验流程外化
- 用户让 AI 补全边
- 用户保存为模板
- 用户运行一次并复盘

### 20.2 团队闭环
- 用户共享模板
- 团队连接多个模板
- 团队引入权限和接口边界
- 团队查看执行与审计记录

企业级能力则在此基础上逐步叠加。

---

## 21. 未来扩展方向

本模型未来可扩展支持：

- 多组织互联
- 市场级模板生态
- 行业能力包
- 更强的 world service
- MR / spatial shell
- 远程 agent runtime
- 更强的 policy language
- 自动优化与建议系统

这些扩展不应改变领域模型的核心语义，而应在其上增长。

---

## 22. 结语

Workflow Graph 不是一个“画流程图的 UI”，而是 Integritellent 的领域核心。  
它的任务不是帮助用户把线连起来，而是帮助用户把：

- 经验
- 方法
- 能力
- 协作
- 规则
- 执行
- 审计

统一到一个可操作、可执行、可演化的世界模型中。

因此，本模型的质量将直接决定：

- Integritellent 是否真的 UI 无关
- 是否真的支持插件生态
- 是否真的支持 agent 原生能力
- 是否真的可以向个人、团队、企业三种层级统一扩展

> Workflow Graph 不是产品中的一个模块，  
> 而是 Integritellent 作为世界内核的核心表达方式。
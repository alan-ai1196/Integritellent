Integritellent 架构草案：World Kernel 与 Shell / Distro 分层

Status: Draft
Authors: Integritellent
Last Updated: 2026-03-16
Audience: Core maintainers, plugin authors, future shell/runtime implementers

1. 摘要

Integritellent 的长期目标，不是成为一个绑定在单一 UI 技术栈上的桌面应用，而是成为一个面向人类、智能体、插件与组织协作的世界内核（World Kernel），并允许不同的交互壳层（Shell）与场景发行版（Distro）在其上实现不同体验。

当前仓库以 CEF + C++20 + React 作为第一代官方参考实现。这一实现应被视为 reference shell，而不是产品本体。产品本体应当是独立于具体 UI 的：

世界模型（World Model）

动作 / 查询 / 事件协议（Action / Query / Event Contracts）

权限与治理规则（Policy / Governance）

审计模型（Audit）

模板 / 快照 / 导入导出语义（Template / Snapshot / Share）

插件与能力平面（Plugin / Capability Plane）

多方互联与协作协议（Interconnect / Collaboration）

本架构借鉴 Linux 的“内核 + 发行版 + 桌面环境”思想，但不复制其实现方式。
在 Integritellent 中：

Kernel 负责定义“这个世界是什么、如何运转”

Shell 负责定义“用户如何进入并操作这个世界”

Distro 负责定义“在某个场景下，默认启用哪些能力、模板、策略与体验”

2. 设计目标
2.1 长期目标

Integritellent 的长期架构需要满足以下要求：

UI 无关（UI-agnostic）
核心语义不得绑定到 CEF、React、Unity、Web 或任意单一交互层。

世界模型优先（World-model-first）
产品真相不应存在于某个前端组件树、某个 reducer 或某个桌面壳层中，而应存在于稳定的领域模型与协议中。

人机混合协作原生支持
系统必须同时服务于：

个人将隐性经验外化为方法模板

团队将模板拼接为协作流程

企业对流程、权限、审计和治理进行监督

智能体参与执行、编译、优化与交接

插件生态可持续演化
插件必须接入统一能力平面，而不是通过若干旁路接口临时拼接。

壳层可替换
当前 CEF 桌面壳层是官方参考实现。未来应允许：

Web shell

Unity / MR shell

企业定制 shell

轻量观察 / 审批端
在不改变核心世界语义的前提下实现不同交互体验。

2.2 当前阶段目标

当前基础版的首要目标不是同时实现全部未来能力，而是建立一套可生长、可迁移、可审计、可扩展的基础架构：

先稳定世界内核

再稳定第一代官方 shell

最后逐步抽离互联服务与多壳层支持

3. 非目标

当前阶段，本架构不追求以下目标：

不追求一次性实现完整“企业操作系统”

不追求一开始就实现多壳层并行开发

不追求过度抽象导致当前 CEF 参考实现失去开发效率

不追求“所有东西都是远端服务”，本地交互与本地执行仍然是一等能力

不追求以聊天框为中心的 agent 体验，系统的主表达仍是图、块、边、接口与动作

4. 设计哲学
4.1 从“应用”转向“世界”

Integritellent 不应被理解为“一个更强的浏览器”或“一个更好的企业流程软件”。
它更接近于一个可视化、可执行、可监督、可演化的数字工作世界。

在这个世界中：

人、团队、组织、智能体、插件、外部系统都可以成为节点

节点之间通过边建立关系、调用、依赖、审计和协作

权限、审计、治理不是外挂，而是世界规则的一部分

模板不是说明文档，而是可运行的方法结构

4.2 从“经验”转向“方法模板”

对个人而言，系统的核心价值不是替代用户做所有事，而是帮助用户把原本经验化、隐性的手动工作流转化为：

可视化

可量化

可复现

可共享

可审计

可逐步自动化

对团队与企业而言，这些模板可以进一步连接为跨角色、跨团队、跨组织的协作网络。

4.3 AI 的角色：编译器与执行器，而非唯一主角

在本系统中，AI 的职责不是作为唯一入口取代用户，而是：

帮助用户把模糊意图补全为结构

帮助用户把边和接口编译为可执行流程

帮助用户实现、优化、监控和交接流程

把必须由人处理的环节推回给人

因此，AI 应当建立在统一的世界模型、能力平面、权限规则和审计链路之上，而不是绕过它们。

5. 核心架构原则
5.1 World-model-first

世界模型先于壳层实现。任何 shell 都只能消费世界内核，不能私自重写核心语义。

5.2 UI-agnostic core

内核、协议、权限、审计、互联、模板与导入导出语义必须脱离具体 UI 栈存在。

5.3 Shells are replaceable; contracts are not

壳层可以替换，协议不能随壳层漂移。

5.4 Capability plane over ad-hoc integrations

插件、智能体、协作、审计、治理必须通过统一能力平面接入，而不是通过零散的旁路接口拼接。

5.5 Audit and policy are foundational, not optional

审计、权限与治理不是企业版附加功能，而是系统从底层就存在的规则。

5.6 Local interaction remains first-class

即使未来存在世界服务（World Service），本地交互、本地环境隔离、本地快照与本地低延迟体验仍是一等能力。

6. 分层模型

Integritellent 建议采用以下三层结构：

6.1 World Kernel

World Kernel 是产品本体。它定义：

世界对象及其语义

状态真相及状态机

动作 / 查询 / 事件协议

权限与治理约束

审计语义

插件能力契约

模板 / 快照 / Share 容器语义

协作与互联协议

存储与生命周期治理规则

World Kernel 不应依赖任何具体 UI 技术栈。

6.2 World Service（可逐步演进）

World Service 是未来的共享世界服务层，可独立于本地客户端演进。它可承担：

多端同步

协作会话

审计日志归集

权限策略执行

组织与租户边界

节点间互联

运行实例编排

插件 / 能力注册索引

远程 agent runtime

企业治理平面

当前基础版可不一次性实现完整 World Service，但所有协议与模型都应向该方向兼容。

6.3 Shell / Distro

Shell 是交互壳层，负责：

呈现世界

接收输入

进行本地交互

承载某一类体验

Distro 是基于 Kernel + Shell 的“场景打包”：

默认插件

默认模板

默认策略

默认交互

默认权限与治理配置

7. World Kernel 的职责边界

World Kernel 应至少覆盖以下子系统。

7.1 Domain Model

核心领域对象，例如：

Workspace

Node

Edge

Interface

Capability

Policy

Run

Artifact

Template

AuditEntry

7.2 Contracts

跨壳层和跨运行时共享的协议：

CommandEnvelope

QueryEnvelope

EventEnvelope

ShareManifest

SnapshotSchema

PluginManifest

CapabilityDescriptor

AuditRecordSchema

7.3 Policy / Governance

定义：

谁能看什么

谁能连什么边

谁能执行什么能力

哪些动作必须进入审计

哪些行为必须审批

哪些资源需要纳入治理

7.4 Runtime

定义与执行：

workflow run

human handoff

agent action

replay

plugin invocation

failure / retry / escalation

7.5 Storage Semantics

定义：

env / request context 绑定语义

storage governance 分类

GC 规则

snapshot / share / import-export 规则

版本迁移与兼容边界

7.6 Sync / Interconnect

定义：

协作事件协议

多端同步约束

组织间接口互联

权限穿透与隔离规则

8. Shell 的职责边界

Shell 负责“如何操作这个世界”，但不负责重新定义世界本身。

Shell 可以决定：

2D 还是 3D / MR 呈现

节点如何渲染

边如何渲染

命令入口如何呈现

如何组织 pane / folder / graph 的交互

如何组织本地浏览器实例宿主

Shell 不应决定：

节点与边的核心语义

动作协议的定义

审计字段的定义

Share / Snapshot 的核心 schema

capability 的权限语义

world state 的最终真相

9. Distro 的职责边界

Distro 是“面向场景的打包策略”，而不是新的内核。

一个 Distro 可以定义：

默认启用哪些插件

默认提供哪些模板

默认使用哪些策略

默认 newtab / workspace manager / dock 行为

默认审计配置

默认行业能力包

示例：

official-desktop

solo

enterprise

research

support-ops

Distro 可以改变默认体验，但不能改变核心语义。

10. 当前 CEF Shell 的定位

当前的 CEF + C++20 + React 实现应被定位为：

第一代官方参考桌面壳层（official reference desktop shell）

它的职责是：

提供高带宽 2D 桌面交互

承载 pane / folder / graph / command dock 等桌面体验

提供 live browser 宿主能力

提供 internal pane 机制

提供当前最完整的开发与验证环境

它不是产品本体，不应继续承担以下职责：

作为唯一世界模型真相源

重新定义动作协议

隐式定义权限规则

成为插件、agent、audit、collab 的事实中心

11. 未来 Shell 兼容原则

未来若实现其他壳层，例如：

Web Shell

Unity Shell

MR Shell

轻量观察端 / 审批端

则必须遵循以下原则：

消费同一套世界模型

消费同一套动作 / 查询 / 事件协议

使用同一套审计与权限语义

不修改 Share / Snapshot / Template 的核心 schema

仅在交互层和可视化层做差异化

这意味着新壳层可以重写输入系统与渲染系统，但不应重写产品本体。

12. 建议的仓库拆分方向

以下目录为建议方向，不要求一次性完成，但建议作为目标结构：

/engine
  /world-kernel
  /contracts
  /policy
  /audit
  /runtime
  /storage
  /sync

/shells
  /cef-shell
  /web-shell
  /unity-shell

/distros
  /official-desktop
  /solo
  /enterprise

/plugins
  /official
  /community

/templates
  /official
  /examples

/tools
  /runner
  /migration
  /devtools

/docs
  /architecture
  /philosophy
  /contracts
12.1 /engine/world-kernel

放置纯领域对象、状态机、图模型与约束逻辑。
不得依赖 CEF、React、Unity。

12.2 /engine/contracts

放置跨壳层共享协议与 schema。

12.3 /engine/policy

放置权限、治理、capability enforcement 相关规则。

12.4 /engine/runtime

放置执行编排、agent handoff、workflow run、replay 相关逻辑。

12.5 /engine/storage

放置 snapshot/share/import/export/governance/env 语义相关逻辑。

12.6 /shells/cef-shell

放置当前 CEF 参考实现。

12.7 /distros/*

放置不同场景的默认打包策略与预配置。

13. 为什么借鉴 Linux，但不复制 Linux

我们借鉴 Linux 的原因是：

明确区分“系统真相”和“交互外观”

允许多个发行版围绕同一核心语义构建

允许多个桌面环境 / 壳层消费同一个底层系统

让生态围绕稳定接口生长，而不是围绕单一 UI 生长

我们不复制 Linux 的地方在于：

Integritellent 的内核不是资源管理内核，而是世界语义内核

Shell 不只是 UI，更包含对节点、边、模板、能力、运行状态的高带宽可视化

Distro 不只是打包依赖，而是打包默认模板、插件、治理与工作世界体验

14. 演进路线图
阶段 1：基础版稳定

目标：

明确 world-model-first 原则

把 CEF shell 从产品真相中解耦

统一 contracts、policy、audit、storage 语义

稳定 pane / folder / graph / env / share / snapshot / plugin / agent 基础能力

阶段 2：服务化准备

目标：

抽离 world-service 所需协议

抽离审计归集与协作事件平面

明确组织 / 用户 / agent / plugin 的权限模型

把互联能力从单机代码结构中抽离出来

阶段 3：多壳层实验

目标：

在不改变核心语义的前提下

尝试 Web shell 或 Unity/MR shell 的最小可行验证

验证 shell truly replaceable 的原则

阶段 4：生态化与发行版

目标：

形成模板生态

形成插件生态

形成面向个人 / 小团队 / 企业的不同 distros

形成跨组织互联能力

15. 当前仓库的实施建议

基于当前仓库状况，短期内建议优先执行以下事项：

明确 vnext graph 是唯一真相源

统一 command / query / event envelope

将 plugin / agent / collab / audit / storage 收口到统一 capability plane

将 App.tsx 从系统协调层降级为 shell 组合层

将 ipc_router.cc 从巨型中心路由拆分为 capability-oriented handlers

逐步抽离 world-kernel / contracts / policy / storage 等模块边界

在 docs 中明确 current CEF shell 是 reference shell，而不是系统本体

16. 决策原则

当未来出现新需求时，应优先用以下问题评估：

这是 world kernel 的语义，还是 shell 的交互？

这是 contract 的扩展，还是某个 UI 的临时事件？

这是 capability plane 的能力，还是旁路 integration？

这是 distro 的默认体验，还是核心产品规则？

这个改动是否会让 CEF shell 重新绑死核心语义？

只有在这些问题被回答清楚后，才应开始实现。

17. 结论

Integritellent 的长期竞争力，不在于它今天用了 CEF，还是明天用了 Unity；
也不在于它是否内置了更多插件、更多 agent、更多功能按钮。
它真正的长期价值在于：

是否建立了稳定的世界内核

是否形成了可替换壳层与发行版架构

是否让个人、团队、企业、智能体、插件都能围绕同一套世界语义协作

是否让这套系统随着智能体能力进步而被动升维

因此，当前架构工作的首要目标不是继续堆叠壳层能力，而是确保：

CEF 是当前最好用的官方参考实现，但不是产品本体；
产品本体必须是 UI 无关、世界模型优先、能力平面统一、可审计可治理的 Integritellent World Kernel。
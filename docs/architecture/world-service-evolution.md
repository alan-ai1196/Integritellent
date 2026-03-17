# Integritellent World Service 演进草案

**Status**: Draft  
**Authors**: Integritellent  
**Last Updated**: 2026-03-16  
**Audience**: Core maintainers, architecture contributors, runtime/service implementers

---

## 1. 摘要

Integritellent 当前以本地 CEF + C++20 + React 客户端作为第一代参考实现。  
这对于基础版世界模型、桌面交互、live browser 宿主、本地 env 隔离和模板体验非常重要。

但随着产品演进，单客户端形态会逐渐暴露几个天然限制：

- 多人协作不够稳定
- 审计难以统一归集
- 权限与治理难以组织级执行
- 插件与能力难以形成全局索引
- 组织间互联难以成立
- 不同 shell 难以共享同一世界状态
- 智能体编排难以脱离单机实现

因此，Integritellent 需要一条明确的演进路线：  
从“本地世界 + 本地壳层”逐步发展为“**共享世界内核 + 可替换壳层 + 世界服务（World Service）**”的体系。

本文档定义该演进方向。

---

## 2. 为什么需要 World Service

World Service 不是“把所有东西搬到后端”，而是把那些**天然需要共享、一致、审计、治理和互联**的部分，从单机壳层中抽离出来。

### 2.1 本地优先的优势
当前本地客户端有天然优势：

- 低延迟交互
- 本地浏览器实例
- 本地 env / RequestContext
- 本地 quick resume
- 本地图形交互
- 本地插件工具体验

这些能力仍然重要，不应被粗暴服务化。

### 2.2 单机模式的局限
但以下能力天然更适合由共享服务承担：

- 多人协作状态同步
- 审计日志归集
- 组织级权限与策略
- 模板 / 插件 / capability 全局索引
- 运行实例编排
- 组织间接口互联
- 共享世界状态
- 多壳层消费同一世界

这就是 World Service 的必要性。

---

## 3. World Service 的定位

World Service 是 Integritellent 中的**共享世界平面（Shared World Plane）**。

它不是简单“后端 API”，而是一个承载以下职责的服务层：

- 世界状态共享
- 事件归集与广播
- 审计归集
- 权限决策
- 组织边界
- 协作会话
- 模板/能力/插件索引
- 工作流运行协调
- 跨组织互联

World Service 不应替代本地 shell，而应成为各 shell 共享的世界后端。

---

## 4. 设计目标

World Service 需要满足以下目标：

1. **与 UI 壳层解耦**
2. **与世界模型强绑定**
3. **与审计/权限/治理天然集成**
4. **支持多客户端消费**
5. **支持组织级和跨组织级互联**
6. **支持人、agent、plugin 在统一协议下操作**
7. **尽量不牺牲本地交互体验**
8. **允许从单机模式渐进演化，而非一次性重写**

---

## 5. 非目标

当前阶段，World Service 不追求：

1. 一次性替代本地运行时
2. 所有插件都必须远程执行
3. 所有数据都必须中心化
4. 一开始就成为完整 SaaS 平台
5. 一开始就覆盖所有企业部署模式

它的第一使命是：**提供共享世界能力，而不是把本地客户端变成纯薄壳。**

---

## 6. 建议的系统分层

### 6.1 World Kernel
仍然是产品本体，定义核心语义、协议和模型。

### 6.2 World Service
承载共享状态、审计、策略、协作、索引、互联和运行协调。

### 6.3 Local Runtime
客户端本地运行层，承载：
- 本地 env
- 本地 browser host
- 本地缓存 / quick resume
- 本地渲染与输入
- 本地低延迟执行

### 6.4 Shells
不同交互壳层：
- CEF desktop shell
- Web shell
- Unity/MR shell
- 未来更多观察/审批/嵌入式 shell

---

## 7. World Service 应承担的职责

### 7.1 Shared World State
管理：
- workspace 元数据
- graph 共享状态
- selection / presence（若需要）
- 共享模板引用
- 共享策略引用

注意：某些视图状态仍可保留本地。

### 7.2 Event Plane
提供统一事件总线：

- user action event
- agent action event
- plugin invocation event
- collab event
- runtime status event
- audit-triggered event
- governance event

这将成为多客户端、多 agent、多组织互联的基础。

### 7.3 Audit Plane
统一记录与归集：

- agent actions
- user actions（可配置）
- collab events（可配置）
- policy decisions
- capability invocations
- import/export
- override / approval / denial

### 7.4 Policy Plane
执行组织级策略：

- 可见性
- 调用权限
- env 访问策略
- host/guest overlay 规则
- plugin capability 限制
- 自动执行门槛
- 审批要求

### 7.5 Registry Plane
统一索引：

- templates
- plugins
- capabilities
- interfaces
- shared nodes
- organization-level connection points

### 7.6 Run Orchestration
在未来承担：

- workflow scheduling
- distributed run coordination
- human handoff routing
- retry / timeout / escalation
- long-running task supervision

### 7.7 Interconnect Plane
支持：

- 团队间接口互联
- 组织间接口互联
- 节点暴露与消费
- 权限边界与审计边界控制

---

## 8. 本地 Runtime 继续承担的职责

即使引入 World Service，本地 runtime 仍保留强职责：

### 8.1 Local Env / RequestContext
- 本地浏览器环境隔离
- 本地 cookie/localStorage/cache/SW 语义
- 本地 session 生命周期

### 8.2 Local Browser Host
- CEF browser 实例管理
- pane 到 browser 实例映射
- 最小化/关闭/恢复的本地生命周期

### 8.3 Local Interaction
- camera / graph / pane / folder 操作
- command dock
- 输入与焦点管理
- 本地快捷操作

### 8.4 Local Caching / Quick Resume
- snapshot capture
- offline preview
- local artifacts
- 本地暂存和恢复

### 8.5 Local Plugins（若允许）
- 某些插件可以保持本地执行
- 但必须服从统一 capability plane

---

## 9. 单机到服务化的演进原则

### 原则 1：协议先行
在引入 World Service 前，必须先稳定：

- command / query / event envelope
- capability descriptors
- audit schema
- template/share/snapshot schema

否则未来服务化会变成重做。

### 原则 2：共享语义先于共享数据库
先统一语义，再决定哪些状态放服务端。

### 原则 3：本地交互不退化
引入服务层不能让图操作、pane 交互、command dock 变迟钝。

### 原则 4：服务化从审计、协作、索引开始
最先适合服务化的通常不是所有状态，而是：
- audit
- collab
- registry
- policy
- interconnect

### 原则 5：不要让 CEF shell 成为事实服务端
当前客户端里若存在“服务职责”，应逐步抽离，而不是继续扩大。

---

## 10. 建议的演进阶段

### Phase 0：单机世界稳定
目标：
- 明确 world-model-first
- 稳定 command/query/event contracts
- 稳定 capability plane
- 稳定 snapshot/share/audit/governance schema

这是服务化前提。

---

### Phase 1：服务接口预留
目标：
- 定义 world service 所需 API / event protocol
- 不一定上线完整服务，但先让本地实现也通过同一接口消费
- 形成“服务化兼容的单机模式”

重点：
- audit ingestion API
- event stream API
- registry query API
- policy decision API（可先本地实现）

---

### Phase 2：先抽 Audit + Registry + Collaboration
目标：
- 审计归集上服务
- 模板/插件/capability 索引上服务
- 协作会话与共享事件上服务

这三个最适合先抽，因为：
- 不会立即破坏本地低延迟交互
- 却能明显提升组织级能力

---

### Phase 3：引入 Policy / Interconnect
目标：
- 组织级策略决策
- host/guest / team-to-team / org-to-org 的权限边界
- 对外暴露抽象接口与互联入口

这一步标志产品开始从单机工具走向网络化协作系统。

---

### Phase 4：引入 Run Orchestration
目标：
- 长流程调度
- agent execution coordination
- distributed run state
- escalations / retries / monitoring

这一步之后，World Service 才真正成为“工作世界协调器”。

---

### Phase 5：多 Shell 成熟
目标：
- CEF shell 稳定
- Web shell 作为轻量协作/观察端
- Unity/MR shell 作为空间化交互实验端

前提：World Service 和 World Kernel 协议足够稳定。

---

## 11. 数据责任划分建议

### 11.1 推荐保留本地的数据
- 本地 browser session 细节
- 本地 env 具体缓存
- 本地 quick resume 重数据
- 本地交互视图临时态
- 本地低延迟 UI 状态

### 11.2 推荐优先共享的数据
- workspace 元数据
- node / edge 基础语义
- interface / capability refs
- audit records
- policy refs
- template metadata
- capability registry metadata
- collab state
- interconnect metadata

### 11.3 可渐进共享的数据
- run 状态
- artifacts 索引
- 部分 share metadata
- plugin metadata
- approval state

---

## 12. 多租户与组织边界

World Service 一旦承担企业场景，就必须支持边界：

- personal scope
- team scope
- org scope
- external scope

至少需要明确：

- 哪些世界是私有的
- 哪些模板可共享
- 哪些 capability 可组织级注册
- 哪些接口可向外暴露
- 哪些审计只能组织内可见
- 哪些 host env 权限不能跨边界

这部分不必在 v1 全做完，但协议和模型不能阻塞它。

---

## 13. 与 Shell 的关系

Shell 消费 World Service 时，应保持以下原则：

1. Shell 只消费协议，不消费服务端私有内部模型
2. Shell 不重写世界语义
3. Shell 可拥有自己的视图元数据，但不能篡改共享真相
4. Shell 允许做本地 optimistic UI，但最终应与共享世界对齐
5. Shell 可以离线，但恢复后应可 reconcile

---

## 14. 与插件生态的关系

World Service 未来可为插件生态提供：

- plugin registry
- capability registry
- plugin policy checks
- plugin trust metadata
- plugin distribution metadata
- plugin lineage / dependency metadata

但插件实际执行不必全部服务化。  
插件执行位置可以是：

- local
- remote
- hybrid

关键不在执行位置，而在于：
- 契约一致
- 治理一致
- 审计一致

---

## 15. 与 Agent 的关系

World Service 未来将显著提升 agent 生态：

### 15.1 统一上下文来源
agent 不再只依赖本地状态，而可基于共享世界运行。

### 15.2 统一事件流
agent 可订阅统一事件，而不是依赖某个壳层私有状态。

### 15.3 统一审计
agent 行为天然进入服务级审计归集。

### 15.4 统一能力发现
agent 可通过 registry 发现能力、模板和接口。

### 15.5 统一协作
多个 agent、人类节点和插件节点可以在同一共享世界中交互。

---

## 16. 对当前仓库的落地建议

基于当前代码基础，建议短期先做这些“服务化准备动作”：

1. 稳定 world-model-first 边界
2. 稳定统一 envelope
3. 明确 capability plane
4. 明确 audit schema
5. 明确 share/template/snapshot schema
6. 将协作、审计、索引逻辑从 UI 特化代码中抽离
7. 避免继续把新能力直接堆到 CEF shell 中

这些动作并不等于立刻上线 World Service，但会使未来演进成本大幅下降。

---

## 17. 风险与误区

### 17.1 过早重后端
如果过早把所有东西搬到服务端，会损伤基础版交互体验。

### 17.2 协议未稳就服务化
会导致服务和壳层一起混乱演进，后面更难改。

### 17.3 把服务层做成传统 CRUD 后端
World Service 更接近事件/状态/策略/能力共享平面，而不是普通业务后台。

### 17.4 忽视本地 runtime 的价值
本地 env、浏览器实例、本地交互和 quick resume 永远很重要。

### 17.5 把 CEF 壳层继续当本体
这是最危险的长期陷阱。

---

## 18. 长期图景

World Service 成熟后，Integritellent 的整体形态将更像：

- World Kernel：定义世界规则
- World Service：共享世界状态与治理
- Shells：多种进入世界的方式
- Distros：面向不同场景的默认组合
- Plugins：扩展能力平面
- Agents：编译和执行意图
- Templates：沉淀方法与结构
- Audit/Policy：保证世界可监督、可治理

这时，产品将不再只是一个桌面应用，而是一个真正的**共享数字工作世界基础设施**。

---

## 19. 结语

World Service 不是为了“后端化而后端化”，而是为了让 Integritellent 从单机交互工具成长为可共享、可治理、可互联、可多壳层消费的世界系统。

它的意义在于：

- 让世界状态脱离单一壳层
- 让协作、审计和权限有真正的共享平面
- 让插件、agent、模板和组织接口开始形成网络
- 让未来 Web / Unity / MR shell 成为自然延伸，而不是重写产品

> 本地交互是 Integritellent 的当前优势，  
> World Service 是 Integritellent 的长期基础设施方向。  
> 二者不是替代关系，而是共同构成同一个世界。
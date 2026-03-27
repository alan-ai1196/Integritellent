# Integritellent Plugin Runtime 与 Manifest 草案

**Status**: Draft  
**Authors**: Integritellent  
**Last Updated**: 2026-03-16  
**Audience**: Core maintainers, plugin authors, capability/runtime implementers, security/governance contributors

---

## 1. 摘要

Integritellent 的插件系统不是“给 UI 增加几个页面”的附加机制，而是扩展世界能力、模板生态、agent 工具面和协作结构的重要基础设施。

一个成熟的插件系统必须回答：

- 插件能提供什么
- 插件如何声明自己
- 插件如何被加载
- 插件如何进入 Capability Plane
- 插件如何被审计、治理和限制
- 插件如何被用户和 AI 正确使用
- 插件如何在不同 shell 中保持一致语义

本文档定义：

- 插件运行时（Plugin Runtime）的职责边界
- 插件 Manifest 的字段与规则
- 插件如何提供 commands / panes / settings / context actions / capabilities
- 插件的权限与审计要求
- 插件与 agent、template、share、governance 的关系

---

## 2. 设计目标

插件系统需要满足以下目标：

1. **能力扩展**
   - 插件必须能提供真正的能力，而不仅是 UI 页面。

2. **统一声明**
   - 插件必须通过稳定的 manifest 描述自己，供 shell、runtime、agent、registry 使用。

3. **统一接入 Capability Plane**
   - 插件能力应通过 Capability Descriptor 进入系统，而不是走私有旁路。

4. **统一权限与审计**
   - 插件行为必须能被 policy 限制、被 audit 记录、被 storage governance 纳管。

5. **多壳层一致性**
   - 插件不应绑定某一个 UI 栈才可被理解。

6. **面向生态**
   - 插件必须为未来模板生态、agent 工具面、企业治理提供稳定基础。

---

## 3. 非目标

当前阶段，插件系统不负责：

1. 完整市场/商店/计费平台
2. 完整远程沙盒执行
3. 所有插件都支持所有 shell
4. 所有插件都必须能远程执行
5. 一次性解决第三方安全问题的全部复杂性

v1 重点在于：**稳定 manifest、统一 runtime、能力接入、权限与审计。**

---

## 4. 插件是什么

插件是一个可安装、可发现、可声明、可治理的扩展单元。  
插件可以提供以下一种或多种内容：

- Command
- Pane / Route
- Settings schema
- Toolbar / Context menu action
- Capability
- Template bundle
- Documentation bundle
- Agent-facing tool descriptions

插件本身不是 capability，但插件可以提供一个或多个 capability。

---

## 5. 插件运行时（Plugin Runtime）的职责

Plugin Runtime 至少负责：

1. 发现与加载插件
2. 校验 manifest
3. 将 raw manifest 规范化成 commands / context actions / settings / capabilities 的正式 descriptors
4. 注册插件声明的命令、页面、设置与能力
5. 将插件能力接入 Capability Plane
6. 处理插件生命周期
7. 执行 plugin policy checks
8. 把插件调用纳入 Audit
9. 把插件产生的数据纳入 Storage Governance

Plugin Runtime 不应负责：
- 自行重定义世界模型
- 绕过统一 contract 直接篡改核心状态
- 自己发明一套与主系统冲突的动作语义

---

## 6. 插件 Manifest 的基本原则

Manifest 是插件的正式契约，不是附带元数据。

Manifest 必须做到：

- 人类可读
- 机器可解析
- 版本化
- 可审计
- 可用于 registry
- 可用于 agent 工具发现
- 可用于治理与风险评估

Manifest 应是插件 runtime 加载的第一入口。

---

## 7. Manifest 建议顶层结构

建议 manifest 至少包含以下顶层字段：

- `manifest_version`
- `plugin_id`
- `name`
- `version`
- `display_name`
- `description`
- `author`
- `license`
- `homepage`
- `repository`
- `entrypoints`
- `commands`
- `panes`
- `settings`
- `capabilities`
- `context_actions`
- `permissions`
- `audit_profile`
- `storage_profile`
- `documentation`
- `compatibility`
- `dependencies`
- `deprecation`

---

## 8. 核心字段定义

### 8.1 `plugin_id`
必须稳定、全局唯一，建议使用 reverse-DNS 风格，例如：

- `com.integritellent.official.search`
- `org.example.crm-sync`

约束：
- 小写
- 推荐 `[a-z0-9.-]`

### 8.2 `manifest_version`
Manifest schema 版本，而不是插件本身版本。

### 8.3 `version`
插件自身版本。

### 8.4 `entrypoints`
定义插件在 runtime 中的入口，例如：

- command provider
- pane provider
- settings provider
- capability provider
- runtime hook provider

### 8.5 `compatibility`
用于声明：
- 最低内核版本
- 兼容的 shell
- 兼容的 capability plane version
- 兼容的 settings schema version

---

## 9. Commands

插件可注册一个或多个 command，进入 Command Dock 或其它 command surfaces。

每个 command 至少应声明：

- `command_id`
- `title`
- `description`
- `category`
- `args_schema_ref`
- `result_schema_ref`
- `run_mode`
- `required_permissions`
- `audit_level`
- `visibility`

命令不应只是 UI 名字。  
它应当能被：

- Dock 调用
- Template 引用
- Agent 识别
- Audit 记录
- Policy 检查

在 runtime 中，command 会规范化成正式 `CommandDescriptor`，
再投影成 `PolicySubjectDescriptor(subject_kind=command)`。

---

## 10. Panes

插件可注册 `plugin://` 路由页面。

每个 pane 至少应声明：

- `route`
- `title`
- `description`
- `ui_surface_type`
- `required_permissions`
- `state_model_ref`
- `capability_refs`
- `supports_minimize`
- `supports_snapshot`
- `audit_visibility`

重要原则：
- 插件 pane 是系统中的 pane，而不是 iframe 挂件
- 插件 pane 应当服从统一 pane shell 行为
- 插件 pane 可消费世界状态，但不得重新定义世界语义

---

## 11. Settings Schema

插件可注册 settings schema，写入 plugin domain。

每个 settings 声明至少包括：

- `schema_id`
- `schema_version`
- `fields`
- `defaults`
- `migration_rules`
- `scope_support`（app/workspace/env/pane/plugin）
- `sensitive_fields`
- `ui_hints`

设置不能只是“随便存一段 JSON”，而必须：
- 可迁移
- 可审计（至少元信息）
- 可纳入导入导出
- 可纳入治理

---

## 12. Context Actions / Toolbar Actions

插件可注册上下文动作，例如：

- pane 右键菜单项
- node 菜单项
- edge 菜单项
- toolbar actions

每个动作至少应声明：

- `action_id`
- `surface`
- `title`
- `when`
- `required_context`
- `command_ref` 或 `capability_ref`
- `required_permissions`
- `audit_level`

这些动作本质上仍应映射回 Command / Capability，而不是独立成为另一套私有执行路径。

在 runtime 中，context action 会规范化成正式 `ContextActionDescriptor`，
再投影成 `PolicySubjectDescriptor(subject_kind=context_action)`。

当 runtime 通过 `builtin.plugin.registry.query` 暴露插件发现结果时，
返回给 UI 的 plugin row 必须已经过策略过滤，
而不是原始 manifest 的未经裁剪投影。
该查询结果可以附带 `policy_summary`，用于描述：

- `commands.visible_count` / `commands.hidden_count`
- `context_actions.visible_count` / `context_actions.hidden_count`
- `capabilities.visible_count` / `capabilities.hidden_count`
- `settings_read` 的 `PolicyDecision` 摘要

---

## 13. Capabilities

插件可以提供一个或多个 Capability。

每个 capability 至少应声明：

- `capability_id`
- `display_name`
- `description`
- `provider_kind`
- `provider_id`
- `input_schema_ref`
- `output_schema_ref`
- `required_permissions`
- `audit_level`
- `capability_refs`
- `storage_profile`
- `side_effect_profile`
- `execution_modes`
- `documentation_ref`
- `agent_tool_hints`

插件 capability 进入系统后，应统一进入 Capability Registry，而不是隐藏在插件内部。

Capability 本体继续使用 `CapabilityDescriptor`，
它与 command / context action / settings 这些非-capability surface 分层存在。

---

## 14. Documentation Bundle

插件必须提供完整文档，而不只是 README。

至少应提供：

- 插件概述
- capability 说明
- 输入输出说明
- 权限要求
- 审计要求
- 风险说明
- 失败语义
- 示例
- 适用场景
- 不适用场景
- agent 使用说明

这份文档不仅给人看，也给 agent / runtime / registry 作为元信息来源。

这是 Integritellent 插件生态的硬约束，而不是附加项。

---

## 15. Permissions

Manifest 必须声明插件需要的权限。

建议权限至少分类为：

- `read_world_state`
- `read_workspace_state`
- `read_artifacts`
- `read_env_metadata`
- `invoke_capability`
- `create_nodes_or_edges`
- `modify_workspace`
- `write_artifacts`
- `network_access`
- `external_system_access`
- `audit_sensitive_access`
- `governance_sensitive_access`

权限必须：

- 可检查
- 可拒绝
- 可提示
- 可审计

不能只作为文档注释存在。

---

## 16. Audit Profile

插件必须声明审计需求。

至少应说明：

- 哪些动作必须记录
- 是否需要高等级审计
- 哪些输入输出应脱敏
- 哪些能力调用必须产生 audit trail
- 是否支持 replay-friendly trace

这样系统才能在插件运行前就知道如何治理它。

---

## 17. Storage Profile

插件写入的任何存储都必须进入 Storage Governance。

Manifest 应至少声明：

- 预期使用哪些存储类别
- 预期数据体量级别
- 是否产生离线资产
- 是否产生缓存
- 是否产生可恢复状态
- 是否允许被 GC

Storage Profile 至少要能映射到系统分类，例如：

- `plugin_storage`
- `temp_cache`
- `artifact_generation`
- `audit_logs`

对于非-capability surface，storage 约束同样会在 normalized descriptor 中保留，
供 `PolicySubjectDescriptor` 与 `PolicyDecision` 使用。

---

## 18. 兼容性与依赖

插件必须声明兼容性：

- 最低 world-kernel version
- 最低 contract version
- 最低 capability-plane version
- 兼容的 shells
- 可选依赖的 capabilities 或 plugins

插件还应声明依赖：

- `required_plugins`
- `optional_plugins`
- `required_capabilities`
- `required_templates`（如适用）

---

## 19. 插件运行时生命周期

建议至少支持以下生命周期钩子：

- `discover`
- `validate`
- `register`
- `activate`
- `deactivate`
- `upgrade`
- `uninstall`

### 19.1 discover
发现插件并读取 manifest。

### 19.2 validate
校验 schema、权限、兼容性、依赖。

### 19.3 register
将 commands / panes / settings / capabilities / actions 注册进系统。

### 19.4 activate
进入可用状态。

### 19.5 deactivate
临时停用，但不一定卸载。

### 19.6 upgrade
升级时运行 manifest/settings migration。

### 19.7 uninstall
卸载插件，并清理其挂接项、存储、引用和 registry 项。

---

## 20. 插件与 Shell 的关系

插件不应绑定单一 shell 的私有能力。

更合理的分层是：

- 插件声明世界能力与 surfaces
- 不同 shell 根据支持情况渲染这些 surfaces
- 某些 shell-specific UI hint 可以作为附加信息，但不能成为插件本体

例如：
- `plugin://route` 是核心路由
- CEF shell 可把它渲染成 pane
- Unity shell 可把它映射成某种空间 surface
- Web shell 可把它映射成网页子面板

---

## 21. 插件与 Agent 的关系

插件如果希望被 agent 使用，manifest 必须明确给出：

- agent-friendly capability descriptors
- 输入输出 schema
- 风险说明
- 副作用说明
- 示例用法
- 审计要求

这使得插件能成为 agent 的正式工具，而不是一组隐式可调用函数。

---

## 22. 插件与 Template 的关系

模板可引用插件提供的：

- commands
- capabilities
- panes
- settings profiles
- actions

但模板不应直接依赖插件内部私有实现细节。  
模板应只依赖 manifest 暴露的稳定契约。

---

## 23. 插件与 Share

在 Share 导出/导入中，插件至少会涉及：

- 插件引用元数据
- 插件 settings
- capability 依赖引用
- 模板依赖插件的说明
- 缺失插件时的降级提示

Share 不应盲目打包插件二进制本体，除非未来单独定义受控机制。  
v1 更推荐导出“依赖声明”，导入时做解析与提示。

---

## 24. v1 最小可用插件系统

v1 至少必须做到：

1. Manifest 可解析
2. Commands 可注册并进入 Dock
3. `plugin://` pane 可打开
4. Settings schema 可加载
5. Context actions 可进入菜单
6. Capabilities 可进入 Capability Registry
7. 插件调用可进入 Audit
8. 插件数据可进入 Storage Governance

如果缺失其中多项，就还不能称为“插件系统”，只能称为“扩展入口”。

---

## 25. Manifest 示例（简化示意）

```json
{
  "manifest_version": "1.0",
  "plugin_id": "com.integritellent.official.search",
  "name": "official-search",
  "version": "0.1.0",
  "display_name": "Official Search Tools",
  "description": "Provides search-related commands, panes, and capabilities.",
  "entrypoints": {
    "commands": true,
    "panes": true,
    "settings": true,
    "capabilities": true
  },
  "commands": [
    {
      "command_id": "search.open",
      "title": "Open Search Tool",
      "description": "Open the search pane."
    }
  ],
  "panes": [
    {
      "route": "plugin://com.integritellent.official.search/main",
      "title": "Search"
    }
  ],
  "capabilities": [
    {
      "capability_id": "search.query",
      "name": "Search Query",
      "description": "Perform a structured search invocation.",
      "input_schema_ref": "schemas/search-query-input.json",
      "output_schema_ref": "schemas/search-query-output.json",
      "side_effect_profile": ["external_network_call"],
      "execution_modes": ["assisted", "automated"]
    }
  ],
  "permissions": [
    "read_world_state",
    "network_access"
  ],
  "audit_profile": {
    "required": true
  },
  "documentation": {
    "overview": "docs/overview.md",
    "agent_usage": "docs/agent-usage.md"
  },
  "compatibility": {
    "min_world_kernel_version": "1.0",
    "supported_shells": ["cef-shell"]
  }
}
26. 推荐目录结构

建议插件目录至少包含：

plugins/<plugin-id>/
  manifest.json
  README.md
  docs/
  schemas/
  ui/
  runtime/
  settings/
  examples/

其中：

manifest.json：正式契约

docs/：文档与 agent 使用说明

schemas/：输入输出 schema

ui/：pane 等 UI surface

runtime/：能力实现

settings/：设置 schema 与迁移

examples/：示例与模板引用

27. 安全与治理要求

插件是生态力量，也是系统风险面。
因此必须坚持：

插件默认不可信任一切

权限必须显式声明

能力必须显式声明

审计要求必须显式声明

数据写入必须纳管

Manifest 不合法的插件不得加载

文档不完整的插件不得进入正式 capability plane

28. 未来扩展方向

未来插件系统可以继续扩展：

远程插件执行

插件签名与信任模型

插件市场

插件质量评分

插件能力测试套件

插件模板包

组织级插件治理策略

但这些都建立在 v1 的 manifest + runtime + capability integration 基础之上。

29. 结语

Integritellent 的插件系统不应只是“给 UI 增加功能”，而应成为：

能力平面的扩展机制

agent 工具面的扩展机制

模板生态的扩展机制

组织工作世界的扩展机制

这要求插件从第一天起就具备：

可声明

可治理

可审计

可发现

可组合

插件不是外挂，
它是 Integritellent 世界能力的一部分。
Manifest 不是附带文件，
它是插件作为系统公民的身份证。

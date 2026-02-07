# ActionLog JSONL 格式（MVP v0）

日志文件：`%APPDATA%/Integritellent/logs/actions.jsonl`（UTF-8，JSON Lines，每行一个 JSON 对象，兼容旧路径 `%APPDATA%/AgenticWorkspace/`）。

## 字段（固定）

- `ts`：ISO-8601 时间戳（UTC）
- `level`：`info|warn|error|audit`
- `kind`：事件类型（例如：`snapshot`、`wait_start`、`wait_ok`、`wait_timeout`、`action_attempt`、`action_denied`、`action_success`、`run_start`、`run_success`、`run_fail`）
- `run_id`：一次运行的唯一 ID（string）
- `origin`：当前页面 origin（可为空）
- `url`：当前页面 URL（可为空）
- `adapter_id`：保留兼容字段（可为空）
- `state_id`：状态机 state（可为空）
- `step`：步骤序号（number，可为空）
- `payload`：结构化数据（object，可为空）

## 示例

```json
{"ts":"2026-01-01T00:00:00.000Z","level":"info","kind":"run_start","run_id":"run_...","origin":"https://example.com","url":"https://example.com/","adapter_id":"","state_id":"","step":0,"payload":{"source":"runner"}}
```

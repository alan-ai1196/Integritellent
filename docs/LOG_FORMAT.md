# ActionLog JSONL 格式（MVP v0）

日志文件：`%APPDATA%/Integritellent/logs/actions.jsonl`（UTF-8，JSON Lines，每行一个 JSON 对象，兼容旧路径 `%APPDATA%/AgenticWorkspace/`）。

## 字段（固定）

- `ts`：ISO-8601 时间戳（UTC）
- `level`：`info|warn|error|audit`
- `kind`：事件类型（例如：`adapter_run_start`、`snapshot`、`wait_start`、`wait_ok`、`wait_timeout`、`action_attempt`、`action_denied`、`action_success`、`rebuild_candidates_ranked`、`rebuild_enter`、`rebuild_apply`、`transition_retry`）
- `run_id`：一次运行的唯一 ID（string）
- `origin`：当前页面 origin（可为空）
- `url`：当前页面 URL（可为空）
- `adapter_id`：相关 adapter（可为空）
- `state_id`：状态机 state（可为空）
- `step`：步骤序号（number，可为空）
- `payload`：结构化数据（object，可为空）

## 示例

```json
{"ts":"2026-01-01T00:00:00.000Z","level":"info","kind":"adapter_run_start","run_id":"run_...","origin":"http://localhost:5174","url":"http://localhost:5174/","adapter_id":"demo-site","state_id":"start","step":0,"payload":{"start_url":"http://localhost:5174/"}} 
```

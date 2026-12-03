# AgentLens 数据库设计

- 引擎：SQLite 3（WAL 模式，连接池默认 4）。
- 数据库文件：`%APPDATA%\AgentLens\agentlens.db`（便携模式见 AppPaths）。
- 迁移：`Migrations::run()` 在启动时按版本顺序逐步执行，`targetVersion = 12`；每步在独立事务中完成并写入 `PRAGMA user_version`。已发布的迁移步骤只追加、不修改。
- 时间戳：ISO-8601 UTC 字符串（`created_at` 等）。

## 1. 迁移历史（v1–v12）

源码：`backend/src/storage/Migrations.cpp`（`kSchemaV1`…`kSchemaV12`、`kSteps`、`runTo()`）。

| 版本 | 关键变更 |
|------|----------|
| v1 | 初始 schema：项目/服务商/模型/Key、requests/responses 及版本、traces/spans/events、工具调用、Prompt/模板、Mock、实验/测试、规则/通知/审计等基础表；requests 已含 `session_id`、`agent_source`、`task_id` 列 |
| v2 | `audit_logs.result`（默认 `success`）+ `idx_audit_created/action/actor` 索引，支持按结果筛选审计 |
| v3 | `tool_call_results.request_id` + `idx_toolresults_call`、`idx_toolresults_request` 索引，工具结果与请求关联 |
| v4 | `request_fts` FTS5 虚表（`body_text, path, model`，external content 指向 `requests`）及 `requests_ai/ad/au` 触发器；若编译的 SQLite 无 FTS5，迁移跳过该步并记录警告，搜索 API 回退 LIKE |
| v5 | `export_jobs` 持久化导出任务（状态、格式、filters/options、文件、进度、错误）+ 创建时间/状态索引 |
| v6 | `interception_events` 待拦截快照（`request_id/status/decision/reason/payload_json/queued_at`）+ 状态、请求索引；**拦截队列并非纯内存不落库**，待决策事件有持久化视图，可跨重启查看 |
| v7 | `budget_rules`（scope/metric/threshold/period/cooldown）+ `budget_alert_state`（按 `rule_id,window_key` 去重告警） |
| v8 | `provider_health`、`failover_log`、`schedules`、`schedule_runs`；`providers` 增加 `failover_group`、`priority`（ALTER 前检查列是否存在）；含健康、故障切换与定时回放/压测索引 |
| v9 | `otel_export_queue`（OTLP/HTTP JSON 导出队列：`event_json/status/attempts/next_attempt_at/last_error`）+ 就绪、请求索引 |
| v10 | `masking_rules`（`kind/pattern/replacement/enabled/scope/priority`）+ 启用/优先级索引 |
| v11 | `session_rules`（`kind/config_json/priority/enabled`）；requests 上 `session_id`、`agent_source`、`task_id` 的索引（`idx_requests_session/agent_source/task`，其中 session/task 索引在 v1 已存在，v11 以 `IF NOT EXISTS` 重复声明） |
| v12 | 上下文压缩配置相关列：`models.settings_json`、`providers.network_mode`、`providers.settings_json`、`providers.image_key_enc`；由 `runTo()` 中的 `columnExists` 守卫执行 `ALTER TABLE`，用于模型级压缩参数、Provider 网络模式与图像 Key 配置 |

## 2. 主要实体关系

```
projects ─┬─< providers ─< models
          ├─< local_api_keys
          ├─< requests ─┬─< responses
          │             ├─< request_versions
          │             ├─< response_versions
          │             ├─< api_usage
          │             ├─< tool_calls ─< tool_call_results
          │             ├─< interception_events
          │             ├─< otel_export_queue
          │             └─< traces ─< trace_spans ─< trace_events
          ├─< rules ─< rule_execution_logs
          ├─< budget_rules ─< budget_alert_state
          ├─< mock_scenarios ─< mock_steps / mock_rules / mock_executions
          ├─< replay_jobs ─< replay_results
          ├─< schedules ─< schedule_runs
          ├─< prompts ─< prompt_versions / prompt_variables
          ├─< experiments ─< experiment_groups/results/variables
          └─< agent_sources ─< agent_sessions; agent_tasks
```

## 3. 表清单（按功能分组）

### 3.1 核心流量

| 表 | 说明 |
|----|------|
| `requests` | 请求主记录：method/path/model/protocol/body_text/headers_json/state/flags/latency；含 `session_id`/`agent_source`/`task_id` |
| `responses` | 响应记录：status_code/body_text/headers_json/stream/usage 关联 |
| `request_versions` / `response_versions` | 请求/响应版本（原始、规则修改、审查修改） |
| `api_usage` | token 与成本明细（request_id、response_id、model、tokens、cost） |
| `tool_calls` / `tool_call_results` | 工具调用与结果；结果通过 `request_id` + `tool_call_id` 关联 |
| `tool_definitions` | 请求中声明的工具定义 |
| `request_fts` | v4 FTS5 全文索引（FTS5 不可用时由 LIKE 兜底） |

### 3.2 追踪

| 表 | 说明 |
|----|------|
| `traces` | 追踪根：root_span_id/status/时间/请求数 |
| `trace_spans` | span：parent/name/时间/状态/属性 |
| `trace_events` | span 内事件 |

### 3.3 服务商与模型

| 表 | 说明 |
|----|------|
| `providers` | 服务商：name/protocol/base_url/api_key_enc/timeout；v8 增加 `failover_group`/`priority` |
| `models` | 模型：provider_id/model_id/pricing/context |
| `provider_credentials_metadata` | 凭据元数据（非密钥本身） |
| `provider_health` | 健康状态：status/consecutive_failures/last_check_at/last_error/cooldown_until |
| `failover_log` | 故障切换记录：from_provider/to_provider/request_id/reason |
| `pricing_history` | 定价变更历史 |

### 3.4 本地鉴权与多租户

| 表 | 说明 |
|----|------|
| `local_api_keys` | 本地 Key（只存哈希）：name/project_id/model_binding/hash |
| `projects` | 项目 |
| `project_settings` | 项目级设置（KV） |

### 3.5 规则、拦截与预算

| 表 | 说明 |
|----|------|
| `rules` | 规则：conditions_json/actions_json/match_mode/priority/enabled |
| `rule_execution_logs` | 规则执行日志 |
| `interception_events` | 待拦截/已决策事件快照（v6；含 payload_json、decision、reason） |
| `budget_rules` | 预算规则（v7：scope/metric/threshold/period/enabled/cooldown_seconds） |
| `budget_alert_state` | 按规则与窗口去重/静默的告警状态（v7） |

### 3.6 Mock

| 表 | 说明 |
|----|------|
| `mock_scenarios` | 场景：match_json/enabled |
| `mock_steps` | 分步响应：step_no/status_code/body/delay/stream |
| `mock_executions` | 执行计数（用于 step 推进） |
| `mock_rules` | Mock 规则 |

### 3.7 回放 / 实验 / 测试 / 调度

| 表 | 说明 |
|----|------|
| `replay_jobs` / `replay_results` | 回放任务与结果 |
| `experiments` / `experiment_groups` / `experiment_results` / `experiment_variables` | A/B 实验 |
| `test_scenarios` / `test_cases` / `test_runs` / `test_results` | 场景回归测试 |
| `schedules` / `schedule_runs` | 定时回放/压测任务与运行记录（v8） |

### 3.8 Prompt / 模板 / 标签

| 表 | 说明 |
|----|------|
| `prompts` / `prompt_versions` / `prompt_variables` | Prompt 库与版本 |
| `request_templates` / `response_templates` | 请求/响应模板 |
| `tags` / `resource_tags` | 标签与资源关联 |
| `notes` | 备注 |

### 3.9 Agent 会话

| 表 | 说明 |
|----|------|
| `agent_sources` / `agent_sessions` / `agent_tasks` | Agent 来源、会话、任务 |
| `session_rules` | 会话分组规则（v11：kind/config_json/priority/enabled）；请求侧的 `session_id`/`agent_source`/`task_id` 索引也在 v11 明确声明 |

### 3.10 导出 / OTLP / 脱敏

| 表 | 说明 |
|----|------|
| `export_jobs` | 异步导出任务（v5：status/format/filters_json/options_json/file_path/total/done/failed/error） |
| `otel_export_queue` | OTLP/HTTP JSON 导出队列与重试记录（v9） |
| `masking_rules` | 可配置脱敏规则（v10：kind/pattern/replacement/scope/priority） |

### 3.11 系统

| 表 | 说明 |
|----|------|
| `application_settings` | 应用设置（KV） |
| `events` | 事件流（SSE 增量拉取） |
| `notifications` | 通知 |
| `audit_logs` | 审计日志（v2 起含 `result`） |
| `backup_history` | 备份历史 |
| `app_shortcuts` | 快捷入口 |
| `plugins` | 插件登记 |

## 4. 关键字段说明（requests）

| 字段 | 类型 | 说明 |
|------|------|------|
| id | TEXT PK | `req_...` |
| trace_id / span_id / parent_span_id | TEXT | 追踪关联 |
| project_id / local_key_id / provider_id | TEXT | 归属与路由 |
| method / path | TEXT | 请求行 |
| model / protocol | TEXT | 解析出的模型与协议（`protocol=mcp` 表示 MCP 捕获） |
| body_text / headers_json | TEXT | 当前请求体与已脱敏请求头；**不是** `body`/`headers` 列 |
| status / state | TEXT | 状态与状态机当前态（state 为大写） |
| intercepted / modified / mocked / replayed / stream | INTEGER | 标志位 |
| latency_ms / ttft_ms / body_size | INTEGER | 延迟、首字延迟与体积 |
| session_id / agent_source / task_id | TEXT | Agent 上下文；v11 建有索引 |
| created_at / updated_at | TEXT | ISO-8601 |

## 5. 索引与性能

- v1 已建 `requests(created_at DESC/trace_id/session_id/task_id/model/status/project_id)`、`api_usage(created_at/model)`、`trace_spans(trace_id)` 等索引；v11 新增 `requests(agent_source)`，并以 `IF NOT EXISTS` 再次声明 session/task 索引。
- v2–v10 分别补充审计、工具结果、导出任务、拦截事件、预算、故障切换、OTLP 队列、脱敏规则索引（见第 1 节）。
- WAL 提升读写并发；连接池避免频繁开关连接；每个迁移步骤独立事务，失败时回滚到上一版本。
- 批量删除/清理通过 `storage/purge`、`storage/prune` 接口执行。

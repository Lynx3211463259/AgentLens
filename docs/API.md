# AgentLens HTTP API 参考

> 基于后端 `backend/src/api/*.cpp`、`backend/src/proxy/ProxyServer.cpp` 的实际路由注册整理。

- 基础地址：`http://127.0.0.1:8080`（默认端口，可用 `--port` 或设置修改；端口被占用时会自动回退）
- 管理 API 前缀：`/api/v1`
- 代理入口前缀：`/v1/*`、`/v1beta/*`、`/mcp*`（GET/POST）
- 响应格式：JSON；成功返回资源或 `{...}`；错误为 `{"error":{"message":...,"type":...,"status":...}}`
- 列表分页参数：`limit`、`offset`
- 管理鉴权（可选，`security.requireAuth` 开启时）：`Authorization: Bearer <token>` 或 `X-AgentLens-Token`；**没有** `X-API-Key` 管理鉴权头（`x-api-key` 只是转发给上游的 Anthropic 风格密钥）

---

## 1. 鉴权与运行时

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | `/api/v1/auth/bootstrap` | 获取会话令牌；仅允许 loopback（`127.0.0.1`、`::1`、`localhost`），其他来源 403。返回 `sessionToken`、`bootstrapToken`、`requireAuth` |
| POST | `/api/v1/auth/logout` | 用当前 token（`Authorization: Bearer` 或 `X-AgentLens-Token`）吊销会话，返回 `{ok:true}` |
| GET | `/api/v1/health` | 健康检查：`status/version/port/configuredPort/portFallback`；无需鉴权 |
| GET | `/api/v1/events` | SSE 事件流；支持 `token` 查询参数或管理 token 头、`Last-Event-ID` / `lastId` 断线续传、`replay=1` 从头重放 |

除 `/api/v1/auth/bootstrap` 与 `/api/v1/health` 外，所有 `/api/v1/*` 在 `requireAuth` 开启时均需管理 token。

### 代理入口（给 Agent 用）

| 方法 | 路径 | 说明 |
|------|------|------|
| POST/GET | `/v1/*` | OpenAI 兼容路径透传，含 `/v1/chat/completions` |
| POST/GET | `/v1beta/*` | Anthropic/Gemini 风格透传 |
| POST/GET | `/mcp*` | MCP HTTP/SSE 请求捕获与透传 |

代理请求携带上游密钥：`Authorization: Bearer sk-...`、`x-api-key`（Anthropic）或 `x-goog-api-key`（Gemini）；`stream:true` 时 SSE 真透传。

示例：
```bash
curl -N http://127.0.0.1:8080/v1/chat/completions \
  -H "Authorization: Bearer sk-agentlens-xxxx" \
  -H "Content-Type: application/json" \
  -d '{"model":"gpt-4o","stream":true,"messages":[{"role":"user","content":"hi"}]}'
```

MCP **没有独立的管理 CRUD 端点**：通过 `/mcp*` 代理入口捕获，请求在库中的 `protocol=mcp`；配置在 `/api/v1/settings` 的 `settings.mcp`（`enabled`、`captureJsonRpc`、`routePrefix`、`sseReplay` 等）。

---

## 2. 请求历史

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/requests?limit=&offset=&projectId=&model=&providerId=&status=&state=&agentSource=&traceId=&sessionId=&protocol=&query=&from=&to=&stream=&intercepted=&modified=&mocked=&replayed=&failed=` | 列表（`{items,total,limit,offset}`）；模糊查询参数是 **`query`**，不是 `q` |
| GET | `/api/v1/requests/{id}` | 详情 |
| DELETE | `/api/v1/requests/{id}` | 删除 |
| PUT | `/api/v1/requests/{id}/body` | 编辑请求体（新建版本） |
| PUT | `/api/v1/requests/{id}/note` | 设置备注 `{note}` |
| POST | `/api/v1/requests/{id}/tags` | 添加标签 `{tag}` |
| GET/POST | `/api/v1/requests/{id}/versions` | 请求版本列表 / 新增版本 `{body,note?}` |
| GET | `/api/v1/requests/{id}/trace` | 该请求的 trace |
| GET/POST | `/api/v1/responses/{id}/versions` | 响应版本列表 / 新增版本 |
| GET | `/api/v1/tags` | 标签列表 |

`query` 对 `id/body_text/path/model/trace_id` 做 LIKE 模糊匹配；`failed=true` 筛选失败状态集合。

---

## 3. Diff 对比

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | `/api/v1/diff` | 对比两段请求/响应，返回文本 diff 与结构化 JSON 差异 |

请求体：
```json
{
  "left": {"requestId": "req_...", "kind": "request|response", "versionNo": 0},
  "right": {"body": "...", "label": "inline"},
  "ignorePaths": ["usage", "messages.0.timestamp"]
}
```
任一侧可用 `requestId`（`kind` 默认 `request`，可选 `response`，`versionNo>0` 取指定版本）或直接 `body`。响应字段：`text`、`structural`、`json`（`{path,kind,before,after}` 列表）、`changeCount`、`responseDiff`、`usage`（左右及 delta）、`left`、`right` 元数据。

---

## 4. 语义/全文检索

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/search?q=&query=&mode=&projectId=&model=&providerId=&sessionId=&state=&from=&to=&limit=&offset=` | `q` 或 `query` 二选一，`q` 优先；返回 `{items,total,limit,offset,mode}`（`items` 含 `snippet`） |

`mode` 默认 `text`：优先使用 `request_fts` FTS5（token OR 匹配），FTS5 不可用时回退 LIKE；`mode=regex` 时用 LIKE 兜底。

---

## 5. 导出

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | `/api/v1/export` | 创建导出；`format`（`jsonl`/`har`）、`filters`（`requestIds` 或 `projectId/model/providerId/state/from/to/query/limit`）、`masking`、`includeResponse`、`async` |
| GET | `/api/v1/export/jobs?limit=&offset=` | 任务列表 |
| GET | `/api/v1/export/jobs/{id}` | 任务详情 |
| GET | `/api/v1/export/download/{id}` | 下载文件（仅 `status=done`，否则 409；文件丢失 404） |

小批量（≤100 条且未指定 `async`）直接以附件返回文件；大批量返回 `202 {jobId,total,async:true}`，任务由调度器异步执行，完成后发通知。`export.enabled` 关闭时返回 403，`filters.limit` 不得超过 `export.maxRequests`（上限 5000）。任务字段：`id/status/format/filters/options/fileName/filePath/total/done/failed/error/createdAt/updatedAt`。

---

## 6. 审计

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/audit?actor=&action=&resourceType=&resourceId=&result=&from=&to=&limit=&offset=` | 审计列表（`{items,total,limit,offset}`，`limit` 最大 500） |
| GET | `/api/v1/audit/export?...` | 按相同过滤条件导出 JSON 附件（最多 5000 条） |
| GET | `/api/v1/audit/{id}` | 单条详情 |

条目字段：`id/actor/action/resourceType/resourceId/detail/result/createdAt`。

---

## 7. 预算

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/budgets?projectId=` | 规则列表（含 `scope=global`） |
| POST | `/api/v1/budgets` | 创建规则 `{name,projectId,scope,scopeId,metric,threshold,period,enabled,cooldownSeconds}` |
| GET | `/api/v1/budgets/status` | `{enabled,alerts:[{ruleId,name,metric,threshold,windowKey,lastFiredAt,mutedUntil}]}` |
| POST | `/api/v1/budgets/evaluate` | 立即执行一次预算评估，返回 `{ok:true}` |
| PUT | `/api/v1/budgets/{id}` | 更新规则 |
| DELETE | `/api/v1/budgets/{id}` | 删除规则及其告警状态 |

`metric`: `cost|tokens|requests|latency`；`scope`: `global|model|provider|project`。

---

## 8. 服务商健康与故障切换

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/providers/health?projectId=` | `{enabled,failoverEnabled,providers:[{providerId,providerName,status,consecutiveFailures,lastCheckAt,lastError,cooldownUntil}]}` |
| POST | `/api/v1/providers/{id}/health/probe` | 立即探测指定服务商，返回健康状态；服务商不存在返回 404 |
| GET | `/api/v1/failover/log?limit=` | 故障切换日志数组（`limit` 1–1000，默认 100） |

---

## 9. OTLP 导出

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/otlp/status` | `{enabled,endpointConfigured,queued,lastExportAt,lastError,batchSize,flushIntervalSeconds,maxRetries}` |
| GET | `/api/v1/otlp/queue?limit=&status=` | 队列条目（`id/requestId/status/attempts/nextAttemptAt/lastError/createdAt/updatedAt`，`limit` 1–200） |
| POST | `/api/v1/otlp/test` | 测试端点连通性；失败返回 502 |
| POST | `/api/v1/otlp/flush` | 立即尝试发送一批，返回 `{ok,attempted}` |
| POST | `/api/v1/otlp/retry` | 将 `failed`/`dropped` 条目重置为 `queued` |

---

## 10. 脱敏规则

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/masking/rules` | 按 `priority`、`createdAt` 升序返回规则数组 |
| POST | `/api/v1/masking/rules` | 创建 `{kind,pattern,replacement,enabled,scope,priority}` |
| PUT | `/api/v1/masking/rules/{id}` | 更新规则 |
| DELETE | `/api/v1/masking/rules/{id}` | 删除规则 |
| POST | `/api/v1/masking/preview` | 预演 `{value,scope}`，返回 `{value,scope}` |

`kind`: `key|value|regex|header|json_path`；`pattern` 必填；默认 `replacement="****"`、`scope="display,log,export"`、`priority=100`。

---

## 11. 会话

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/sessions?projectId=&sessionId=&agentSource=&status=&from=&to=&limit=&offset=` | 会话列表（`{items,total,limit,offset}`） |
| GET | `/api/v1/sessions/aggregate` | 会话聚合统计 |
| GET | `/api/v1/sessions/sources` | Agent 来源列表 |
| GET/POST | `/api/v1/sessions/rules` | 分组规则列表 / 创建 |
| PUT/DELETE | `/api/v1/sessions/rules/{id}` | 更新 / 删除规则 |
| POST | `/api/v1/sessions/regroup` | 按当前规则重新分组 `{projectId?}`，返回 `{changed}` |
| GET | `/api/v1/sessions/{id}/timeline?limit=&offset=` | 会话时间线（默认 200 条） |
| POST | `/api/v1/sessions/{id}/close` | 关闭会话，返回 `{ok:true}` |
| GET | `/api/v1/sessions/{id}` | 会话详情 |

规则 `kind`: `sessionId|agent|time_window|field`，配置存于 `session_rules.config_json`。

---

## 12. 工具调用

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/tool-calls?name=&model=&requestId=&sessionId=&toolCallId=&limit=&offset=` | 工具调用分页列表，含 `result`/`hasResult` |
| GET | `/api/v1/tool-calls/{id}` | 单条详情 |
| GET | `/api/v1/requests/{id}/tool-calls` | 指定请求的工具调用列表（同样支持上述过滤参数） |

---

## 13. 拦截

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/interceptions` | `{mode,pending:[...],count}`；待决策事件同时落库于 `interception_events` |
| POST | `/api/v1/interceptions/mode` | 设置模式 `{mode:"auto\|review_all\|rules\|selective\|block\|mock"}` |
| POST | `/api/v1/interceptions/{id}/decide` | 单条决策 `{decision:"release\|block\|mock\|reject",body?,mockResponse?}` |
| POST | `/api/v1/interceptions/batch-decide` | 批量决策 `{decision,body?,mockResponse?,requestIds:[...]}`，逐条返回 `{results,ok,failed}` |
| POST | `/api/v1/interceptions/batch-select` | 按 `{model?,path?}` 子串筛选待决策 id，返回 `{requestIds,count}` |
| POST | `/api/v1/interceptions/cancel-all` | 取消全部（按 block 释放），返回 `{ok,count}` |

`decide` 的 `body` 非空且与原 body 不同即视为改包放行。

---

## 14. 通知

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/notifications?unreadOnly=&limit=` | `{items,unread}`（`limit` 默认 100） |
| POST | `/api/v1/notifications` | 创建通知 `{category,priority,title,body,relatedType,relatedId}`，返回 `{id}`（201） |
| POST | `/api/v1/notifications/{id}/read` | 单条已读 |
| POST | `/api/v1/notifications/read-all` | 全部已读 |
| DELETE | `/api/v1/notifications/{id}` | 删除通知 |

---

## 15. 服务商与模型

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/providers` | 列表 |
| POST | `/api/v1/providers` | 创建 `{name,baseUrl,protocol,apiKey?,...}` |
| GET/PUT/DELETE | `/api/v1/providers/{id}` | 详情/更新/删除 |
| PUT | `/api/v1/providers/{id}/key` | 更新密钥 `{apiKey}` |
| POST | `/api/v1/providers/{id}/test` | 连通性测试 `{model?}` |
| GET | `/api/v1/models?providerId=` | 模型列表 |
| POST | `/api/v1/models` | 创建模型 |
| PUT/DELETE | `/api/v1/models/{id}` | 更新/删除 |

provider 字段：`id,projectId,name,category,protocol,baseUrl,defaultModel,timeoutMs,enabled,hasKey,notes`；v8 迁移另含 `failoverGroup`、`priority`。
model 字段：`id,providerId,modelId,name,protocol,type,enabled,contextLength,maxOutput,priceInput,priceOutput,currency`。

---

## 16. 本地 Key 与项目

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/keys` | Key 列表（不含明文） |
| POST | `/api/v1/keys` | 创建，**返回一次明文** `{name,projectId?,modelBinding?}` |
| POST | `/api/v1/keys/ensure-default` | 确保存在默认 Key |
| PUT/DELETE | `/api/v1/keys/{id}` | 更新/删除 |
| GET/POST | `/api/v1/projects?includeArchived=` | 项目列表/创建 |
| GET/PUT/DELETE | `/api/v1/projects/{id}` | 详情/更新/删除 |
| GET/PUT | `/api/v1/projects/{id}/settings` | 项目设置 |

---

## 17. 规则

| 方法 | 路径 | 说明 |
|------|------|------|
| GET/POST | `/api/v1/rules` | 列表/创建 |
| GET/PUT/DELETE | `/api/v1/rules/{id}` | 详情/更新/删除 |
| POST | `/api/v1/rules/simulate` | 对给定 body 预演规则 |
| POST | `/api/v1/rules/test` | 规则测试 |
| GET | `/api/v1/rules/logs` | 执行日志 |

规则结构：
```json
{
  "name": "block secret",
  "priority": 1,
  "matchMode": "all",
  "conditions": [{"type":"keyword","op":"contains","value":"secret-token"}],
  "actions": [{"type":"block","params":{}}]
}
```
条件 `type`：keyword / regex / json_path / tool_name / model 等；`op`：contains/equals/matches/gt/lt 等。动作 `type`：block / mock / modify / intercept。

---

## 18. Mock

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/mock/status` | 全局 Mock 状态 |
| POST | `/api/v1/mock/toggle` | 开关 `{enabled:bool}` |
| GET/POST | `/api/v1/mock/scenarios` | 场景列表/创建 |
| GET/PUT/DELETE | `/api/v1/mock/scenarios/{id}` | 详情/更新/删除 |
| GET/POST | `/api/v1/mock/scenarios/{id}/steps` | 步骤列表 / 新增步骤 |
| POST | `/api/v1/mock/scenarios/{id}/reset` | 重置执行计数 |
| PUT/DELETE | `/api/v1/mock/steps/{id}` | 更新/删除步骤 |
| GET | `/api/v1/mock/executions` | 执行记录 |

---

## 19. 回放

| 方法 | 路径 | 说明 |
|------|------|------|
| POST | `/api/v1/replay` | 单条回放 `{requestId,model?,...}` |
| POST | `/api/v1/replay/batch` | 批量回放 `{requestIds?,mode?,name?,projectId?}`，返回 202 与任务 |
| GET | `/api/v1/replay/jobs?limit=&offset=` | 任务列表 |
| GET | `/api/v1/replay/jobs/{id}` | 任务详情 |

**`useMock` 不再由 `ReplayManager` 读取**：回放是否走 mock 由全局 Mock 开关（`/api/v1/mock/toggle`）决定，请求体中传 `useMock` 不会改变回放行为。

---

## 20. 实验 / 场景测试 / 压测

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/experiments` | 实验列表 |
| POST | `/api/v1/experiments/run` | 运行实验 `{name,models:[...],body\|baseRequestId}` |
| GET | `/api/v1/experiments/{id}` | 实验详情与结果 |
| GET/POST | `/api/v1/lab/scenarios` | 场景列表/创建 |
| GET/PUT/DELETE | `/api/v1/lab/scenarios/{id}` | 详情/更新/删除 |
| POST | `/api/v1/lab/scenarios/{id}/cases` | 新增用例 |
| DELETE | `/api/v1/lab/cases/{id}` | 删除用例 |
| POST | `/api/v1/lab/scenarios/{id}/run` | 运行场景 |
| GET | `/api/v1/lab/runs` | 运行记录 |
| GET | `/api/v1/lab/runs/{id}` | 运行详情 |
| POST | `/api/v1/lab/stress` | 压测 `{path,body,concurrency,requests,...}` |

场景用例结构：
```json
{"name":"x","model":"m","input":{"path":"/v1/chat/completions","body":{...}},
 "expect":{"statusCode":200,"contains":"...","notContains":"...","maxLatencyMs":5000,"toolName":"..."}}
```

压测返回：`total,concurrency,success,failed,wallMs,avgLatencyMs,minLatencyMs,maxLatencyMs,p50,p90,p99,throughputPerSec,errors`。

---

## 21. 定时回放/压测

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/schedules?limit=` | 任务列表（默认 50） |
| POST | `/api/v1/schedules` | 创建 `{kind:"replay\|stress",name,config,cronExpr?,timezone?,startAt?,stopAt?,enabled?,overlapPolicy?}`；`cronExpr` 或 `startAt` 必填 |
| GET | `/api/v1/schedules/runs?limit=` | 全部运行记录 |
| GET | `/api/v1/schedules/{id}` | 详情：`id/kind/name/config/cronExpr/startAt/stopAt/enabled/overlapPolicy/lastRunAt/nextRunAt/createdAt/updatedAt` |
| PUT/DELETE | `/api/v1/schedules/{id}` | 更新 / 删除（删除同时清理运行记录） |
| POST | `/api/v1/schedules/{id}/run` | 立即运行一次（201） |
| GET | `/api/v1/schedules/{id}/runs?limit=` | 该任务的运行记录 |

---

## 22. 分析 / 追踪 / Prompt / 模板

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/analytics/overview?projectId=&from=&range=` | 概览统计 |
| GET | `/api/v1/analytics/timeseries?projectId=&from=&range=` | `[{bucket,count,avgLatencyMs}]` |
| GET | `/api/v1/analytics/by-model?projectId=&from=&range=` | `[{model,count,tokens,cost}]` |
| GET | `/api/v1/analytics/by-agent?projectId=&from=&range=` | `[{agentSource,count}]` |
| GET | `/api/v1/analytics/usage?projectId=&from=&range=&limit=` | 用量明细 |
| GET | `/api/v1/traces` | `[{id,rootSpanId,status,startedAt,endedAt,requestCount}]` |
| GET | `/api/v1/traces/{id}` | 含 spans/events |
| GET/POST | `/api/v1/prompts` | Prompt 列表/创建 |
| GET/DELETE | `/api/v1/prompts/{id}` | 详情/删除 |
| POST | `/api/v1/prompts/{id}/versions` | 新增版本 |
| GET/POST | `/api/v1/templates/requests` | 请求模板 |
| PUT/DELETE | `/api/v1/templates/requests/{id}` | 更新/删除 |
| GET/POST | `/api/v1/templates/responses` | 响应模板 |
| DELETE | `/api/v1/templates/responses/{id}` | 删除 |

---

## 23. 存储 / 设置 / 事件流

| 方法 | 路径 | 说明 |
|------|------|------|
| GET | `/api/v1/storage/stats` | `{requests,responses,usageRecords,databaseBytes,dbPath,dataDir,logDir,portable}` |
| POST | `/api/v1/storage/backup` | 备份数据库 |
| GET | `/api/v1/storage/backups` | `[{id,path,sizeBytes,kind,createdAt}]` |
| POST | `/api/v1/storage/purge` | 清空数据 `{confirm:true}` |
| POST | `/api/v1/storage/prune` | 按天数清理 `{days}` |
| GET/PUT | `/api/v1/settings` | 读取全部配置 / 批量更新配置（含 `mcp` 配置段） |
| PUT | `/api/v1/settings/proxy` | 代理端口/主机（需重启生效） |
| GET | `/api/v1/settings/status` | 运行状态快照 |
| GET | `/api/v1/events` | SSE 事件流（见第 1 节） |

事件类型：`request.completed`、`request.state`、`response.captured`、`interception.new`、`interception.decided`、`interception.mode`、`notification.created`、`rule.notify` 等，由 EventBus 推送，前端用于实时刷新。

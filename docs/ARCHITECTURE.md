# AgentLens 架构设计

## 1. 总体架构

```
┌─────────────────────────────────────────────────────────────┐
│                        AgentLens (单进程)                     │
│                                                               │
│  ┌──────────────┐        ┌──────────────────────────────┐    │
│  │  前端 Web UI  │◄──────►│  HTTP 服务 (cpp-httplib)      │    │
│  │ React/TS/Vite │  REST  │  ├─ /api/v1/*  管理 API       │    │
│  └──────────────┘        │  ├─ /v1/*      代理入口        │    │
│                          │  └─ /          静态资源(web/)   │    │
│                          └───────────┬──────────────────┘    │
│                                      │                        │
│   ┌──────────────────────────────────▼─────────────────────┐ │
│   │                    ProxyEngine（核心管线）                │ │
│   │  parse → validate → rules → interception → provider →    │ │
│   │  forward(WinHTTP) → parse response → persist → return    │ │
│   └───┬─────────┬──────────┬──────────┬─────────┬───────────┘ │
│       │         │          │          │         │             │
│  ┌────▼───┐ ┌───▼────┐ ┌───▼────┐ ┌───▼────┐ ┌──▼─────────┐ │
│  │Rules   │ │Intercept│ │Provider│ │Mock    │ │Analytics   │ │
│  │Engine  │ │Queue    │ │Manager │ │Manager │ │/Tracing    │ │
│  └────────┘ └─────────┘ └───┬────┘ └────────┘ └────────────┘ │
│                              │                                │
│                       ┌──────▼───────┐                        │
│                       │ WinHTTP 上游  │                        │
│                       └──────────────┘                        │
│                                                               │
│   ┌──────────────────────────────────────────────────────┐   │
│   │ SQLite（WAL，连接池）+ DPAPI 密钥 + 文件日志           │   │
│   └──────────────────────────────────────────────────────┘   │
└───────────────────────────────────────────────────────────────┘
```

## 2. 模块划分

| 模块 | 目录 | 职责 |
|------|------|------|
| core | `backend/src/core` | Application 生命周期、ConfigManager、Logger、AppPaths、Scheduler、BackgroundService 生命周期契约 |
| utils | `backend/src/utils` | String/Time/Uuid/Json 工具 |
| security | `backend/src/security` | SecretManager(DPAPI)、SensitiveFilter、Auth、LocalKeyManager |
| storage | `backend/src/storage` | DatabaseManager(连接池)、Migrations、RequestStore、SessionGrouper |
| events | `backend/src/events` | EventBus（SSE 实时推送 + 异步监听）、NotificationManager（通知落库与事件发布） |
| audit | `backend/src/audit` | AuditWriter（审计日志落库，detail 脱敏） |
| network | `backend/src/network` | UpstreamClient、WinHttpSession（真实上游 HTTP） |
| parser | `backend/src/parser` | RequestParser、ResponseParser、SseParser |
| provider | `backend/src/provider` | ProviderManager、OpenAIAdapter（协议适配）、HealthMonitor（健康探测） |
| proxy | `backend/src/proxy` | ProxyServer（HTTP 入口）、ProxyEngine（管线）、RequestContext |
| interceptor | `backend/src/interceptor` | InterceptionQueue（阻塞式人工审查） |
| rules | `backend/src/rules` | RuleEngine（条件匹配 + 动作） |
| tracing | `backend/src/tracing` | TraceManager（span/event）、OtlpExporter（OTLP/HTTP JSON 异步导出） |
| analytics | `backend/src/analytics` | TokenAnalyzer、CostAnalyzer、BudgetEvaluator（预算规则评估） |
| export | `backend/src/export` | Exporter（HAR/JSONL 序列化与导出边界脱敏） |
| mock | `backend/src/mock` | MockManager（场景/分步/故障注入） |
| replay | `backend/src/replay` | ReplayManager |
| testing | `backend/src/testing` | ScenarioRunner、StressTester、ScheduleRunner（定时回放/压测） |
| api | `backend/src/api` | 各 REST 路由注册 |
| main | `backend/src/main` | 进程入口、CLI、信号处理 |

## 3. 请求生命周期（ProxyEngine::process）

```
Received
  → Parsing        解析 body，识别 model/protocol/stream
  → Validating
  → WaitingForRules
      RuleEngine.evaluate → 可能 modify/block/mock/intercept
  → [拦截] WaitingForUser → (release|reject|mock) → Modified/Released/Blocked
  → [Mock]  Mocked（无需 provider）
  → [转发]  Forwarding（WinHTTP 调上游）
  → ReceivingResponse / ProcessingResponse（流式或整包）
  → [响应审查] WaitingForResponseReview（可选）
  → ReturningToAgent
  → Completed / Failed / Timeout / Cancelled / Rejected / StreamInterrupted
```

关键设计：**拦截与规则在 provider 解析之前**执行，因此即使尚未配置上游，也能 block 或 mock 流量。

## 4. 流式实现

- 上游 SSE 由 WinHTTP 回调逐块读取。
- `ProxyServer` 为流式请求启动 worker 线程运行引擎；引擎通过 `onChunk` 回调把分片推入线程安全 `ChunkQueue`（mutex + condition_variable + deque）。
- httplib 端用 `set_chunked_content_provider` 从队列拉取分片并实时写出，实现真透传。
- 同时 SSE 分片被累积落库（合并文本 + 分片序列）。

## 5. 拦截阻塞机制

- 每个被拦截请求在 `InterceptionQueue` 中登记，并拥有独立的 `std::condition_variable`。
- 该请求的 worker 线程在 `waitForDecision` 上阻塞（带超时）。
- 管理 API `/api/v1/interceptions/{id}/decide` 设置决策并 `notify`，worker 被唤醒继续管线。
- 因此拦截期间该 HTTP 连接真实挂起，客户端感知为等待。

## 6. 并发模型

- HTTP 服务：cpp-httplib 线程池（每连接一线程）。
- 数据库：SQLite WAL + 连接池（默认 4 连接）。
- 全局单例服务（Engine/Manager）通过内部互斥保护共享状态。
- 事件总线：同步 listener 在发布线程执行；`addAsyncListener` 注册的异步 listener 由内部 dispatcher 线程执行，避免慢消费者阻塞请求线程。每个 SSE 订阅者有独立待发队列（`subQueues_`），`drain()` 只读取自己的队列并支持按 `lastId` 续传；另有 500 条环形缓冲供客户端重连增量拉取。
- `NotificationManager` 内部子系统直接写 `notifications` 表并发布 `notification.created` 事件；`publishDeduped` 用 TTL 抑制重复通知。
- `AuditWriter` 统一写 `audit_logs`，`detail` 先经 `SensitiveFilter::maskJson` 与 `scope=log` 规则脱敏，写失败只记录警告，不中断调用方。
- 导出：`Exporter` 解析过滤条件为请求 ID，序列化 HAR 1.2 / JSONL，并在导出边界应用 `scope=export` 脱敏；大批量导出通过 `Scheduler::submit` 异步执行，作业状态持久化在 `export_jobs`。
- `SessionGrouper` 根据请求头中的 session/task 标识及 `session_rules` 生成/重分组会话、来源与任务，并提供会话时间线聚合。
- 转发路径中的鉴权头原样用于上游请求；存储、展示、导出与日志使用脱敏值，详见 [SECURITY.md](SECURITY.md)。

## 7. 后台服务与生命周期

- `core/Scheduler` 是受管后台任务的统一入口：启动固定 worker 池（Initialize 时为 2 workers）与独立 ticker 线程；`submit()` 处理一次性任务（批量回放、压测、导出等），`addPeriodicJob()` 注册周期任务。ticker 只负责把到期回调投递到 worker 池，不执行重活；`tickOnce()` 供测试跳过真实时钟等待。
- `core/BackgroundService` 定义 `start()`/`stop()` 生命周期契约。实现类自行拥有线程时必须在 `stop()` 中及时 join，`BackgroundService.h` 明确禁止 detached 线程。
- `Application::initialize` 在数据库迁移完成后启动 `Scheduler::instance().start(2)`，随后启动 4 个 BackgroundService：`BudgetEvaluator`、`HealthMonitor`、`OtlpExporter`、`ScheduleRunner`。其中 OTLP exporter 仅在 `otlp.enabled` 开启时启动；预算、健康、定时回放按配置注册周期 job。`Scheduler::registerService()` 可用，但当前这 4 个服务并未加入其 `services_` 列表，`Scheduler::stop()` 不会重复调用它们的 stop。
- `BudgetEvaluator`：基于 `api_usage`/`requests` 评估 `budget_rules` 的 requests/tokens/latency/cost 指标，按窗口与 cooldown 去重，经 `NotificationManager` 发预算告警。请求落库后只置 dirty flag（`maybeEvaluate()`），实际评估不在代理热路径。
- `provider/HealthMonitor`：周期探测启用的 provider，记录 `provider_health` 的连续失败次数、状态与 cooldown；`ProxyEngine` 用 `isAvailable()` 跳过 cooldown 中的 provider。`resolveCandidates()` 按 failover group 和优先级构造候选链，传输错误或可重试 HTTP 状态触发 failover，记录 `failover_log` 并发通知；流式仅在尚未向客户端吐出分片前切换。
- `tracing/OtlpExporter`：作为 EventBus 的异步 listener 接收 `request.completed`，将请求 ID 写入 `otel_export_queue`；后台线程按 `otlp.flushIntervalSeconds` 批量构造 OTLP/HTTP JSON span，并对 span 属性执行导出边界脱敏。失败按指数退避重试，超过 `otlp.maxRetries` 标记为 dropped，`testEndpoint()` 用于连通性测试。
- `testing/ScheduleRunner`：解析 5 段 cron（或一次性 `start_at`），计算 UTC `next_run_at`；到期任务通过 worker 池执行 replay/stress，运行记录写入 `schedule_runs`，失败发通知。
- 退出顺序：`Application::run()` 收到 shutdown 后先 cancel 全部拦截并停 HTTP 服务，再按启动逆序 stop 四个服务（`BudgetEvaluator` → `HealthMonitor` → `OtlpExporter` → `ScheduleRunner`），随后停止 Scheduler，最后 `EventBus::shutdown()`、SQLite checkpoint/close、`Logger::shutdown()`。所有 worker/ticker/dispatcher 线程均 join，禁止 detached 线程，且后台服务必须在数据库关闭前停止。

## 8. 安全设计

- 真实 API Key 用 Windows DPAPI（用户作用域）加密，落库为 `api_key_enc`。
- 本地 API Key 只存 SHA-256 哈希，明文仅在创建时返回一次。
- 请求头中的 Authorization 在存储/展示/导出/日志边界脱敏；转发到上游时保留原始鉴权头。
- 管理 API 可配置 `Authorization: Bearer <token>` 或 `X-AgentLens-Token` 鉴权；`POST /api/v1/auth/bootstrap` 仅允许 loopback 调用。

详见 [SECURITY.md](SECURITY.md)。

## 9. 数据与文件

- 数据目录：`%APPDATA%\AgentLens`（或便携模式下的 `./data`）。
- 数据库：`agentlens.db`（WAL）。
- 日志：`logs/agentlens.log`。
- 备份：`backups/`。
- 便携检测：存在 `portable.txt` 时使用相对数据目录。

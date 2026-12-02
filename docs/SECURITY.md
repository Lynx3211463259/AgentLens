# AgentLens 安全设计

## 1. 威胁模型

AgentLens 是本地单机工具，监听 `127.0.0.1`（默认）。主要关注：

1. 真实上游 API Key 不得以明文落盘或在界面/日志暴露。
2. 本地代理入口需鉴权，避免本机其他程序/网页随意驱动代理消耗真实额度。
3. 捕获的请求/响应可能含敏感信息，在存储/展示/导出/日志边界应可控脱敏。
4. 管理 API 可配置鉴权，默认仅监听回环地址；bootstrap 端点额外限制为 loopback。

非目标：多用户网络服务、远程访问、对抗已取得本机管理员权限的攻击者。

## 2. 密钥加密（SecretManager）

- Windows 下使用 **DPAPI**（`CryptProtectData` / `CryptUnprotectData`，当前用户作用域，`CRYPTPROTECT_UI_FORBIDDEN`）。
- 存储格式：`dpapi:v1:` + base64(密文)。
- `decrypt` 对**非信封**输入（无前缀）返回空串，**绝不**把明文原样透传（防止误用）。
- 仅持有本机同一用户身份可解密，拷贝数据库到其他机器/用户无法还原。

> 非 Windows 平台为构建兼容提供混淆信封（非等价安全），生产请在 Windows 运行；详见源码注释。

## 3. 本地 API Key（LocalKeyManager）

- 创建时生成明文 `sk-agentlens-<random>`，**仅返回一次**。
- 数据库只存 **SHA-256 哈希**（`key_hash`）与掩码（`key_masked`），不存明文。
- 校验时对传入 Key 做 SHA-256 后等值匹配。
- 支持绑定 project / model，缩小 Key 的作用范围。

## 4. 请求头与内容脱敏（SensitiveFilter / MaskingEngine）

- `SensitiveFilter` 内置敏感键列表（`authorization`、`x-api-key`、`api-key`、`cookie`、`secret`、`token`、`password` 等），提供 `maskHeaderValue`、`maskJson`、`maskText` 等基础脱敏能力；敏感头保留 scheme 前缀（Bearer/Basic），其余调用 `maskSecret` 掩盖。JSON 中敏感字段递归脱敏，大于阈值的 `data:` URI/base64 媒体内容折叠为长度摘要。
- 可配置规则由管理 API `/api/v1/masking/rules` 维护在 `masking_rules` 表，按 `priority`、`created_at` 顺序加载，每次调用重新读取，修改后无需重启；`/api/v1/masking/preview` 可按 scope 预览效果。
- 规则 `kind` 支持 `key`（JSON 键名，支持 `*` 通配）、`value`（完整字符串等值）、`regex`（std::regex 替换）、`header`、`json_path`（API 及 UI 允许保存/target 的取值）；`scope` 支持 `display`、`log`、`export`、`storage`，可组合逗号分隔的多个 scope。配置开关 `masking.enabled` 与 `masking.<scope>` 可分别关闭总开关或某个边界，`masking.<scope>` 默认开启。
- 当前 SensitiveFilter 规则实现对 JSON 主要执行 `key/value/regex`；`header/json_path` 是 API/UI 接受的规则类型，不能据此假定二者已由引擎按任意 JSON 路径语义完整执行。边界行为请以实际请求验证。
- 脱敏只作用于复制出来的展示/存储/导出/日志数据，**仅前向脱敏**，不改写历史行；更新规则后不会追溯清理已保存的捕获内容。
- 边界调用点：
  - 展示：`RequestContext::toJson(includeHeaders)` 在展示请求头时应用 `scope=display`；
  - 存储：`RequestStore::saveRequest` 对请求头、`saveToolResults` 对工具结果应用 `scope=storage`；请求 body 原样落库；
  - 导出：`Exporter` 对 JSONL/HAR 的 body 与 headers 应用 `scope=export`（可通过 `masking:false` 关闭该边界脱敏）；`OtlpExporter` 在 span 属性上应用 `scope=export`；
  - 日志与审计：`AuditWriter::write` 对 `detail` 先 `maskJson` 再应用 `scope=log` 规则后写入 `audit_logs.detail_json`。
- 转发路径保留原始客户端鉴权头：`ProxyEngine` 在构造上游请求时使用 `ctx->headers` 原值，先经 `ProviderManager::buildUpstream` 注入上游 API Key；脱敏只发生在使用脱敏副本的输出/持久化边界，不修改用于转发的 Authorization 值。
- 规则正则无效时会被忽略，不保证能脱敏所有敏感数据；不要把 AgentLens 当作机密信息防泄漏的强保证。

## 5. 管理鉴权（Auth）

- 管理 API 的 token 可通过 `Authorization: Bearer <token>` 或 `X-AgentLens-Token` 请求头传递；SSE `/api/v1/events` 另支持 `token` 查询参数。
- `requireAuth`（`security.requireAuth`，默认 false）开启后，除 `/api/v1/health` 和 `/api/v1/auth/bootstrap` 外的 `/api/v1/*` 路由需通过上述方式携带有效 token。
- `POST /api/v1/auth/bootstrap` 仅接受 `127.0.0.1`、`::1` 或 `localhost` 远端地址，其他来源返回 403；它返回一次性 bootstrap token 与会话 token，`POST /api/v1/auth/logout` 撤销会话 token。
- bootstrap token 在 `Auth::initialize` 时随机生成并只保存在内存；禁用鉴权时 `validate()` 对任何 token 返回 true，此时鉴权不提供保护。
- 代理入口 `/v1/*`、`/v1beta/*`、`/mcp` 使用本地 API Key，不使用上述管理 token。

## 6. 网络安全

- 默认只绑定 `127.0.0.1`，不对外暴露。
- 上游转发通过 WinHTTP；支持超时、连接超时、可选 TLS 校验开关、代理 URL。
- 流式传输保持 SSE 语义，不缓冲整包。

## 7. 数据与隐私

- 数据目录 `%APPDATA%\AgentLens`，仅当前用户可访问。
- 提供 `storage/purge`（需 `confirm:true`）与 `storage/prune`（按天数）清理。
- 备份文件同样位于用户数据目录。
- 支持便携模式（`portable.txt`）把数据放在程序目录，便于隔离/带走。

## 8. 合规与使用边界

- 仅用于**你拥有或已获授权**的 AI 应用调试、测试、研究。
- 拦截功能用于调试自己的 Agent 流量，不得用于未授权的第三方流量劫持。
- 请遵守所转发上游服务商的条款与当地法律。

## 9. 已知限制（如实标注）

- 默认 `requireAuth=false`，管理 API 无鉴权；即使开启，token 也只存内存、重启即变，进程重启后 UI 需重新 bootstrap。
- bootstrap 仅按远端地址字符串判断 loopback；不应把默认监听回环误认为可安全暴露到不可信网络。
- 脱敏为前向规则，历史捕获内容不回溯；`header`/`json_path` 是配置接受的 kind，当前规则执行路径不能证明任意路径/头规则完整生效。
- 转发使用原始鉴权头，脱敏只作用于持久化/展示/导出/日志副本；不要把脱敏理解为阻断敏感数据到达上游。
- 非 Windows 的密钥保护为混淆级，非强加密。
- 未实现硬件密钥库/系统凭据管理器集成。

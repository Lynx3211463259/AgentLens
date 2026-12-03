# AgentLens 测试指南

## 1. 测试分层

| 层 | 目标 | 位置 | 框架 / 入口 |
|----|------|------|------|
| 单元测试 | 各模块独立正确性 | `tests/unit/` | Catch2（`agentlens_tests.exe`），源码列表见 `CMakeLists.txt` |
| 集成测试 | 跨模块端到端管线 | `tests/integration/` | Catch2（`agentlens_integration_tests.exe`） |
| 端到端验证 | 真实进程 + mock 上游 + 真实 HTTP | `tests/e2e/` | Node 内置 test runner（`node --test tests/e2e`） |

## 2. 单元测试覆盖

`CMakeLists.txt` 的 `agentlens_tests` 目标列出 23 个 Catch2 单元测试源文件：

```text
test_main.cpp          test_json.cpp           test_parser.cpp
test_rules.cpp         test_analytics.cpp      test_mock.cpp
test_database.cpp      test_secret.cpp         test_state_machine.cpp
test_migrations.cpp    test_eventbus.cpp       test_notification_audit.cpp
test_config.cpp        test_diff.cpp           test_export.cpp
test_budget.cpp        test_health.cpp         test_schedule.cpp
test_otlp.cpp          test_masking.cpp        test_sessions.cpp
test_mcp.cpp           test_compression.cpp
```

覆盖模块包括 String/Json 工具、请求/响应解析（OpenAI/Anthropic/Gemini）、MCP 捕获、数据库与迁移、规则、Token/Cost 分析、上下文压缩、Mock、DPAPI 密钥、状态机、EventBus 与通知/审计、配置、diff、导出、预算、健康监控、调度、OTLP、可配置脱敏、会话分组。

运行（绝对路径按本项目 Windows 挂载点书写）：
```bash
cd /d/cc-haha/AgentLens
./release/agentlens_tests.exe
# 过滤示例： ./release/agentlens_tests.exe "[rules]"
```
当前实测结果：`All tests passed (484 assertions in 80 test cases)`。

## 3. 集成测试

`tests/integration/test_integration.cpp` 是唯一的集成测试源文件，包含 6 个 `TEST_CASE`：

1. Provider + Model CRUD 与密钥解密、模型解析
2. Mock 端到端管线：请求持久化（mocked/state）、响应、usage、trace span
3. 规则 block 端到端（返回 403，不转发）
4. 拦截 release 改包：请求被拦截并阻塞，改 body 后放行 → modified=true，生成版本
5. ScenarioRunner：对 mock 运行场景并统计 pass/fail
6. Mock 代理持久化响应头与请求中声明的工具定义

运行：
```bash
cd /d/cc-haha/AgentLens
./release/agentlens_integration_tests.exe
```
当前实测结果：`All tests passed (56 assertions in 6 test cases)`。

每个用例使用独立的临时数据库（`Env` fixture 打开 → 迁移 → 清理），互不干扰。

## 4. 端到端真实验证（Node test runner）

`tests/e2e/smoke.test.js` 使用 Node 内置 `node:test`，启动真实 `release/agentlens.exe` 进程与 `tests/mock_upstream.js` mock 上游，无需 npm 依赖。测试自动创建临时 portable 目录（写入 `portable.txt`、复制 exe 与 `frontend/dist/index.html`），为 AgentLens 与 mock 上游动态分配空闲端口，并在结束后终止子进程、删除临时目录。

9 个真实进程 E2E 场景：

1. health、Web UI 静态资源与 SPA fallback
2. JSON 与 SSE 代理转发，请求/响应落库
3. MCP JSON-RPC 以 `protocol=mcp` 捕获
4. search、audit、JSONL/HAR 导出读取真实捕获数据
5. replay 对原响应生成 diff
6. 预算规则持久化并出现在 status
7. schedule 持久化、手动运行与运行历史
8. 拦截 `review_all` 下 reject 的请求未到达上游
9. 注入上游故障后 provider failover 绕开故障节点

运行：
```bash
cd /d/cc-haha/AgentLens
node --test tests/e2e
```
当前实测结果：`tests 9, pass 9, fail 0`。

## 5. 构建与回归命令

前端类型检查与构建：
```bash
cd frontend && npm run typecheck && npm run build
```

后端增量构建（需已配置 `build` 且开启 `AGENTLENS_BUILD_TESTS=ON`）：
```bash
"/c/Program Files/CMake/bin/cmake" --build build -j 4
```

完整回归（在仓库根目录执行）：
```bash
cd /d/cc-haha/AgentLens && ./release/agentlens_tests.exe && ./release/agentlens_integration_tests.exe
node --test tests/e2e
```

一键完整构建（frontend build + CMake configure/build with tests）：
```bash
bash scripts/build.sh
```

## 6. 测试设计原则

- 集成测试使用真实 SQLite（临时文件）而非 mock，避免 mock/prod 差异。
- E2E 使用真实进程、真实 HTTP 与 mock 上游；临时 portable 目录与动态端口避免污染开发数据或与其他测试抢端口。
- 拦截测试用独立 worker 线程 + 轮询 pending 队列，避免竞态；并验证被 reject 的请求确实没有转发到上游。
- 每个 fixture 自清理临时数据库（含 `-wal`/`-shm`）；E2E 在 `after()` 中终止子进程并递归删除临时目录。

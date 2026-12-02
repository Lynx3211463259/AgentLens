# AgentLens 构建指南

## 1. 环境要求

| 工具 | 版本 | 说明 |
|------|------|------|
| MinGW-w64 GCC | 13.2.0（x86_64, posix-seh） | **必须**支持 `std::thread`（posix 线程模型）。默认 PATH 中的 win32 版 GCC 8.1 不可用 |
| CMake | ≥ 3.16（实测 4.4.4） | |
| Node.js | ≥ 18（实测 v26.13.0） | 仅构建前端需要 |
| npm | 随 Node | 建议使用 `https://registry.npmmirror.com` |
| 7-Zip | 任意较新版 | 仅打包便携版需要 |

> Windows 10/11 x64。

## 2. 第三方依赖（已随仓库提供，位于 `third_party/`）

| 依赖 | 版本 | 用途 |
|------|------|------|
| nlohmann/json | 3.11.3 | JSON（header-only） |
| Catch2 | 2.13.10 | 测试框架（header-only） |
| cpp-httplib | 0.15.3 | HTTP 服务（header-only） |
| SQLite | 3.38.2 amalgamation | 数据库 |

无需联网下载即可构建。

## 3. 构建前端

```bash
cd frontend
npm install            # 首次；建议先设置镜像：
# npm config set registry https://registry.npmmirror.com
npm run build          # 产物在 frontend/dist/
```

可选：类型检查 `npm run typecheck`（`tsc --noEmit`）。

## 4. 构建后端

确保 CMake 使用正确的编译器：

```bash
cd /d/cc-haha/AgentLens
"/c/Program Files/CMake/bin/cmake" -S . -B build \
  -G "MinGW Makefiles" \
  -DCMAKE_C_COMPILER=/c/toolchain/mingw64/bin/gcc.exe \
  -DCMAKE_CXX_COMPILER=/c/toolchain/mingw64/bin/g++.exe \
  -DAGENTLENS_BUILD_TESTS=ON
"/c/Program Files/CMake/bin/cmake" --build build -j 4
```

> 若 `build/` 已配置过，直接执行 `--build` 即可。
> **重新链接前务必先结束正在运行的 `agentlens.exe`**（否则 Windows 会报 Permission denied）。

产物：

```
release/agentlens.exe                    # 主程序（静态链接）
release/agentlens_tests.exe              # 单元测试
release/agentlens_integration_tests.exe  # 集成测试
release/web/                             # 前端静态资源（自动从 frontend/dist 复制）
```

## 5. 运行

```bash
./release/agentlens.exe                  # 默认 127.0.0.1:8080，自动打开浏览器
./release/agentlens.exe --port 9000 --no-open
```

CLI 参数：

| 参数 | 说明 |
|------|------|
| `--port N` | 代理/管理端口 |
| `--host H` | 绑定地址（默认 127.0.0.1） |
| `--no-open` | 不自动打开浏览器 |
| `--version` / `-v` | 版本 |
| `--help` / `-h` | 帮助 |

## 6. 构建常见问题

- **链接报 Permission denied**：`agentlens.exe` 正在运行，先结束进程。
- **`std::thread` 相关链接错误**：编译器不是 posix 线程模型，请使用 `/c/toolchain/mingw64`。
- **前端页面空白**：确认 `frontend/dist/` 已构建，且 `release/web/` 下有 `index.html` 与 `assets/`。
- **端口占用**：换 `--port`。

## 7. 打包

见 [scripts/](../../scripts/) 与 `release/`，或参考 [DEVELOPMENT_STATUS.md](../DEVELOPMENT_STATUS.md) 的打包步骤：

- 便携版：exe + web/ 资源 + `portable.txt`，用 7-Zip 打成 `release/AgentLens-portable.zip`。
- 安装版：NSIS 图形安装向导 `release/installer/AgentLens-Setup-1.0.0.exe`。

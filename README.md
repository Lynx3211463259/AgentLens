# AgentLens — local API inspection for AI agents

AgentLens is a local-first desktop tool for inspecting, intercepting, editing, replaying and experimenting with AI Agent / LLM API traffic. It runs a local HTTP proxy that you explicitly point your Agent at; it does not perform unauthorised TLS interception of other applications.

## Status

- C++17 backend + React 18 / TypeScript / Vite 5 web UI + SQLite 3.
- Windows 10/11 x64, single statically linked `agentlens.exe`, no Node.js or Python required at runtime.
- 28 UI pages / 29 routes covering proxy capture, interception, rules, mock, replay, diff, search, export, analytics, audit and settings.
- Real process E2E tests cover proxy forwarding, JSON/SSE, MCP capture, interception, replay, export, budget, schedules and failover.

## Download

Latest release: https://github.com/Lynx3211463259/AgentLens/releases/latest

## Quick start

```bash
agentlens.exe                 # listens on http://127.0.0.1:8080 by default
agentlens.exe --port 9000 --no-open
```

1. Open `http://127.0.0.1:8080` and read the local API key printed by the console.
2. Configure a real provider under **Providers / Models**, or enable a Mock scenario.
3. Point your Agent base URL to `http://127.0.0.1:8080/v1` and use the generated local key.

Local proxy keys are independent of real provider keys. Provider keys are stored encrypted with Windows DPAPI; local keys are stored as hashes.

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Build](docs/BUILD.md)
- [Installation](docs/INSTALLATION.md)
- [Configuration](docs/CONFIGURATION.md)
- [HTTP API](docs/API.md)
- [Database](docs/DATABASE.md)
- [Security](docs/SECURITY.md)
- [Testing](docs/TESTING.md)
- [Troubleshooting](docs/TROUBLESHOOTING.md)
- [Roadmap](docs/ROADMAP.md)
- [Development status](DEVELOPMENT_STATUS.md)

## Build from source

```bash
cd frontend && npm ci && npm run build && cd ..
cmake -S . -B build -DAGENTLENS_BUILD_TESTS=ON
cmake --build build -j 4
ctest --test-dir build --output-on-failure
bash scripts/package.sh
```

Requires CMake >= 3.16, MinGW-w64 GCC 13.2 (or another C++17 compiler), Node.js >= 18 and npm.

## Security and privacy

The proxy listens on `127.0.0.1` by default. Only traffic explicitly sent to it is captured. Sensitive headers and keys are filtered from stored data, logs, exports and OTLP output. Never enter real provider keys into an untrusted environment. Report vulnerabilities privately through GitHub Security Advisories, not public issues.

## License

No license has been granted yet. All rights reserved by the repository owner. See [LICENSE_STATUS.md](LICENSE_STATUS.md).

## Feedback

Bug reports, feature requests and discussions are welcome via GitHub Issues and Discussions.

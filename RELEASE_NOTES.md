# AgentLens v1.0.0

A local-first API inspection, interception, debugging, replay, and experimentation platform for AI agents and LLM providers.

## Highlights

First public release of the C++17 backend, React web UI and SQLite storage.

## Features

- Local HTTP proxy for explicitly configured Agent traffic.
- Request/response capture including SSE streaming and tool calls.
- Blocking interception, rules, mock scenarios, replay and diff.
- Provider/model management with DPAPI-encrypted keys.
- Search, export, analytics, tracing, audit, budgets, schedules and health monitoring.

## Downloads

| File | Description |
|---|---|
| AgentLens-v1.0.0-windows-x64-portable.zip | Windows x64 portable version |
| AgentLens-v1.0.0-windows-x64-setup.exe | Windows x64 NSIS installer |
| SHA256SUMS.txt | SHA256 checksums |

## System Requirements

Windows 10/11 x64. No Node.js or Python runtime is required.

## Known Issues

- Management API authentication is disabled by default on loopback.
- Masking rules are forward-only.
- Windows x64 only; other platforms have not received release-level validation.

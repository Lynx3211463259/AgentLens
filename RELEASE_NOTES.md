# AgentLens v1.1.0

A local-first API inspection, interception, debugging, replay, and experimentation platform for AI agents and LLM providers.

## Highlights

v1.1.0 rewrites the entire web UI on top of the existing backend: a new workspace shell, design system, icon set and navigation, with every page and API preserved.

## Features

- Local HTTP proxy for explicitly configured Agent traffic.
- Request/response capture including SSE streaming and tool calls.
- Blocking interception, rules, mock scenarios, replay and diff.
- Provider/model management with DPAPI-encrypted keys.
- Search, export, analytics, tracing, audit, budgets, schedules and health monitoring.

## What changed in 1.1.0

- New neutral, high-contrast workspace UI across all 28 pages and 29 routes.
- Fixed sidebar with grouped navigation, breadcrumb topbar and connection status.
- Unified SVG icon set replacing the previous Unicode glyphs.
- Working command palette (Ctrl/Cmd + K) for page navigation.
- Responsive mobile drawer navigation and header language switcher.
- Dialogs now support Escape, initial focus, focus trapping and focus restoration.
- No backend API or payload changes.

## Downloads

| File | Description |
|---|---|
| AgentLens-v1.1.0-windows-x64-portable.zip | Windows x64 portable version |
| AgentLens-v1.1.0-windows-x64-setup.exe | Windows x64 NSIS installer |
| SHA256SUMS.txt | SHA256 checksums |

## System Requirements

Windows 10/11 x64. No Node.js or Python runtime is required.

## Known Issues

- Management API authentication is disabled by default on loopback.
- Masking rules are forward-only.
- Windows x64 only; other platforms have not received release-level validation.

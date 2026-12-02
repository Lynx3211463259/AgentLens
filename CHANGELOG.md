# Changelog

All notable changes to this project are documented here.

## 1.0.0

### Added

- C++17 local HTTP proxy, request/response capture, interception, rules, provider routing, mock, replay, diff, search, export, analytics, tracing, audit, budget, schedules and health monitoring.
- React + TypeScript web UI with 28 pages / 29 routes, Chinese/English switching and offline static assets.
- SQLite schema migrations, local key hashing and DPAPI-encrypted provider keys.
- Catch2 unit/integration tests, Node E2E tests against a real process, portable zip and NSIS installer packaging.

### Known issues

- The local management API is unauthenticated by default; only bind to `127.0.0.1` unless you configure authentication.
- Sensitive filtering is forward-only; existing records are not rewritten when rules change.
- Non-Windows builds have weaker secret protection than Windows DPAPI.
- Windows x64 is the only platform validated for release.

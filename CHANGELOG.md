# Changelog

All notable changes to this project are documented here.

## 1.2.0

### Changed

- Replaced all native `<select>` dropdowns across 16 web pages with a unified custom `Select` control matching the `ui-moments` neutral design language.
- The new control renders its popup in a portal, positions it within the viewport, supports keyboard navigation and exposes combobox/listbox ARIA roles; existing values, options and `onChange` contracts are preserved.

## 1.1.0

### Changed

- Rewrote the entire web UI shell and design system to a neutral, high-contrast workspace style: fixed sidebar, breadcrumb topbar, compact data tables, refined form controls, dialogs and toasts.
- Added a unified SVG icon set, replacing the previous ad-hoc Unicode glyphs across all navigation entries and pages.
- Added a working command palette (Ctrl/Cmd + K) for page navigation, a responsive mobile drawer navigation, and a header language switcher with connection status.
- Improved dialog behavior with Escape handling, initial focus, focus trapping and focus restoration.

### Added

- Automated release workflow now derives asset names from a single `APP_VERSION` value.

### Notes

- All 28 pages, 29 routes, backend APIs and payload shapes are unchanged; only the presentation layer was rewritten.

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

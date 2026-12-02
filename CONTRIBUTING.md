# Contributing

## Issues

Use the Bug Report or Feature Request templates. Never paste API keys, access tokens or private request payloads into public issues.

## Pull requests

1. Fork or branch from `main`.
2. Keep changes focused; explain the motivation in the PR description.
3. Run frontend typecheck/build, CMake build, CTest and E2E tests before requesting review.
4. Use clear commit messages in the form `area: short imperative summary`.
5. Squash merge is preferred; update docs when behavior changes.

## Development environment

- Windows 10/11 x64, CMake >= 3.16, MinGW-w64 GCC 13.2, Node.js >= 18, npm.
- `cmake -S . -B build -DAGENTLENS_BUILD_TESTS=ON` then `cmake --build build -j 4`.
- `npm ci && npm run typecheck && npm run build` in `frontend/`.

## Code style

Follow the existing C++17 and TypeScript conventions. No secrets or personal data in source, fixtures or logs.

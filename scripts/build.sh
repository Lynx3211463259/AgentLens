#!/usr/bin/env bash
# Full build: frontend + backend (Release) with tests.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CMAKE="/c/Program Files/CMake/bin/cmake"

echo "== [1/2] frontend =="
cd "$ROOT/frontend"
[ -d node_modules ] || npm install
npm run build

echo "== [2/2] backend =="
cd "$ROOT"
taskkill //F //IM agentlens.exe 2>/dev/null || true
"$CMAKE" -S . -B build -DAGENTLENS_BUILD_TESTS=ON
"$CMAKE" --build build -j 4

echo "build done -> $ROOT/release/agentlens.exe"

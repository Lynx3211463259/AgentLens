#!/usr/bin/env bash
# Build AgentLens release artifacts (portable + installer) under <root>/release.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
RELEASE="$ROOT/release"
SEVENZIP="/c/Program Files/7-Zip/7z.exe"

echo "== AgentLens packaging =="
echo "root: $ROOT"
echo "release: $RELEASE"

if [ ! -f "$RELEASE/agentlens.exe" ]; then
  echo "ERROR: $RELEASE/agentlens.exe not found. Build first (see docs/BUILD.md)." >&2
  exit 1
fi

if [ ! -f "$ROOT/frontend/dist/index.html" ]; then
  echo "ERROR: frontend/dist not built. Run 'cd frontend && npm run build'." >&2
  exit 1
fi

mkdir -p "$RELEASE"
rm -rf "$RELEASE/AgentLens-portable" "$RELEASE/AgentLens-portable.zip" "$RELEASE/installer"
mkdir -p "$RELEASE/AgentLens-portable/web"

# --- Portable layout ---
cp "$RELEASE/agentlens.exe" "$RELEASE/AgentLens-portable/"
cp -r "$ROOT/frontend/dist/." "$RELEASE/AgentLens-portable/web/"
# portable marker => data stored next to the exe under ./data
: > "$RELEASE/AgentLens-portable/portable.txt"

cp "$ROOT/README.md" "$RELEASE/AgentLens-portable/" 2>/dev/null || true
cp -r "$ROOT/docs" "$RELEASE/AgentLens-portable/docs" 2>/dev/null || true

# --- Zip portable ---
if [ -f "$SEVENZIP" ]; then
  ( cd "$RELEASE" && "$SEVENZIP" a -tzip "AgentLens-portable.zip" "AgentLens-portable" >/dev/null )
  echo "portable zip: $RELEASE/AgentLens-portable.zip"
else
  echo "7-Zip not found; skipped zip."
fi

# --- Installer layout (NSIS-style folder with uninstaller marker) ---
mkdir -p "$RELEASE/installer/app"
cp -r "$RELEASE/AgentLens-portable/." "$RELEASE/installer/app/"
# Installed version must NOT be portable: data goes to %APPDATA%\AgentLens.
rm -f "$RELEASE/installer/app/portable.txt"

# --- GUI EXE installer (NSIS) ---
# Build from the staged app; fails the package step if NSIS is unavailable so
# the installer is never silently omitted from a release.
bash "$ROOT/scripts/build_installer.sh"

echo "done."
ls -la "$RELEASE"

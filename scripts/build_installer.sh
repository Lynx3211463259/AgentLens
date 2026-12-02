#!/usr/bin/env bash
# Build the NSIS EXE installer from the staged release/installer/app files.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NSIS="$ROOT/tools/nsis/nsis-3.11/Bin/makensis.exe"
SCRIPT="$ROOT/scripts/installer/agentlens.nsi"
INSTALLER_DIR="$ROOT/release/installer"

if [ ! -f "$NSIS" ]; then
  echo "ERROR: NSIS not found at $NSIS" >&2
  exit 1
fi
if [ ! -f "$SCRIPT" ]; then
  echo "ERROR: NSIS script not found at $SCRIPT" >&2
  exit 1
fi
if [ ! -f "$INSTALLER_DIR/app/agentlens.exe" ]; then
  echo "ERROR: staged app not found. Run scripts/package.sh first." >&2
  exit 1
fi

echo "== Building AgentLens EXE installer =="
# makensis must run from the project root: the .nsi references
# release/installer/app/* and resources/agentlens.ico with project-relative paths.
# //NOCD prevents MSYS from rewriting /NOCD into a Unix path.
cd "$ROOT"
"$NSIS" //NOCD "$SCRIPT"

OUT="$ROOT/AgentLens-Setup-1.0.0.exe"
if [ ! -f "$OUT" ]; then
  echo "ERROR: installer was not produced at $OUT" >&2
  exit 1
fi
mkdir -p "$INSTALLER_DIR"
mv -f "$OUT" "$INSTALLER_DIR/AgentLens-Setup-1.0.0.exe"
echo "installer: $INSTALLER_DIR/AgentLens-Setup-1.0.0.exe"

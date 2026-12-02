# Installation

AgentLens 1.0.0 currently supports Windows 10/11 x64.

## Portable version

1. Download `AgentLens-v1.0.0-windows-x64-portable.zip` from the latest release.
2. Extract it to a writable folder.
3. Run `agentlens.exe`.
4. Open `http://127.0.0.1:8080` in your browser.

The `portable.txt` marker stores application data next to the executable. Delete it only if you prefer `%APPDATA%\AgentLens`.

## Installer

Run `AgentLens-v1.0.0-windows-x64-setup.exe`. The installer is per-user and does not require administrator rights. Choose Start Menu and desktop shortcuts during setup. Uninstall from Settings or the Start Menu entry; application data in `%APPDATA%\AgentLens` is retained by default.

## First run

1. Read the generated local API key in the console.
2. Configure a provider under **Providers / Models**, or enable a mock scenario.
3. Point your Agent base URL to `http://127.0.0.1:8080/v1` and use the local key.

No Node.js, Python or browser installation is required at runtime; the web UI is bundled in the executable package.

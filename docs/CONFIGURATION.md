# Configuration

There is no required `.env` file. Configuration is stored in the application data directory and editable through the Settings page.

## Defaults

| Item | Value |
|---|---|
| Proxy / web UI | `http://127.0.0.1:8080` |
| Agent API base URL | `http://127.0.0.1:8080/v1` |
| CLI port override | `agentlens.exe --port 9000 --no-open` |
| Management API | `/api/v1` on the same local server |
| Database | `%APPDATA%\AgentLens\agentlens.db` (or next to exe in portable mode) |
| Provider keys | Encrypted with Windows DPAPI |
| Local proxy keys | SHA-256 hashes only |

## Environment and runtime files

- `portable.txt` next to `agentlens.exe` selects portable data storage.
- `agentlens.session` in browser localStorage holds the temporary management session token.
- `agentlens.lang` in browser localStorage selects UI language.

Do not commit `.env`, databases, logs, keys or user data to source control. Use `.env.example` only as a placeholder reference.

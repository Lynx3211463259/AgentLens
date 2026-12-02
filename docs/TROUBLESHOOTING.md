# Troubleshooting

## Port 8080 is in use

The program can fall back to a system-assigned temporary port. Check the console output for the active address, or start with `agentlens.exe --port 9000 --no-open`. The configured port is not overwritten.

## The UI opens but the dashboard is empty

Check the connection badge in the top bar. The backend serves the static UI and `/api/v1` from the same process. If the badge is red, restart the executable and check local firewall or proxy settings.

## Requests are not captured

Point the Agent API base URL explicitly to `http://127.0.0.1:8080/v1` and use the generated local key. AgentLens does not intercept traffic that was not sent to its proxy.

## Provider requests fail

Confirm the provider endpoint and key in **Providers / Models**, then inspect **Health** for probe results and failover entries. Use a mock scenario to isolate local proxy behaviour from upstream credentials.

## Sensitive data appears in a record

Masking rules apply forward from the time they are configured. Delete old records under **Storage** or **Requests** after updating rules.

## Windows Defender or antivirus blocks the executable

The release executable is a statically linked MinGW-w64 binary and is not code-signed. Verify the SHA256 checksum from the release page before allowing it.

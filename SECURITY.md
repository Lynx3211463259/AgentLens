# Security Policy

Do not report unfixed vulnerabilities in public issues. Use GitHub Private Vulnerability Reporting / Security Advisories for this repository.

## Key handling

- Local proxy keys and provider keys are deliberately separate.
- Local keys are stored as SHA-256 hashes.
- Provider keys are encrypted with Windows DPAPI before storage.
- Never commit API keys, tokens, passwords, cookies, private databases or user data.

## Data handling

Captured requests and responses are stored locally in SQLite. Sensitive fields are filtered from stored copies, logs, exports and OTLP output, but filtering is forward-only. Forwarded traffic retains original authorization headers by design; only locally stored/displayed copies are masked.

## Network

The proxy binds to `127.0.0.1` by default. AgentLens only handles traffic explicitly sent to the configured local proxy. It does not install root certificates or perform undisclosed TLS man-in-the-middle interception.

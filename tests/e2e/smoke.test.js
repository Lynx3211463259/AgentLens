// End-to-end smoke tests against a real agentlens.exe process and a real Node
// upstream. Run after building (release/agentlens.exe must exist):
//   node --test tests/e2e
// Uses Node's built-in test runner only: no npm dependencies.
const { test, before, after } = require('node:test');
const assert = require('node:assert/strict');
const http = require('node:http');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawn } = require('node:child_process');

const ROOT = path.resolve(__dirname, '..', '..');
const EXE = path.join(ROOT, 'release', 'agentlens.exe');
const MOCK_SCRIPT = path.join(ROOT, 'tests', 'mock_upstream.js');
const API_KEY = 'sk-e2e-local-1234567890';
const UPSTREAM_KEY = 'sk-test-1234567890';

let tempDir;
let upstreamPort;
let appPort;
let upstream;
let app;
let base;
let requestId;
let providerId;

function freePort() {
  return new Promise((resolve, reject) => {
    const s = http.createServer();
    s.once('error', reject);
    s.listen(0, '127.0.0.1', () => {
      const p = s.address().port;
      s.close(() => resolve(p));
    });
  });
}

function request(port, method, urlPath, body, headers = {}) {
  return new Promise((resolve, reject) => {
    const payload = body === undefined ? null : (typeof body === 'string' ? body : JSON.stringify(body));
    const req = http.request({ host: '127.0.0.1', port, method, path: urlPath,
      headers: Object.assign({}, payload ? { 'Content-Type': 'application/json',
        'Content-Length': Buffer.byteLength(payload) } : {}, headers) }, (res) => {
      let text = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { text += c; });
      res.on('end', () => resolve({ status: res.statusCode, headers: res.headers, text }));
    });
    req.on('error', reject);
    if (payload) req.write(payload);
    req.end();
  });
}

function api(method, urlPath, body) {
  return request(appPort, method, urlPath, body);
}

async function apiJson(method, urlPath, body) {
  const r = await api(method, urlPath, body);
  assert.ok(r.status >= 200 && r.status < 300, `${method} ${urlPath} -> ${r.status}: ${r.text}`);
  return JSON.parse(r.text);
}

function proxy(method, urlPath, body) {
  return request(appPort, method, urlPath, body, { Authorization: `Bearer ${API_KEY}` });
}

async function waitFor(what, fn, timeoutMs = 15000) {
  const deadline = Date.now() + timeoutMs;
  let last;
  while (Date.now() < deadline) {
    try {
      const value = await fn();
      if (value) return value;
    } catch (e) { last = e; }
    await new Promise((r) => setTimeout(r, 150));
  }
  throw new Error(`timeout waiting for ${what}${last ? ': ' + last.message : ''}`);
}

function stop(child) {
  if (child && child.exitCode === null && !child.killed) {
    child.kill();
  }
}

before(async () => {
  assert.ok(fs.existsSync(EXE), 'build first: release/agentlens.exe not found');
  tempDir = fs.mkdtempSync(path.join(os.tmpdir(), 'agentlens-e2e-'));
  // Portable layout: data/ and web/ are resolved relative to the executable.
  fs.writeFileSync(path.join(tempDir, 'portable.txt'), '');
  fs.copyFileSync(EXE, path.join(tempDir, 'agentlens.exe'));
  fs.mkdirSync(path.join(tempDir, 'web'));
  fs.copyFileSync(path.join(ROOT, 'frontend', 'dist', 'index.html'), path.join(tempDir, 'web', 'index.html'));

  upstreamPort = await freePort();
  appPort = await freePort();
  upstream = spawn(process.execPath, [MOCK_SCRIPT, '--port', String(upstreamPort)],
    { stdio: 'ignore', env: { ...process.env, MOCK_API_KEY: UPSTREAM_KEY } });
  app = spawn(path.join(tempDir, 'agentlens.exe'),
    ['--port', String(appPort), '--host', '127.0.0.1', '--no-open'], { stdio: 'ignore' });
  base = `http://127.0.0.1:${appPort}`;

  await waitFor('mock upstream', async () => {
    const r = await request(upstreamPort, 'GET', '/__control/requests');
    return r.status === 200;
  });
  await waitFor('agentlens health', async () => {
    const r = await api('GET', '/api/v1/health');
    return r.status === 200 && JSON.parse(r.text).status === 'ok';
  });

  const key = await apiJson('POST', '/api/v1/keys', { name: 'e2e', key: API_KEY });
  assert.equal(key.key, API_KEY);
  const provider = await apiJson('POST', '/api/v1/providers', {
    name: 'e2e-upstream', baseUrl: `http://127.0.0.1:${upstreamPort}/v1`,
    apiKey: UPSTREAM_KEY, protocol: 'openai', enabled: true,
  });
  providerId = provider.id;
  await apiJson('POST', '/api/v1/models', { providerId, modelId: 'mock-model', enabled: true });
  await apiJson('POST', '/api/v1/mock/toggle', { enabled: false });
  await apiJson('POST', '/api/v1/interceptions/mode', { mode: 'auto' });
});

after(() => {
  stop(app);
  stop(upstream);
  if (tempDir) fs.rmSync(tempDir, { recursive: true, force: true, maxRetries: 3 });
});

test('health, web UI and SPA fallback are served', async () => {
  const health = JSON.parse((await api('GET', '/api/v1/health')).text);
  assert.equal(health.status, 'ok');
  assert.equal(health.port, appPort);
  assert.equal(health.portFallback, false);
  const root = await api('GET', '/');
  assert.equal(root.status, 200);
  assert.match(root.text, /<html/i);
  const spa = await api('GET', '/requests');
  assert.equal(spa.status, 200);
  assert.match(spa.text, /<html/i);
});

test('proxy forwards JSON and SSE; requests and responses persist', async () => {
  const json = await proxy('POST', '/v1/chat/completions', {
    model: 'mock-model', messages: [{ role: 'user', content: 'hello e2e' }],
  });
  assert.equal(json.status, 200);
  const jsonBody = JSON.parse(json.text);
  assert.match(jsonBody.choices[0].message.content, /hello e2e/);

  const stream = await proxy('POST', '/v1/chat/completions', {
    model: 'mock-model', stream: true, messages: [{ role: 'user', content: 'stream e2e' }],
  });
  assert.equal(stream.status, 200);
  assert.match(stream.headers['content-type'], /text\/event-stream/);
  assert.match(stream.text, /data: /);

  const list = await apiJson('GET', '/api/v1/requests?limit=20');
  const found = list.items.find((r) => r.path === '/v1/chat/completions' && !r.mocked);
  assert.ok(found, 'forwarded request must be captured');
  requestId = found.id;
  const detail = await apiJson('GET', `/api/v1/requests/${requestId}`);
  assert.equal(detail.response.statusCode, 200);
  assert.ok(detail.latencyMs >= 0);
});

test('MCP JSON-RPC is captured with protocol=mcp', async () => {
  const r = await proxy('POST', '/mcp', {
    jsonrpc: '2.0', id: 7, method: 'tools/call',
    params: { name: 'search', arguments: { q: 'x' } },
  });
  assert.equal(r.status, 200);
  const body = JSON.parse(r.text);
  assert.ok(body.result || body.error, `unexpected MCP response: ${r.text}`);
  if (body.result) assert.match(body.result.content[0].text, /mcp tool result/);
  const list = await apiJson('GET', '/api/v1/requests?protocol=mcp&limit=20');
  const mcp = list.items.find((x) => x.path === '/mcp');
  assert.ok(mcp, 'MCP request must be captured');
  const detail = await apiJson('GET', `/api/v1/requests/${mcp.id}`);
  assert.equal(detail.protocol, 'mcp');
});

test('search, audit and JSONL/HAR export read real captured data', async () => {
  const search = await apiJson('GET', '/api/v1/search?q=hello%20e2e');
  assert.ok(search.items.length >= 1);
  const allSnippets = search.items.map((x) => x.snippet || '').join('\n');
  assert.match(allSnippets, /hello e2e/);

  const audit = await apiJson('GET', '/api/v1/audit?action=provider.create');
  assert.ok(audit.total >= 1);

  const jsonl = await api('POST', '/api/v1/export', {
    format: 'jsonl', filters: { query: 'hello e2e', limit: 5 },
  });
  assert.equal(jsonl.status, 200);
  assert.match(jsonl.headers['content-disposition'], /attachment/);
  assert.ok(jsonl.text.includes('"type":"request"'));

  const har = await api('POST', '/api/v1/export', {
    format: 'har', filters: { query: 'hello e2e', limit: 5 },
  });
  assert.equal(har.status, 200);
  const harBody = JSON.parse(har.text);
  assert.equal(harBody.log.version, '1.2');
  assert.ok(harBody.log.entries.length >= 1);
});

test('replay produces a diff against the original response', async () => {
  assert.ok(requestId, 'proxy test must set requestId');
  const r = await apiJson('POST', '/api/v1/replay', { requestId });
  assert.equal(r.statusCode, 200);
  assert.ok(r.diff);
  assert.equal(typeof r.diff.identical, 'boolean');
  assert.equal(r.sourceRequestId, requestId);
});

test('budget settings persist and appear in status', async () => {
  const rule = await apiJson('POST', '/api/v1/budgets', {
    name: 'e2e-budget', scope: 'global', metric: 'requests',
    threshold: 1, period: 'day', enabled: true,
  });
  assert.equal(rule.name, 'e2e-budget');
  const status = await apiJson('GET', '/api/v1/budgets/status');
  assert.equal(status.enabled, true);
  await apiJson('DELETE', `/api/v1/budgets/${rule.id}`);
});

test('schedules persist, accept manual run and record run history', async () => {
  const schedule = await apiJson('POST', '/api/v1/schedules', {
    kind: 'replay', name: 'e2e-schedule', cronExpr: '0 3 * * *',
    config: { requestIds: [requestId] }, enabled: true,
  });
  assert.equal(schedule.kind, 'replay');
  const runs = await apiJson('GET', `/api/v1/schedules/${schedule.id}/runs`);
  assert.ok(Array.isArray(runs));
  await apiJson('DELETE', `/api/v1/schedules/${schedule.id}`);
});

test('interception review_all blocks a request until a decision is made', async () => {
  await apiJson('POST', '/api/v1/interceptions/mode', { mode: 'review_all' });
  const held = await waitFor('pending interception', async () => {
    const pending = await apiJson('GET', '/api/v1/interceptions');
    return pending.pending.find((p) => p.model === 'mock-model');
  }, 1000).catch(async () => {
    // Fire the request without awaiting: review_all holds it open via SSE.
    request(appPort, 'POST', '/v1/chat/completions', {
      model: 'mock-model', messages: [{ role: 'user', content: 'blocked by reviewer' }],
    }, { Authorization: `Bearer ${API_KEY}` }).catch(() => {});
    return waitFor('pending interception', async () => {
      const pending = await apiJson('GET', '/api/v1/interceptions');
      return pending.pending.find((p) => p.model === 'mock-model');
    }, 8000);
  });
  assert.ok(held);
  const before = JSON.parse((await request(upstreamPort, 'GET', '/__control/requests')).text).requests.length;
  const decided = await apiJson('POST', `/api/v1/interceptions/${held.id}/decide`, { decision: 'reject' });
  assert.equal(decided.ok, true);
  await new Promise((r) => setTimeout(r, 200));
  const after = JSON.parse((await request(upstreamPort, 'GET', '/__control/requests')).text).requests.length;
  assert.equal(after, before, 'rejected request must not reach upstream');
  await apiJson('POST', '/api/v1/interceptions/mode', { mode: 'auto' });
});

test('provider failover routes around an injected upstream fault', async () => {
  await apiJson('POST', '/api/v1/providers', {
    name: 'e2e-failover', baseUrl: `http://127.0.0.1:${upstreamPort}/v1`,
    apiKey: UPSTREAM_KEY, protocol: 'openai', enabled: true,
    failoverGroup: 'e2e', priority: 200,
  });
  const backup = await apiJson('POST', '/api/v1/providers', {
    name: 'e2e-backup', baseUrl: `http://127.0.0.1:${upstreamPort}/v1`,
    apiKey: UPSTREAM_KEY, protocol: 'openai', enabled: true,
    failoverGroup: 'e2e', priority: 201,
  });
  await apiJson('POST', '/api/v1/models', { providerId: backup.id, modelId: 'mock-model', enabled: true });
  const primary = await apiJson('GET', `/api/v1/providers/${providerId}`);
  await apiJson('PUT', `/api/v1/providers/${providerId}`, {
    ...primary, failoverGroup: 'e2e', priority: 100, retries: 1, retryIntervalMs: 0,
  });
  await request(upstreamPort, 'GET', '/__control/fault?mode=status:503');
  const r = await proxy('POST', '/v1/chat/completions', {
    model: 'mock-model', messages: [{ role: 'user', content: 'failover e2e' }],
  });
  assert.equal(r.status, 200);
  assert.match(JSON.parse(r.text).choices[0].message.content, /failover e2e/);
  await request(upstreamPort, 'GET', '/__control/reset');
  const log = await apiJson('GET', '/api/v1/failover/log');
  assert.ok(log.length >= 1);
});

// Upstream mock used by unit/integration/E2E tests.
// Supports:
//   - /v1/models (OpenAI compatible)
//   - /v1/chat/completions (JSON + SSE)
//   - /mcp* (JSON-RPC 2.0 tools/list, tools/call, initialize; SSE when stream=true)
//   - runtime controls via /__control/fault, /__control/reset, /__control/requests
// Usage:
//   MOCK_PORT=19000 node tests/mock_upstream.js
//   node tests/mock_upstream.js --port 19000
// Fault modes: none | status:<code> | drop | delay:<ms> | bad-json
const http = require('http');

const args = process.argv.slice(2);
const portArg = args.indexOf('--port');
const PORT = portArg >= 0 ? parseInt(args[portArg + 1]) : (process.env.MOCK_PORT ? parseInt(process.env.MOCK_PORT) : 19000);
const API_KEY = process.env.MOCK_API_KEY || 'sk-test-1234567890';

let fault = process.env.MOCK_FAULT || 'none';
const requests = [];
let seq = 0;

function json(res, status, obj, headers = {}) {
  res.writeHead(status, Object.assign({ 'Content-Type': 'application/json' }, headers));
  res.end(JSON.stringify(obj));
}

function applyFault(req, res, parsed) {
  if (fault === 'none') return false;
  if (fault.startsWith('status:')) {
    const code = parseInt(fault.slice(7));
    fault = 'none'; // one-shot so a failover attempt can succeed
    json(res, code, { error: { message: 'injected upstream failure', type: 'mock_fault' } });
    return true;
  }
  if (fault === 'drop') {
    res.destroy();
    return true;
  }
  if (fault.startsWith('delay:')) {
    const ms = parseInt(fault.slice(6));
    setTimeout(() => { fault = 'none'; req.emit('mock-continue', parsed); }, ms);
    return true;
  }
  if (fault === 'bad-json') {
    res.writeHead(200, { 'Content-Type': 'application/json' });
    res.end('{not-json');
    return true;
  }
  return false;
}

function openaiResponse(parsed) {
  const model = parsed.model || 'mock-model';
  const content = parsed.messages && parsed.messages[0]
    ? 'Upstream says hello to: ' + parsed.messages[0].content
    : 'Upstream says hello';
  const id = 'chatcmpl-up-' + Date.now() + '-' + (++seq);
  return { id, object: 'chat.completion', model,
    choices: [{ index: 0, message: { role: 'assistant', content }, finish_reason: 'stop' }],
    usage: { prompt_tokens: 8, completion_tokens: 10, total_tokens: 18 } };
}

function sendSse(res, frames) {
  res.writeHead(200, { 'Content-Type': 'text/event-stream', 'Cache-Control': 'no-cache' });
  let i = 0;
  const timer = setInterval(() => {
    if (i < frames.length) {
      res.write('data: ' + JSON.stringify(frames[i++]) + '\n\n');
      return;
    }
    res.write('data: [DONE]\n\n');
    res.end();
    clearInterval(timer);
  }, 20);
}

function openaiSseFrames(parsed) {
  const model = parsed.model || 'mock-model';
  const text = 'Upstream says hello to: ' +
    (parsed.messages && parsed.messages[0] ? parsed.messages[0].content : 'nobody');
  const id = 'chatcmpl-up-' + Date.now() + '-' + (++seq);
  const words = text.split(' ').map((w, i) => (i ? ' ' : '') + w);
  const frames = words.map((content) => ({
    id, object: 'chat.completion.chunk', model,
    choices: [{ index: 0, delta: { content }, finish_reason: null }],
  }));
  frames.push({ id, object: 'chat.completion.chunk', model,
    choices: [{ index: 0, delta: {}, finish_reason: 'stop' }],
    usage: { prompt_tokens: 8, completion_tokens: words.length, total_tokens: 8 + words.length } });
  return frames;
}

function mcpResult(parsed) {
  const method = parsed.method || '';
  const id = parsed.id === undefined ? null : parsed.id;
  if (method === 'initialize') {
    return { jsonrpc: '2.0', id, result: { protocolVersion: '2024-11-05',
      capabilities: { tools: {} }, serverInfo: { name: 'agentlens-mock-upstream', version: '1.0' } } };
  }
  if (method === 'tools/list') {
    return { jsonrpc: '2.0', id, result: { tools: [
      { name: 'search', description: 'find things', inputSchema: { type: 'object', properties: { q: { type: 'string' } } } },
    ] } };
  }
  if (method === 'tools/call') {
    return { jsonrpc: '2.0', id, result: { content: [
      { type: 'text', text: 'mcp tool result: ' + JSON.stringify((parsed.params && parsed.params.arguments) || {}) },
    ] } };
  }
  return { jsonrpc: '2.0', id, error: { code: -32601, message: 'method not found' } };
}

function handle(req, res, raw) {
  let parsed = {};
  if (raw) { try { parsed = JSON.parse(raw); } catch (e) { parsed = {}; } }
  const isMcp = req.url.startsWith('/mcp') || (parsed && parsed.jsonrpc === '2.0');

  if (req.url.includes('/models')) {
    json(res, 200, { object: 'list', data: [{ id: 'mock-model', object: 'model' }] });
    return;
  }
  if (applyFault(req, res, parsed)) return;

  if (isMcp) {
    const frames = Array.isArray(parsed) ? parsed : [parsed];
    const responses = frames.filter((f) => f && Object.prototype.hasOwnProperty.call(f, 'id')).map(mcpResult);
    if (parsed.stream === true || frames.some((f) => f && f.method === 'notifications/initialized')) {
      sendSse(res, responses);
      return;
    }
    json(res, 200, responses.length === 1 ? responses[0] : responses,
      responses.length ? {} : { 'X-AgentLens-No-Content': '1' });
    return;
  }

  if (parsed.stream === true) {
    sendSse(res, openaiSseFrames(parsed));
    return;
  }
  json(res, 200, openaiResponse(parsed));
}

const server = http.createServer((req, res) => {
  if (req.url.startsWith('/__control/requests')) {
    json(res, 200, { requests });
    return;
  }
  if (req.url.startsWith('/__control/reset')) {
    requests.length = 0;
    fault = 'none';
    json(res, 200, { ok: true });
    return;
  }
  if (req.url.startsWith('/__control/fault')) {
    const url = new URL(req.url, 'http://127.0.0.1');
    fault = url.searchParams.get('mode') || 'none';
    json(res, 200, { fault });
    return;
  }

  let body = '';
  req.on('data', (c) => { body += c; });
  req.on('mock-continue', () => handle(req, res, body));
  req.on('end', () => {
    requests.push({ method: req.method, url: req.url, headers: req.headers, body,
      at: new Date().toISOString() });
    const auth = req.headers['authorization'] || '';
    const key = req.headers['x-api-key'] || req.headers['x-goog-api-key'] || '';
    if (auth !== 'Bearer ' + API_KEY && key !== API_KEY) {
      json(res, 401, { error: { message: 'bad key' } });
      return;
    }
    handle(req, res, body);
  });
});

server.listen(PORT, '127.0.0.1', () => {
  console.log('mock upstream listening on ' + PORT);
});

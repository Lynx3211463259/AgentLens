// Typed API client for the AgentLens management API.
// All calls are relative (same origin when served by the C++ binary) and
// automatically attach the management session token if one is present.

let sessionToken = localStorage.getItem('agentlens.session') || '';

export function setSessionToken(t: string) {
  sessionToken = t;
  if (t) localStorage.setItem('agentlens.session', t);
  else localStorage.removeItem('agentlens.session');
}

export function getSessionToken() {
  return sessionToken;
}

async function request<T = any>(method: string, path: string, body?: any): Promise<T> {
  const headers: Record<string, string> = {};
  if (body !== undefined) headers['Content-Type'] = 'application/json';
  if (sessionToken) headers['Authorization'] = `Bearer ${sessionToken}`;
  const res = await fetch(path, {
    method,
    headers,
    body: body !== undefined ? JSON.stringify(body) : undefined,
  });
  const text = await res.text();
  let data: any = null;
  try {
    data = text ? JSON.parse(text) : null;
  } catch {
    data = text;
  }
  if (!res.ok) {
    const msg = data?.error?.message || (typeof data === 'string' ? data : `HTTP ${res.status}`);
    throw new Error(msg);
  }
  return data as T;
}

export const api = {
  get: <T = any>(p: string) => request<T>('GET', p),
  post: <T = any>(p: string, b?: any) => request<T>('POST', p, b),
  put: <T = any>(p: string, b?: any) => request<T>('PUT', p, b),
  del: <T = any>(p: string) => request<T>('DELETE', p),
  // Download endpoint: returns the raw response instead of parsing JSON so the
  // caller can save HAR/JSONL payloads without corrupting them.
  download: async (p: string, b?: any): Promise<{ blob: Blob; fileName: string }> => {
    const headers: Record<string, string> = {};
    if (b !== undefined) headers['Content-Type'] = 'application/json';
    if (sessionToken) headers['Authorization'] = `Bearer ${sessionToken}`;
    const res = await fetch(p, {
      method: b !== undefined ? 'POST' : 'GET',
      headers,
      body: b !== undefined ? JSON.stringify(b) : undefined,
    });
    if (!res.ok) {
      const text = await res.text();
      let msg = `HTTP ${res.status}`;
      try {
        const data = JSON.parse(text);
        msg = data?.error?.message || msg;
      } catch { /* keep HTTP status */ }
      throw new Error(msg);
    }
    const disposition = res.headers.get('Content-Disposition') || '';
    const match = disposition.match(/filename="?([^";]+)"?/);
    return { blob: await res.blob(), fileName: match ? match[1] : 'agentlens-export.bin' };
  },
};

// ---------------------------------------------------------------------------
// Types (mirrors backend JSON shapes)
// ---------------------------------------------------------------------------
export interface RequestSummary {
  id: string;
  projectId: string;
  traceId: string;
  spanId: string;
  sessionId: string;
  taskId: string;
  agentSource: string;
  method: string;
  path: string;
  protocol: string;
  providerId: string;
  model: string;
  stream: boolean;
  status: string;
  state: string;
  forwardStatus: string;
  intercepted: boolean;
  modified: boolean;
  mocked: boolean;
  replayed: boolean;
  error: string;
  latencyMs: number;
  bodySize: number;
  tags: string[];
  note: string;
  createdAt: string;
}

export interface RequestDetail extends RequestSummary {
  headers: { name: string; value: string }[];
  body: string;
  response?: any;
}

export interface ExportJob {
  id: string;
  status: string;
  format: string;
  filters: any;
  options: any;
  fileName: string;
  filePath: string;
  total: number;
  done: number;
  failed: number;
  error: string;
  createdAt: string;
  updatedAt: string;
}

export interface ToolCall {
  id: string;
  requestId: string;
  responseId: string;
  traceId: string;
  toolCallId: string;
  name: string;
  arguments: any;
  argumentsText: string;
  model: string;
  createdAt: string;
  sessionId: string;
  projectId: string;
  path: string;
  result?: string | null;
  hasResult: boolean;
}

export interface Provider {
  id: string;
  projectId: string;
  name: string;
  category: string;
  protocol: string;
  baseUrl: string;
  defaultModel: string;
  timeoutMs: number;
  retries: number;
  retryIntervalMs: number;
  enabled: boolean;
  hasKey: boolean;
  healthStatus: string;
  failoverGroup: string;
  priority: number;
  networkMode: string;
  proxyUrl: string;
  settings: ProviderSettings;
  notes: string;
}

// Provider-level settings stored in providers.settings_json. Image credentials
// are never echoed back; only `image.hasApiKey` is reported.
export interface ProviderSettings {
  image?: {
    enabled?: boolean;
    protocol?: string;
    model?: string;
    baseUrl?: string;
    hasApiKey?: boolean;
    apiKey?: string; // write-only: supplied on save, never returned
  };
  json?: Record<string, any>;
  [k: string]: any;
}

export interface ProviderHealth {
  providerId: string;
  providerName: string;
  status: string;
  consecutiveFailures: number;
  lastCheckAt: string;
  lastError: string;
  cooldownUntil: string;
}

export interface FailoverEvent {
  id: string;
  fromProvider: string;
  toProvider: string;
  requestId: string;
  reason: string;
  createdAt: string;
}

export interface ModelRecord {
  id: string;
  providerId: string;
  modelId: string;
  name: string;
  protocol: string;
  type: string;
  enabled: boolean;
  contextLength: number;
  maxOutput: number;
  priceInput: number;
  priceOutput: number;
  priceCache?: number;   // cache-hit input price
  priceUnit?: string;    // per_1m_tokens | per_1k_tokens | per_token
  currency: string;
  notes?: string;
  settings: ModelSettings;
}

// Model-level settings stored in models.settings_json.
export interface ModelSettings {
  apiFormat?: string;          // anthropic | openai_chat | openai_responses | gemini | vertex | bedrock | azure_openai
  authMode?: string;           // bearer | bearer_clear_api_key | api_key | both | dummy
  outputBudget?: number;       // 0/absent = automatic
  enableToolSearch?: boolean;
  disableBetaHeaders?: boolean;
  keepToolMedia?: boolean;
  context?: {
    main?: number;
    fable?: number;
    haiku?: number;
    sonnet?: number;
    opus?: number;
    fallback?: number;
    oneM?: Record<string, boolean>; // per-model 1M flags
  };
  modelMapping?: Record<string, string>; // alias -> upstream model id
  json?: Record<string, any>;            // merged into upstream request body
  [k: string]: any;
}

export interface LocalKey {
  id: string;
  name: string;
  projectId: string;
  modelBinding?: string;
  ruleBinding?: string;
  enabled: boolean;
  createdAt: string;
  lastUsedAt?: string;
}

export interface Project {
  id: string;
  name: string;
  description: string;
  createdAt: string;
  requestCount?: number;
}

export interface Rule {
  id: string;
  name: string;
  description: string;
  enabled: boolean;
  priority: number;
  matchMode: string;
  conditions: any[];
  actions: any[];
}

export interface Interception {
  id: string;
  model: string;
  path: string;
  reason: string;
  waitingMs: number;
  agentSource: string;
}

export interface AuditEntry {
  id: string;
  actor: string;
  action: string;
  resourceType: string;
  resourceId: string;
  detail: any;
  result: string;
  createdAt: string;
}

export interface BudgetRule {
  id: string;
  projectId: string;
  name: string;
  scope: string;
  scopeId: string;
  metric: string;
  threshold: number;
  period: string;
  enabled: boolean;
  cooldownSeconds: number;
  createdAt: string;
  updatedAt: string;
}

export interface MockScenario {
  id: string;
  name: string;
  description: string;
  enabled: boolean;
  match: any;
  steps?: MockStep[];
}

export interface MockStep {
  id: string;
  scenarioId: string;
  stepNo: number;
  kind: string;
  statusCode: number;
  body: string;
  delayMs: number;
  stream: boolean;
}

export interface Overview {
  requests: number;
  completed: number;
  failed: number;
  intercepted: number;
  mocked: number;
  replayed: number;
  avgLatencyMs: number;
  promptTokens: number;
  completionTokens: number;
  totalTokens: number;
  totalCost: number;
}

export interface Settings {
  proxy: { host: string; port: number; autoStart: boolean };
  paths?: { logDir: string; backupDir: string };
  ui: { theme: string; fontSize: number; defaultPage: string };
  capture: { mode: string; maxBodyBytes: number };
  security: { requireAuth: boolean; maskSensitive: boolean; allowRemote: boolean };
  interception: { mode: string; timeoutSeconds: number; timeoutPolicy: string };
  logging: { level: string; maxBytes: number; maxFiles: number };
  export: { enabled: boolean; maxRequests: number; includeResponse: boolean; masking: boolean; defaultFormat: string };
  [k: string]: any;
}

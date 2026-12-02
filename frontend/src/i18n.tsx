import {
  createContext,
  useContext,
  useEffect,
  useMemo,
  useState,
  ReactNode,
} from 'react';

export type Lang = 'zh' | 'en';

interface LangCtx {
  lang: Lang;
  setLang: (l: Lang) => void;
  toggle: () => void;
}

const Ctx = createContext<LangCtx>({ lang: 'zh', setLang: () => {}, toggle: () => {} });

const STORAGE_KEY = 'agentlens.lang';

export function LangProvider({ children }: { children: ReactNode }) {
  const [lang, setLangState] = useState<Lang>(() => {
    try {
      const v = localStorage.getItem(STORAGE_KEY);
      if (v === 'en' || v === 'zh') return v;
    } catch {
      /* ignore */
    }
    return 'zh';
  });

  useEffect(() => {
    try {
      localStorage.setItem(STORAGE_KEY, lang);
    } catch {
      /* ignore */
    }
    document.documentElement.lang = lang === 'zh' ? 'zh-CN' : 'en';
  }, [lang]);

  const value = useMemo<LangCtx>(
    () => ({
      lang,
      setLang: setLangState,
      toggle: () => setLangState((l) => (l === 'zh' ? 'en' : 'zh')),
    }),
    [lang]
  );

  return <Ctx.Provider value={value}>{children}</Ctx.Provider>;
}

export function useLang() {
  return useContext(Ctx);
}

// Shared vocabulary used across many pages. Page-local dictionaries override.
export const COMMON: Record<string, string> = {
  // generic actions
  Cancel: '取消',
  Save: '保存',
  Delete: '删除',
  Edit: '编辑',
  Close: '关闭',
  Create: '创建',
  Update: '更新',
  Refresh: '刷新',
  Search: '搜索',
  Reset: '重置',
  Run: '运行',
  Start: '开始',
  Stop: '停止',
  Add: '添加',
  Remove: '移除',
  Copy: '复制',
  Copied: '已复制',
  Confirm: '确认',
  Enabled: '已启用',
  Disabled: '已禁用',
  Enable: '启用',
  Disable: '禁用',
  Yes: '是',
  No: '否',
  None: '无',
  Loading: '加载中',
  Empty: '暂无数据',
  Name: '名称',
  Description: '描述',
  Notes: '备注',
  Tags: '标签',
  Type: '类型',
  Status: '状态',
  State: '状态',
  Time: '时间',
  Model: '模型',
  Models: '模型',
  Path: '路径',
  Protocol: '协议',
  Provider: '服务商',
  Providers: '服务商',
  Latency: '延迟',
  Requests: '请求',
  Request: '请求',
  Response: '响应',
  Tokens: '词元',
  Token: '词元',
  Cost: '成本',
  Usage: '用量',
  Flags: '标记',
  Created: '创建时间',
  Updated: '更新时间',
  Version: '版本',
  Versions: '版本',
  Detail: '详情',
  Details: '详情',
  Settings: '设置',
  Project: '项目',
  Projects: '项目',
  Priority: '优先级',
  Actions: '操作',
  Action: '操作',
  Count: '数量',
  Total: '总计',
  Average: '平均',
  Prev: '上一页',
  Next: '下一页',
  All: '全部',
  Streaming: '流式',
  Stream: '流式',
  Error: '错误',
  Test: '测试',
  Result: '结果',
  Results: '结果',
  Overview: '概览',
  Configuration: '配置',
  Testing: '测试',
  Content: '内容',
  System: '系统',
  Connected: '已连接',
  Offline: '离线',
  Chinese: '中文',
  English: 'English',
  // common errors / hints
  'Backend unreachable': '后端无法连接',
  'Backend connected': '后端已连接',
};

// Merge page dictionary over COMMON.
export function useT(page: Record<string, string> = {}) {
  const { lang } = useLang();
  return useMemo(() => {
    const merged: Record<string, string> = { ...COMMON, ...page };
    return (key: string) => (lang === 'zh' ? merged[key] ?? key : key);
  }, [lang, page]);
}

// ---------------------------------------------------------------------------
// Glossary: professional terms + plain-language explanations (bilingual).
// ---------------------------------------------------------------------------
export interface GlossaryEntry {
  zh: string;
  en: string;
  zhExplain: string;
  enExplain: string;
}

export const GLOSSARY: Record<string, GlossaryEntry> = {
  request: {
    zh: '请求',
    en: 'Request',
    zhExplain: 'Agent 发给 AI 模型的一次调用，通常包含对话消息、模型名、参数等。',
    enExplain: 'A single call an agent makes to an AI model, usually containing messages, model name and parameters.',
  },
  response: {
    zh: '响应',
    en: 'Response',
    zhExplain: 'AI 模型对请求返回的结果，包含生成的文本、用量等信息。',
    enExplain: 'What the model returns for a request, including generated text and usage.',
  },
  latency: {
    zh: '延迟',
    en: 'Latency',
    zhExplain: '从发出请求到收到完整响应所花的时间，越短越好。',
    enExplain: 'Time from sending a request to receiving the full response. Lower is better.',
  },
  ttft: {
    zh: '首字延迟 (TTFT)',
    en: 'TTFT (Time To First Token)',
    zhExplain: '流式模式下，从发请求到收到第一个字/词的时间，反映"开始响应"的快慢。',
    enExplain: 'In streaming mode, the time from request to the first token — how quickly the model starts replying.',
  },
  token: {
    zh: '词元 (Token)',
    en: 'Token',
    zhExplain: '模型处理文本的最小单位，通常约 4 个字符或一个英文单词片段。计费与上下文长度都按词元计算。',
    enExplain: 'The smallest unit of text a model processes, often around four characters or part of an English word. Billing and context limits are measured in tokens.',
  },
  stream: {
    zh: '流式',
    en: 'Streaming',
    zhExplain: '服务器边生成边返回，客户端像打字一样逐步收到内容，而不是等全部生成完再一次性返回。',
    enExplain: 'The server sends content incrementally as it is generated, instead of returning everything at once.',
  },
  interception: {
    zh: '拦截',
    en: 'Interception',
    zhExplain: '在请求真正到达模型前把它"暂停"，让你先人工检查、修改、放行或拒绝。',
    enExplain: 'Pausing a request before it reaches the model so you can inspect, edit, allow or reject it.',
  },
  mock: {
    zh: '模拟 (Mock)',
    en: 'Mock',
    zhExplain: '用预先设定好的假响应代替真实模型，无需真实 API Key 也能调试 Agent。',
    enExplain: 'Returning a preset fake response instead of calling a real model, so you can debug without an API key.',
  },
  replay: {
    zh: '回放',
    en: 'Replay',
    zhExplain: '把一条历史请求重新发送一次（可换模型/参数），用于对比结果。',
    enExplain: 'Re-sending a stored request (optionally with a different model/params) to compare results.',
  },
  provider: {
    zh: '服务商',
    en: 'Provider',
    zhExplain: '提供 AI 模型的服务方（如 OpenAI、Anthropic 或自建接口），含地址与密钥。',
    enExplain: 'The service that hosts the AI model (e.g. OpenAI, Anthropic, or a self-hosted endpoint).',
  },
  model: {
    zh: '模型',
    en: 'Model',
    zhExplain: '具体使用的 AI 模型，例如 gpt-4o、claude-sonnet。不同模型能力与价格不同。',
    enExplain: 'The specific AI model used, e.g. gpt-4o or claude-sonnet. Capability and price vary.',
  },
  protocol: {
    zh: '协议',
    en: 'Protocol',
    zhExplain: '与模型通信的接口格式，如 OpenAI 的 chat 协议或 Anthropic 的 messages 协议。',
    enExplain: 'The wire format used to talk to the model, such as OpenAI chat or Anthropic messages.',
  },
  trace: {
    zh: '追踪 (Trace)',
    en: 'Trace',
    zhExplain: '一次完整调用链路的记录，把请求经过的各个环节串起来便于排查问题。',
    enExplain: 'A record of an end-to-end call chain, linking each step for troubleshooting.',
  },
  rootSpan: {
    zh: '根跨度 (Root Span)',
    en: 'Root Span',
    zhExplain: '一条追踪里最先开始、代表整个调用的跨度；其他跨度通常是它的子步骤。',
    enExplain: 'The first span in a trace representing the whole operation; other spans are usually its sub-steps.',
  },
  span: {
    zh: '跨度 (Span)',
    en: 'Span',
    zhExplain: '追踪中的一段操作（如一次转发、一次解析），带开始/结束时间、状态和属性。',
    enExplain: 'A single timed operation within a trace (e.g. a forward or a parse), with start/end time, status and attributes.',
  },
  event: {
    zh: '事件 (Event)',
    en: 'Event',
    zhExplain: '发生在某个跨度内、带时间戳的标记，用于记录异常、重试等关键瞬间。',
    enExplain: 'A timestamped marker inside a span, used to record moments such as errors or retries.',
  },
  rule: {
    zh: '规则',
    en: 'Rule',
    zhExplain: '自动化的判断条件，例如"请求里含某关键词就拦截/改写/模拟"。',
    enExplain: 'An automated condition, e.g. "if the request contains a keyword, block/edit/mock it".',
  },
  condition: {
    zh: '条件',
    en: 'Condition',
    zhExplain: '规则中的判断项，由字段、操作符和值组成，例如“模型等于 gpt-4o”。',
    enExplain: 'A check inside a rule, made of a field, operator and value, e.g. "model equals gpt-4o".',
  },
  action: {
    zh: '动作',
    en: 'Action',
    zhExplain: '条件命中后执行的操作，如放行、阻断、拦截、模拟、改写或通知。',
    enExplain: 'What a rule does when its conditions match, such as allow, block, intercept, mock, rewrite or notify.',
  },
  prompt: {
    zh: '提示词 (Prompt)',
    en: 'Prompt',
    zhExplain: '你发给模型的指令文本，决定了模型要做什么。',
    enExplain: 'The instruction text you send to the model that defines what it should do.',
  },
  cost: {
    zh: '成本',
    en: 'Cost',
    zhExplain: '按模型单价与词元用量估算出的花费，仅供参考。',
    enExplain: 'Estimated spend based on model price and token usage; for reference only.',
  },
  masking: {
    zh: '脱敏',
    en: 'Masking',
    zhExplain: '把密钥、令牌等敏感值替换成掩码或摘要，降低展示、导出和日志中的泄露风险。',
    enExplain: 'Replacing secrets and tokens with masks or digests to reduce leakage in views, exports and logs.',
  },
  scope: {
    zh: '作用域',
    en: 'Scope',
    zhExplain: '脱敏规则生效的边界，可组合 display（展示）、log（日志）、export（导出）、storage（存储）。',
    enExplain: 'The boundary where a masking rule applies: display, log, export and/or storage; multiple values can be combined.',
  },
  pattern: {
    zh: '匹配模式',
    en: 'Pattern',
    zhExplain: '用来找出目标内容的表达式或文本片段，例如正则、JSON 键名或固定字符串。',
    enExplain: 'The expression or text fragment used to find a target, such as a regex, JSON key or literal string.',
  },
  replacement: {
    zh: '替换值',
    en: 'Replacement',
    zhExplain: '命中匹配模式后写入副本的文本，常用 **** 之类的掩码。',
    enExplain: 'The text written into the copy when a pattern matches, often a mask such as ****.',
  },
  priority: {
    zh: '优先级',
    en: 'Priority',
    zhExplain: '多条规则同时存在时的执行顺序；数值越小通常越先执行。',
    enExplain: 'Execution order when multiple rules exist; a smaller number is usually evaluated first.',
  },
  key: {
    zh: '键 (Key)',
    en: 'Key',
    zhExplain: '脱敏规则类型：按 JSON/对象的键名匹配，支持 * 通配符。',
    enExplain: 'A masking rule kind that matches JSON/object key names, including * wildcards.',
  },
  value: {
    zh: '值 (Value)',
    en: 'Value',
    zhExplain: '脱敏规则类型：按完整字符串等值匹配目标内容。',
    enExplain: 'A masking rule kind that matches a complete string exactly.',
  },
  regex: {
    zh: '正则 (Regex)',
    en: 'Regex',
    zhExplain: '用模式语法描述一类文本，例如匹配所有形如 sk-... 的密钥。',
    enExplain: 'A pattern syntax for describing text, e.g. matching every secret that looks like sk-....',
  },
  header: {
    zh: '请求头 (Header)',
    en: 'Header',
    zhExplain: 'HTTP 请求元数据，如 Authorization、Content-Type 等；密钥型请求头在展示和存储时会被脱敏。',
    enExplain: 'HTTP request metadata such as Authorization or Content-Type. Secret headers are masked in views and storage.',
  },
  jsonPath: {
    zh: 'JSON 路径',
    en: 'JSON Path',
    zhExplain: '定位 JSON 中某个字段的路径表达式，如 messages.0.content 或 $.access_token。',
    enExplain: 'A path expression locating a field in JSON, such as messages.0.content or $.access_token.',
  },
  bodyContains: {
    zh: '请求体包含',
    en: 'Body contains',
    zhExplain: '匹配条件：检查请求体文本里是否包含指定关键词。',
    enExplain: 'A match condition checking whether the request body text contains a keyword.',
  },
  percentile: {
    zh: '分位数 (P50/P90/P99)',
    en: 'Percentile (P50/P90/P99)',
    zhExplain: '延迟分布指标：P50 是中位数，P90 表示 90% 的请求都快于这个值，P99 看最慢的 1% 附近。',
    enExplain: 'Latency distribution: P50 is the median, P90 means 90% of requests are faster, and P99 shows the slowest 1% region.',
  },
  throughput: {
    zh: '吞吐量',
    en: 'Throughput',
    zhExplain: '单位时间内成功处理的请求数，例如"每秒 120 个请求"。',
    enExplain: 'Requests successfully handled per unit time, e.g. 120 req/s.',
  },
  concurrency: {
    zh: '并发',
    en: 'Concurrency',
    zhExplain: '同时进行的请求数量。并发越高，压力越大。',
    enExplain: 'Number of requests in flight at the same time. Higher means more load.',
  },
  proxy: {
    zh: '代理',
    en: 'Proxy',
    zhExplain: '位于 Agent 与模型之间的中间层，转发流量并可观察/修改。此处设置代理监听的主机、端口以及是否随程序启动自动开启。',
    enExplain: 'A middle layer between the agent and the model that forwards traffic and lets you observe/edit it. This section sets the proxy host, port, and whether it starts automatically with the app.',
  },
  capture: {
    zh: '捕获与安全',
    en: 'Capture & Security',
    zhExplain: '控制代理如何记录请求：捕获模式决定保存完整内容还是仅元数据，最大字节数限制请求体大小；安全选项管理接口鉴权、日志脱敏与是否允许远程连接。',
    enExplain: 'Controls how the proxy records requests: capture mode decides whether full content or metadata only is stored, max body bytes limits request size, and security options manage management auth, log masking and remote access.',
  },
  fileLocation: {
    zh: '文件位置',
    en: 'File Locations',
    zhExplain: '自定义日志文件与备份文件的保存目录。留空时使用数据目录下的默认子目录（logs / backups）；日志目录更改会立即生效，备份目录在下次创建备份时生效。',
    enExplain: 'Custom directories for log files and backup files. Leave blank to use the default subfolders (logs / backups) under the data directory. Log location changes apply immediately; the backup location applies to the next backup.',
  },
  logDir: {
    zh: '日志保存目录',
    en: 'Log directory',
    zhExplain: '应用日志文件（agentlens.log 及轮转文件）的存放路径。更改后立即切换到新目录，历史日志不会自动迁移。',
    enExplain: 'Where application log files (agentlens.log and rotated files) are written. Changing it switches to the new directory immediately; existing logs are not moved.',
  },
  backupDir: {
    zh: '备份保存目录',
    en: 'Backup directory',
    zhExplain: '创建数据库备份时的输出路径。更改后在下一次「创建备份」时生效。',
    enExplain: 'Output path used when creating database backups. Changes take effect on the next "Create Backup".',
  },
  restore: {
    zh: '从备份恢复',
    en: 'Restore from backup',
    zhExplain: '用选中的备份文件覆盖当前数据库。恢复前会先自动生成一份当前状态的快照备份，以便回退。',
    enExplain: 'Overwrites the current database with the selected backup. A snapshot of the current state is created automatically beforehand so you can roll back.',
  },
  port: {
    zh: '端口',
    en: 'Port',
    zhExplain: '本机服务的网络端口号（如 8080）。Agent 通过 http://127.0.0.1:端口 访问代理。端口被占用时会临时改用空闲端口。',
    enExplain: 'The local network port (e.g. 8080). Agents reach the proxy at http://127.0.0.1:port. If it is taken, a free port is used temporarily.',
  },
  apiKey: {
    zh: 'API 密钥',
    en: 'API Key',
    zhExplain: '调用模型服务的凭证。AgentLens 会加密保存真实密钥，本地只给 Agent 用一次性生成的本地 Key。',
    enExplain: 'Credential to call the model service. AgentLens encrypts the real key; agents use a generated local key.',
  },
  authVariable: {
    zh: '认证变量',
    en: 'Auth variable',
    zhExplain: '决定密钥以哪个请求头发送给上游：x-api-key（官方 API Key）还是 Authorization: Bearer（第三方兼容服务）。选错会直接返回 401。',
    enExplain: 'Decides which request header carries the key upstream: x-api-key (official API key) or Authorization: Bearer (third-party compatible services). The wrong choice returns 401.',
  },
  oneM: {
    zh: '1M 上下文',
    en: '1M context',
    zhExplain: '表示该模型端点确实提供 100 万 token 的上下文窗口。勾选后自动压缩按 1M 计算触发阈值；勾错（端点实际更小）会让压缩判断失效，导致请求超出真实上限报错。',
    enExplain: 'Marks that this endpoint truly offers a 1M-token context window. Auto-compaction then uses 1M for its threshold; a wrong value (the endpoint is actually smaller) breaks the check and lets requests exceed the real limit.',
  },
  contextWindow: {
    zh: '上下文窗口',
    en: 'Context window',
    zhExplain: '模型一次能容纳的最大词元数。各别名留空表示与主模型相同；主模型留空则由应用自动识别，识别不到时用兜底值。',
    enExplain: 'The maximum tokens a model can hold in one call. Blank aliases inherit the main model; a blank main model is auto-detected, falling back to the default when unknown.',
  },
  localKey: {
    zh: '本地 Key',
    en: 'Local Key',
    zhExplain: '发给 Agent 使用的密钥，只有哈希保存在本地，真实上游密钥不会暴露给 Agent。',
    enExplain: 'The key handed to your agent. Only its hash is stored locally; the real upstream key stays hidden.',
  },
  sse: {
    zh: 'SSE (Server-Sent Events)',
    en: 'SSE (Server-Sent Events)',
    zhExplain: '一种服务器持续向客户端推送数据的协议，流式响应常用它逐块传输。',
    enExplain: 'A protocol where the server keeps pushing data to the client; commonly used to stream chunks.',
  },
  mcp: {
    zh: 'MCP',
    en: 'MCP',
    zhExplain: 'Model Context Protocol，一种让 Agent 调用工具和资源的协议。AgentLens 只捕获 HTTP/SSE 上的 JSON-RPC 流量。',
    enExplain: 'Model Context Protocol, a protocol for agents to call tools and resources. AgentLens captures JSON-RPC over HTTP/SSE only.',
  },
  otlp: {
    zh: 'OTLP',
    en: 'OTLP',
    zhExplain: 'OpenTelemetry Protocol，用于把追踪数据导出到观测平台；这里使用 OTLP/HTTP JSON。',
    enExplain: 'OpenTelemetry Protocol, used to export traces to observability backends; this build uses OTLP/HTTP JSON.',
  },
  fts5: {
    zh: '全文检索 (FTS5)',
    en: 'Full text (FTS5)',
    zhExplain: 'SQLite 的全文索引扩展，可对请求内容做分词检索；不可用时自动回退到 LIKE 子串匹配。',
    enExplain: 'SQLite full-text index extension for tokenized request search; falls back to LIKE substring matching when unavailable.',
  },
  export: {
    zh: '导出',
    en: 'Export',
    zhExplain: '把捕获的请求/响应保存为 HAR 或 JSONL 文件；可在导出边界脱敏，且不修改已存储数据。',
    enExplain: 'Saving captured requests/responses as HAR or JSONL files. Masking can be applied at export time without changing stored data.',
  },
  har: {
    zh: 'HAR',
    en: 'HAR',
    zhExplain: 'HTTP Archive 格式，用 JSON 记录浏览器式网络会话，便于导入其他工具分析。',
    enExplain: 'HTTP Archive format, a JSON representation of a network session that can be imported into other tools.',
  },
  jsonl: {
    zh: 'JSONL',
    en: 'JSONL',
    zhExplain: 'JSON Lines，每行一个独立 JSON 对象，适合流式导出和逐条处理。',
    enExplain: 'JSON Lines: one standalone JSON object per line, suitable for streaming export and line-by-line processing.',
  },
  agentSource: {
    zh: 'Agent 来源',
    en: 'Agent Source',
    zhExplain: '发起请求的客户端标识（一般取自 User-Agent），用于区分不同 Agent。',
    enExplain: 'Identifier of the client making the request (usually User-Agent), used to tell agents apart.',
  },
  chunk: {
    zh: '分片',
    en: 'Chunk',
    zhExplain: '流式响应中被切分传输的一小段数据，多段拼起来才是完整回复。',
    enExplain: 'A small piece of a streaming response; many chunks together form the full reply.',
  },
  usage: {
    zh: '用量',
    en: 'Usage',
    zhExplain: '本次调用消耗的输入/输出词元数量及对应成本。',
    enExplain: 'Input/output tokens consumed by this call and the corresponding cost.',
  },
  workspace: {
    zh: '工作区',
    en: 'Workspace',
    zhExplain: '把不同项目的数据隔离开，互不影响。',
    enExplain: 'Isolates data for different projects so they do not interfere.',
  },
  snapshot: {
    zh: '快照',
    en: 'Snapshot',
    zhExplain: '某一时刻的数据副本；拦截快照保存等待决策的请求内容，便于跨重启查看。',
    enExplain: 'A copy of data at a point in time; interception snapshots keep pending request content viewable across restarts.',
  },
  decision: {
    zh: '决策',
    en: 'Decision',
    zhExplain: '对拦截请求的处理结果，如放行、阻断、模拟或拒绝。',
    enExplain: 'The handling chosen for an intercepted request, e.g. release, block, mock or reject.',
  },
  session: {
    zh: '会话',
    en: 'Session',
    zhExplain: '把同一 Agent 的多轮相关请求归为一组，便于查看连续上下文与任务时间线。',
    enExplain: 'A group of related requests from the same agent, useful for viewing continuous context and task timelines.',
  },
  group: {
    zh: '归组',
    en: 'Grouping',
    zhExplain: '按会话 ID、Agent、时间窗口或字段把请求归入同一上下文的过程。',
    enExplain: 'The process of assigning requests to the same context by session ID, agent, time window or field.',
  },
  budget: {
    zh: '预算',
    en: 'Budget',
    zhExplain: '为请求数、词元、延迟或成本设置阈值，达到后在窗口内告警并静默重复通知。',
    enExplain: 'A threshold on requests, tokens, latency or cost that raises an alert within a window and mutes repeats.',
  },
  health: {
    zh: '健康监控',
    en: 'Health monitoring',
    zhExplain: '周期性探测上游服务商，记录失败次数与冷却状态；必要时自动切换到同组备用节点。',
    enExplain: 'Periodically probing upstream providers, tracking failures and cooldowns, and switching to a backup when needed.',
  },
  schedule: {
    zh: '定时任务',
    en: 'Schedule',
    zhExplain: '按 cron 或指定时间自动运行回放/压测，并保留每次运行记录。',
    enExplain: 'Automatically running replay or stress jobs on a cron expression or fixed time, with run history kept.',
  },
  version: {
    zh: '版本',
    en: 'Version',
    zhExplain: '请求或响应被编辑后保存的历史副本，可用于对比改动前后的差异。',
    enExplain: 'A stored historical copy of a request or response after editing, used to compare before and after.',
  },
  match: {
    zh: '匹配条件',
    en: 'Match',
    zhExplain: '模拟场景的 JSON 条件，如 body_contains 或 model；留空表示总是匹配。',
    enExplain: 'JSON conditions for a mock scenario, such as body_contains or model; empty means always match.',
  },
  matchMode: {
    zh: '匹配方式',
    en: 'Match mode',
    zhExplain: 'all 要求全部条件都成立；any 只要任一条件成立即命中。',
    enExplain: 'all requires every condition to hold; any matches as soon as one condition holds.',
  },
  operator: {
    zh: '操作符',
    en: 'Operator',
    zhExplain: '条件里比较字段与值的方式，如包含、等于、正则、数值大小或存在性。',
    enExplain: 'How a condition compares a field with a value: contains, equals, regex, numeric comparison or existence.',
  },
  // --- rule condition types ---
  keyword: {
    zh: '关键词',
    en: 'Keyword',
    zhExplain: '条件类型：在完整请求体文本中查找关键词。',
    enExplain: 'Condition type: search for a keyword across the full request body text.',
  },
  userPrompt: {
    zh: '用户提示词',
    en: 'User prompt',
    zhExplain: '条件类型：只在用户（role=user）消息文本中匹配。',
    enExplain: 'Condition type: match only against user (role=user) message text.',
  },
  systemPrompt: {
    zh: '系统提示词',
    en: 'System prompt',
    zhExplain: '条件类型：只在系统提示词中匹配。',
    enExplain: 'Condition type: match only against the system prompt.',
  },
  agent: {
    zh: 'Agent 来源',
    en: 'Agent',
    zhExplain: '条件类型：匹配发起请求的客户端标识（一般取自 User-Agent）。',
    enExplain: 'Condition type: match the client identifier that made the request (usually from User-Agent).',
  },
  path: {
    zh: '请求路径',
    en: 'Path',
    zhExplain: '条件类型：匹配请求 URL 路径，如 /v1/chat/completions。',
    enExplain: 'Condition type: match the request URL path, e.g. /v1/chat/completions.',
  },
  method: {
    zh: '请求方法',
    en: 'Method',
    zhExplain: '条件类型：匹配 HTTP 方法，如 GET、POST。',
    enExplain: 'Condition type: match the HTTP method, e.g. GET or POST.',
  },
  bodySize: {
    zh: '请求体大小',
    en: 'Body size',
    zhExplain: '条件类型：按请求体字节数做数值比较。',
    enExplain: 'Condition type: compare the request body size in bytes numerically.',
  },
  toolName: {
    zh: '工具名',
    en: 'Tool name',
    zhExplain: '条件类型：在请求声明的工具名列表中匹配。',
    enExplain: 'Condition type: match within the tool names declared by the request.',
  },
  // --- rule operators ---
  contains: {
    zh: '包含',
    en: 'contains',
    zhExplain: '操作符：文本中包含指定值即命中。',
    enExplain: 'Operator: matches when the text contains the given value.',
  },
  notContains: {
    zh: '不包含',
    en: 'not_contains',
    zhExplain: '操作符：文本中不包含指定值即命中。',
    enExplain: 'Operator: matches when the text does not contain the given value.',
  },
  equals: {
    zh: '等于',
    en: 'equals',
    zhExplain: '操作符：文本与指定值完全相等即命中。',
    enExplain: 'Operator: matches when the text exactly equals the given value.',
  },
  notEquals: {
    zh: '不等于',
    en: 'not_equals',
    zhExplain: '操作符：文本与指定值不相等即命中。',
    enExplain: 'Operator: matches when the text does not equal the given value.',
  },
  gt: {
    zh: '大于',
    en: 'gt',
    zhExplain: '操作符：数值比较，实际值大于给定值即命中。',
    enExplain: 'Operator: numeric comparison, matches when the actual value is greater than the given value.',
  },
  lt: {
    zh: '小于',
    en: 'lt',
    zhExplain: '操作符：数值比较，实际值小于给定值即命中。',
    enExplain: 'Operator: numeric comparison, matches when the actual value is less than the given value.',
  },
  gte: {
    zh: '大于等于',
    en: 'gte',
    zhExplain: '操作符：数值比较，实际值大于或等于给定值即命中。',
    enExplain: 'Operator: numeric comparison, matches when the actual value is greater than or equal to the given value.',
  },
  lte: {
    zh: '小于等于',
    en: 'lte',
    zhExplain: '操作符：数值比较，实际值小于或等于给定值即命中。',
    enExplain: 'Operator: numeric comparison, matches when the actual value is less than or equal to the given value.',
  },
  exists: {
    zh: '存在',
    en: 'exists',
    zhExplain: '操作符：对应字段或文本非空即命中。',
    enExplain: 'Operator: matches when the corresponding field or text is non-empty.',
  },
  // --- rule actions ---
  allow: {
    zh: '放行',
    en: 'allow',
    zhExplain: '动作：允许该请求继续转发。',
    enExplain: 'Action: let the request continue forwarding.',
  },
  block: {
    zh: '阻断',
    en: 'block',
    zhExplain: '动作：直接拒绝请求，不再转发到上游。',
    enExplain: 'Action: reject the request outright without forwarding upstream.',
  },
  intercept: {
    zh: '拦截审核',
    en: 'intercept',
    zhExplain: '动作：暂停请求，等待人工检查、修改、放行或拒绝。',
    enExplain: 'Action: pause the request for manual inspection, edit, allow or reject.',
  },
  modifyModel: {
    zh: '改模型',
    en: 'modify_model',
    zhExplain: '动作：改写请求中的模型名后继续转发。',
    enExplain: 'Action: rewrite the model name in the request, then continue forwarding.',
  },
  modifyParam: {
    zh: '改参数',
    en: 'modify_param',
    zhExplain: '动作：按 JSON 路径改写请求参数。',
    enExplain: 'Action: rewrite a request parameter by JSON path.',
  },
  modifyPrompt: {
    zh: '改提示词',
    en: 'modify_prompt',
    zhExplain: '动作：查找并替换提示词中的文本。',
    enExplain: 'Action: find and replace text inside the prompt.',
  },
  addTag: {
    zh: '加标签',
    en: 'add_tag',
    zhExplain: '动作：给请求追加标签，便于后续筛选与统计。',
    enExplain: 'Action: attach a tag to the request for later filtering and reporting.',
  },
  notify: {
    zh: '通知',
    en: 'notify',
    zhExplain: '动作：发出通知事件，不改变请求的转发结果。',
    enExplain: 'Action: emit a notification event without changing how the request is forwarded.',
  },
};

// Inline term with a hover explanation. Falls back to plain text if unknown.
export function Term({ term, children }: { term: string; children?: ReactNode }) {
  const { lang } = useLang();
  const g = GLOSSARY[term];
  if (!g) return <>{children ?? term}</>;
  const label = children ?? (lang === 'zh' ? g.zh : g.en);
  const tip = lang === 'zh' ? g.zhExplain : g.enExplain;
  return (
    <span className="term" data-tip={tip} tabIndex={0}>
      {label}
    </span>
  );
}

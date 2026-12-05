import { useEffect, useState } from 'react';
import { api, ModelRecord, Provider, ModelSettings } from '../api';
import { Modal, Empty, Badge, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

// Upstream API formats offered in the "API 格式" dropdown. The first is the
// native Anthropic wire format; the rest are proxy-converted.
const API_FORMATS: { value: string; zh: string; en: string }[] = [
  { value: 'anthropic', zh: 'Anthropic Messages（原生）', en: 'Anthropic Messages (native)' },
  { value: 'openai_chat', zh: 'OpenAI Chat Completions（代理转换）', en: 'OpenAI Chat Completions (proxy)' },
  { value: 'openai_responses', zh: 'OpenAI Responses API（代理转换）', en: 'OpenAI Responses API (proxy)' },
  { value: 'gemini', zh: 'Google Gemini（代理转换）', en: 'Google Gemini (proxy)' },
  { value: 'vertex', zh: 'Google Vertex AI / GCP（代理转换）', en: 'Google Vertex AI / GCP (proxy)' },
  { value: 'bedrock', zh: 'AWS Bedrock Converse（代理转换）', en: 'AWS Bedrock Converse (proxy)' },
  { value: 'azure_openai', zh: 'Azure OpenAI / Foundry（代理转换）', en: 'Azure OpenAI / Foundry (proxy)' },
];

const AUTH_MODES: { value: string; zh: string; en: string; zhExplain: string; enExplain: string }[] = [
  {
    value: 'bearer',
    zh: 'Bearer Token（ANTHROPIC_AUTH_TOKEN）',
    en: 'Bearer Token (ANTHROPIC_AUTH_TOKEN)',
    zhExplain: '以 Authorization: Bearer <密钥> 发送。绝大多数第三方 Anthropic 兼容服务用这个，拿不准先选它。',
    enExplain: 'Sends the key as Authorization: Bearer <key>. Most third-party Anthropic-compatible services use this; pick it when unsure.',
  },
  {
    value: 'bearer_clear_api_key',
    zh: 'Bearer + 清空 API_KEY',
    en: 'Bearer + clear API_KEY',
    zhExplain: '只发 Bearer 头，不发送 x-api-key，避免客户端回退到 Anthropic 官方密钥。适合 OpenRouter、Ollama 这类服务。',
    enExplain: 'Sends only the Bearer header and no x-api-key, preventing fallback to an Anthropic key. For services such as OpenRouter or Ollama.',
  },
  {
    value: 'api_key',
    zh: 'API Key（ANTHROPIC_API_KEY）',
    en: 'API Key (ANTHROPIC_API_KEY)',
    zhExplain: '以 x-api-key 头发送密钥，Anthropic 官方 API 使用这种方式；直连官方时选它。',
    enExplain: 'Sends the key in the x-api-key header, as the official Anthropic API expects. Choose it when connecting directly to Anthropic.',
  },
  {
    value: 'both',
    zh: '两个变量写同一个 Token',
    en: 'Both variables, same token',
    zhExplain: '同时发送 Authorization: Bearer 和 x-api-key，两者写同一个密钥。适合同时校验两个变量的服务，如 Hugging Face Router。',
    enExplain: 'Sends both Authorization: Bearer and x-api-key with the same key. For services that check both variables, e.g. Hugging Face Router.',
  },
  {
    value: 'dummy',
    zh: '两个变量写 dummy',
    en: 'Both variables, dummy value',
    zhExplain: '两个头都填占位值 dummy，不发送真实密钥。适合本地 vLLM 这类只需要占位认证值的服务。',
    enExplain: 'Fills both headers with the placeholder dummy instead of the real key. For local services like vLLM that only need a placeholder credential.',
  },
];

const ALIASES = ['main', 'fable', 'haiku', 'sonnet', 'opus'] as const;
type Alias = typeof ALIASES[number];

const aliasLabel = (a: Alias, zh: boolean) => {
  switch (a) {
    case 'main': return zh ? '主模型' : 'Main model';
    case 'fable': return 'Fable';
    case 'haiku': return 'Haiku';
    case 'sonnet': return 'Sonnet';
    case 'opus': return 'Opus';
  }
};

// Human-readable currency name per language; unknown codes pass through.
const currencyName = (code: string, zh: boolean) => {
  const c = (code || 'USD').toUpperCase();
  if (zh) {
    if (c === 'USD') return '美元';
    if (c === 'CNY' || c === 'RMB') return '人民币';
    if (c === 'EUR') return '欧元';
    return c;
  }
  if (c === 'USD') return 'USD';
  if (c === 'CNY' || c === 'RMB') return 'CNY';
  if (c === 'EUR') return 'EUR';
  return c;
};

// "per_1m_tokens" -> "百万 token" / "1M tokens".
const priceUnitLabel = (unit: string | undefined, zh: boolean) => {
  const u = unit || 'per_1m_tokens';
  if (u === 'per_1k_tokens') return zh ? '千 token' : '1K tokens';
  if (u === 'per_token') return zh ? 'token' : 'token';
  return zh ? '百万 token' : '1M tokens';
};

const emptySettings = (): ModelSettings => ({
  apiFormat: 'anthropic',
  authMode: 'bearer',
  outputBudget: 0,
  enableToolSearch: false,
  disableBetaHeaders: false,
  keepToolMedia: true,
  context: { main: 0, oneM: {} },
  modelMapping: {},
  json: {},
});

export default function Models() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<ModelRecord[]>([]);
  const [providers, setProviders] = useState<Provider[]>([]);
  const [editing, setEditing] = useState<Partial<ModelRecord> | null>(null);
  const [settings, setSettings] = useState<ModelSettings>(emptySettings());
  const [jsonText, setJsonText] = useState('{}');
  const [showAdvanced, setShowAdvanced] = useState(false);
  const [remoteModels, setRemoteModels] = useState<string[]>([]);
  const [fetching, setFetching] = useState(false);
  const [testing, setTesting] = useState(false);

  const load = async () => {
    try {
      const [m, p] = await Promise.all([
        api.get<ModelRecord[]>('/api/v1/models'),
        api.get<Provider[]>('/api/v1/providers'),
      ]);
      setItems(m);
      setProviders(p);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const provName = (id: string) => providers.find((p) => p.id === id)?.name || id;

  const openNew = () => {
    const s = emptySettings();
    setEditing({ providerId: providers[0]?.id || '', protocol: 'openai_chat', type: 'chat', enabled: true });
    setSettings(s);
    setJsonText('{}');
    setRemoteModels([]);
  };

  const openEdit = (m: ModelRecord) => {
    const s = { ...emptySettings(), ...(m.settings || {}) } as ModelSettings;
    s.context = { ...emptySettings().context, ...(m.settings?.context || {}) };
    s.modelMapping = { ...(m.settings?.modelMapping || {}) };
    s.json = { ...(m.settings?.json || {}) };
    setEditing(m);
    setSettings(s);
    setJsonText(JSON.stringify(s.json || {}, null, 2));
    setRemoteModels([]);
  };

  const currentProvider = providers.find((p) => p.id === editing?.providerId);

  const fetchModels = async () => {
    if (!editing?.providerId) { toast.error(zh ? '请先选择服务商' : 'Select a provider first'); return; }
    setFetching(true);
    try {
      const r = await api.post<any>('/api/v1/providers/models/list', { providerId: editing.providerId });
      if (r.ok && Array.isArray(r.models) && r.models.length) {
        setRemoteModels(r.models);
        toast.success(zh ? `获取到 ${r.models.length} 个模型` : `Fetched ${r.models.length} models`);
      } else {
        toast.error(r.message || (zh ? '未获取到模型，请确认已填写 API Key' : 'No models returned; check API key'));
      }
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setFetching(false);
    }
  };

  const testConn = async () => {
    if (!editing?.providerId) { toast.error(zh ? '请先选择服务商' : 'Select a provider first'); return; }
    setTesting(true);
    try {
      const r = await api.post<any>('/api/v1/providers/test', { providerId: editing.providerId });
      if (r.ok) toast.success(zh ? `连接成功（${r.status}）` : `Connection OK (${r.status})`);
      else toast.error(zh ? `连接失败：${r.message || r.status || '未知'}` : `Failed: ${r.message || r.status || 'unknown'}`);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setTesting(false);
    }
  };

  // Blank clears the key so the alias inherits context.main instead of being
  // persisted as 0.
  const setCtx = (k: string, v: number | undefined) =>
    setSettings((s) => {
      const context: any = { ...s.context };
      if (v === undefined || Number.isNaN(v)) delete context[k];
      else context[k] = v;
      return { ...s, context };
    });
  const setOneM = (a: Alias, v: boolean) =>
    setSettings((s) => ({ ...s, context: { ...s.context, oneM: { ...(s.context?.oneM || {}), [a]: v } } }));
  const setMapping = (a: Alias, v: string) =>
    setSettings((s) => ({ ...s, modelMapping: { ...(s.modelMapping || {}), [a]: v } }));

  const save = async () => {
    if (!editing) return;
    let parsedJson: any = {};
    try {
      parsedJson = jsonText.trim() ? JSON.parse(jsonText) : {};
    } catch {
      toast.error(zh ? '设置 JSON 格式无效' : 'Settings JSON is invalid');
      return;
    }
    const merged: ModelSettings = { ...settings, json: parsedJson };
    // Drop empty alias windows so they inherit context.main instead of 0.
    const ctx: any = { ...(merged.context || {}) };
    for (const k of Object.keys(ctx)) {
      if (k === 'oneM') continue;
      if (ctx[k] === undefined || ctx[k] === null || ctx[k] === '') delete ctx[k];
    }
    merged.context = ctx;
    const payload: any = { ...editing, settings: merged };
    // Mirror the main context into the legacy contextLength column.
    if (merged.context?.main) payload.contextLength = merged.context.main;
    try {
      if (editing.id) await api.put(`/api/v1/models/${editing.id}`, payload);
      else await api.post('/api/v1/models', payload);
      toast.success(zh ? '模型已保存' : 'Model saved');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (m: ModelRecord) => {
    if (!confirm(zh ? `确定删除模型"${m.modelId}"？` : `Delete model "${m.modelId}"?`)) return;
    try {
      await api.del(`/api/v1/models/${m.id}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const modelOptions = remoteModels.length
    ? remoteModels
    : Array.from(new Set([editing?.modelId || '', ...items.map((m) => m.modelId)].filter(Boolean)));

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '通过代理可用的模型，含协议转换、模型映射与定价。' : 'Models exposed through the proxy, with protocol conversion, mapping and pricing.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={openNew} disabled={providers.length === 0}>
          + {zh ? '新增模型' : 'Add Model'}
        </button>
      </div>

      {providers.length === 0 && <div className="card"><Empty>{zh ? '请先创建一个服务商。' : 'Create a provider first.'}</Empty></div>}

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有配置模型。' : 'No models configured.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th>{zh ? '模型 ID' : 'Model ID'}</th>
                <th>{zh ? '服务商' : 'Provider'}</th>
                <th>{zh ? 'API 格式' : 'API format'}</th>
                <th>{zh ? '上下文长度' : 'Context'}</th>
                <th>{zh ? '定价' : 'Pricing'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((m) => (
                <tr key={m.id} style={{ cursor: 'default' }}>
                  <td className="mono"><strong>{m.modelId}</strong><div className="faint small">{m.name}</div></td>
                  <td className="dim small">{provName(m.providerId)}</td>
                  <td><Badge kind="blue">{m.settings?.apiFormat || m.protocol}</Badge></td>
                  <td>{m.contextLength ? m.contextLength.toLocaleString() : '—'}</td>
                  <td className="small">
                    <div className="mono">{zh ? '输入（未命中缓存）' : 'Input (miss)'}: {m.priceInput} {currencyName(m.currency, zh)}/{priceUnitLabel(m.priceUnit, zh)}</div>
                    <div className="mono">{zh ? '输入（命中缓存）' : 'Input (hit)'}: {m.priceCache || 0} {currencyName(m.currency, zh)}/{priceUnitLabel(m.priceUnit, zh)}</div>
                    <div className="mono">{zh ? '输出' : 'Output'}: {m.priceOutput} {currencyName(m.currency, zh)}/{priceUnitLabel(m.priceUnit, zh)}</div>
                  </td>
                  <td className="nowrap" style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => openEdit(m)}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn sm danger" onClick={() => del(m)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}

      {editing && (
        <Modal
          title={editing.id ? (zh ? '编辑模型' : 'Edit Model') : (zh ? '新增模型' : 'Add Model')}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={save}>{editing.id ? (zh ? '保存' : 'Save') : (zh ? '添加' : 'Add')}</button>}
        >
          <div className="form-group">
            <label>{zh ? '配置名称' : 'Config name'} <span className="faint">*</span></label>
            <input value={editing.name || ''} onChange={(e) => setEditing({ ...editing, name: e.target.value })} placeholder={zh ? '例如 生产主模型' : 'e.g. Production main'} />
          </div>

          <div className="form-row">
            <div>
              <label><Term term="provider">{zh ? '服务商' : 'Provider'}</Term></label>
              <Select value={editing.providerId} onChange={(e) => setEditing({ ...editing, providerId: e.target.value })}>
                {providers.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
              </Select>
            </div>
            <div>
              <label>{zh ? '类型' : 'Type'}</label>
              <Select value={editing.type || 'chat'} onChange={(e) => setEditing({ ...editing, type: e.target.value })}>
                <option value="chat">{zh ? '对话' : 'chat'}</option>
                <option value="embedding">{zh ? '向量' : 'embedding'}</option>
                <option value="image">{zh ? '图像' : 'image'}</option>
              </Select>
            </div>
          </div>

          <div className="form-group">
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              {zh ? '模型映射' : 'Model mapping'}
              <button className="btn sm" type="button" onClick={fetchModels} disabled={fetching}>
                {fetching ? <span className="spin" /> : (zh ? '获取模型' : 'Fetch models')}
              </button>
            </label>
            <div className="faint small" style={{ marginBottom: 6 }}>
              {zh ? '要填写 API Key 才能获取模型列表（在服务商中配置）。' : 'An API key (configured on the provider) is required to list models.'}
            </div>
            <input
              list="remote-models"
              value={editing.modelId || ''}
              onChange={(e) => setEditing({ ...editing, modelId: e.target.value })}
              placeholder={zh ? '主模型 ID（例如 deepseek-v4-flash）' : 'Main model id'}
            />
            <datalist id="remote-models">
              {modelOptions.map((m) => <option key={m} value={m} />)}
            </datalist>
          </div>

          {ALIASES.filter((a) => a !== 'main').map((a) => (
            <div className="form-group" key={a}>
              <label>{aliasLabel(a, zh)} {zh ? '模型' : 'model'}</label>
              <div style={{ display: 'flex', gap: 8, alignItems: 'center' }}>
                <input
                  style={{ flex: 1 }}
                  value={settings.modelMapping?.[a] || ''}
                  onChange={(e) => setMapping(a, e.target.value)}
                  placeholder={a === 'fable'
                    ? (zh ? '留空则由 Claude Code 决定' : 'Leave blank to let Claude Code decide')
                    : (zh ? '留空则与主模型相同' : 'Leave blank to use the main model')}
                />
                <label style={{ display: 'flex', alignItems: 'center', gap: 4, whiteSpace: 'nowrap' }}>
                  <input
                    type="checkbox"
                    style={{ width: 'auto' }}
                    checked={!!settings.context?.oneM?.[a]}
                    onChange={(e) => setOneM(a, e.target.checked)}
                  />
                  1M
                </label>
              </div>
            </div>
          ))}
          <div className="faint small" style={{ marginTop: -4, marginBottom: 8 }}>
            <Term term="oneM">{zh ? '[1M]' : '[1M]'}</Term>{' '}
            {zh ? '只在该模型端点确实提供 100 万 token 上下文时勾选；勾错会让自动压缩的阈值判断失效。' : 'Only check if the endpoint truly offers a 1M-token context; a wrong value breaks auto-compaction thresholds.'}
          </div>

          <div className="form-row">
            <div>
              <label>{zh ? 'API 格式' : 'API format'}</label>
              <Select value={settings.apiFormat || 'anthropic'} onChange={(e) => setSettings({ ...settings, apiFormat: e.target.value })}>
                {API_FORMATS.map((f) => <option key={f.value} value={f.value}>{zh ? f.zh : f.en}</option>)}
              </Select>
            </div>
            <div>
              <label><Term term="authVariable">{zh ? '认证变量' : 'Auth variable'}</Term></label>
              <Select value={settings.authMode || 'bearer'} onChange={(e) => setSettings({ ...settings, authMode: e.target.value })}>
                {AUTH_MODES.map((f) => <option key={f.value} value={f.value} title={zh ? f.zhExplain : f.enExplain}>{zh ? f.zh : f.en}</option>)}
              </Select>
              <div className="faint small" style={{ marginTop: 6 }}>
                {(() => {
                  const m = AUTH_MODES.find((f) => f.value === (settings.authMode || 'bearer'));
                  return m ? (zh ? m.zhExplain : m.enExplain) : null;
                })()}
              </div>
            </div>
          </div>

          <div className="form-group">
            <label>{zh ? '回复输出预算（留空自动）' : 'Response output budget (blank = auto)'}</label>
            <input
              type="number"
              min={0}
              value={settings.outputBudget || 0}
              onChange={(e) => setSettings({ ...settings, outputBudget: Number(e.target.value) })}
            />
            <div className="faint small">{zh ? '普通回复请求的最大输出 token 数，留空自动选择；后台短请求仍使用较小预算。' : 'Max output tokens for normal replies; leave blank to choose automatically.'}</div>
          </div>

          <div className="form-row">
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={!!settings.enableToolSearch} onChange={(e) => setSettings({ ...settings, enableToolSearch: e.target.checked })} />
              {zh ? '启用 Tool Search' : 'Enable Tool Search'}
            </label>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={!!settings.disableBetaHeaders} onChange={(e) => setSettings({ ...settings, disableBetaHeaders: e.target.checked })} />
              {zh ? '关闭实验性 Beta 头' : 'Disable experimental beta headers'}
            </label>
          </div>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginBottom: 8 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={settings.keepToolMedia !== false} onChange={(e) => setSettings({ ...settings, keepToolMedia: e.target.checked })} />
            {zh ? '保留工具结果中的媒体' : 'Keep media in tool results'}
          </label>

          <div className="card" style={{ padding: 8, marginBottom: 8 }}>
            <button className="btn sm" type="button" onClick={() => setShowAdvanced((v) => !v)}>
              {showAdvanced ? '▾' : '▸'} {zh ? '上下文与自动压缩' : 'Context & auto-compaction'}
            </button>
            {showAdvanced && (
              <div style={{ marginTop: 8 }}>
                <div className="faint small" style={{ marginBottom: 8 }}>
                  {zh ? '自动识别已配置模型；未知模型使用内置兜底。只有服务商调整限制或使用自定义模型 ID 时才需要修改。' : 'Models are auto-detected; unknown models use the built-in fallback.'}
                </div>
                {ALIASES.map((a) => (
                  <div className="form-row" key={a}>
                    <div>
                      <label><Term term="contextWindow">{aliasLabel(a, zh)} {zh ? '上下文窗口' : 'context window'}</Term></label>
                      {a === 'main' ? (
                        <input
                          type="number"
                          min={0}
                          value={settings.context?.main || 0}
                          onChange={(e) => setCtx('main', e.target.value === '' ? undefined : Number(e.target.value))}
                          placeholder="200000"
                        />
                      ) : (
                        <input
                          type="number"
                          min={0}
                          value={settings.context?.[a] ?? ''}
                          onChange={(e) => setCtx(a, e.target.value === '' ? undefined : Number(e.target.value))}
                          placeholder={zh ? '留空 = 与主模型相同' : 'Blank = same as main model'}
                        />
                      )}
                    </div>
                  </div>
                ))}
                <div className="form-group">
                  <label>{zh ? '未知模型兜底窗口（可选）' : 'Unknown-model fallback window (optional)'}</label>
                  <input
                    type="number"
                    min={0}
                    value={settings.context?.fallback ?? ''}
                    onChange={(e) => setCtx('fallback', e.target.value === '' ? undefined : Number(e.target.value))}
                    placeholder={zh ? '留空 = 与主模型相同' : 'Blank = same as main model'}
                  />
                  <div className="faint small">{zh ? '无法识别上下文窗口的模型直接使用该值；已识别的模型取两者较小值，所以只能调低、不能调高。留空则回退到主模型窗口。' : 'Used directly for unknown models; for known models the smaller of the two wins. Blank falls back to the main model window.'}</div>
                </div>
              </div>
            )}
          </div>

          <div className="form-group">
            <label>{zh ? '设置 JSON（合并进上游请求）' : 'Settings JSON (merged into upstream request)'}</label>
            <textarea
              className="mono"
              rows={5}
              value={jsonText}
              onChange={(e) => setJsonText(e.target.value)}
              placeholder='{"skipWebFetchPreflight": true, "defaultEffort": "medium"}'
            />
          </div>

          <div className="form-row">
            <div>
              <label>{zh ? '上下文长度' : 'Context length'}</label>
              <input type="number" value={editing.contextLength || 0} onChange={(e) => setEditing({ ...editing, contextLength: Number(e.target.value) })} />
            </div>
            <div>
              <label>{zh ? '最大输出' : 'Max output'}</label>
              <input type="number" value={editing.maxOutput || 0} onChange={(e) => setEditing({ ...editing, maxOutput: Number(e.target.value) })} />
            </div>
          </div>
          <div className="form-row">
            <div>
              <label>{zh ? '输入（未命中缓存）' : 'Input (cache miss)'}</label>
              <input type="number" step="0.01" value={editing.priceInput || 0} onChange={(e) => setEditing({ ...editing, priceInput: Number(e.target.value) })} />
              <div className="faint small">{zh ? '单位：' : 'Unit: '}{currencyName(editing.currency || 'USD', zh)}/{priceUnitLabel(editing.priceUnit, zh)}</div>
            </div>
            <div>
              <label>{zh ? '输入（命中缓存）' : 'Input (cache hit)'}</label>
              <input type="number" step="0.01" value={editing.priceCache || 0} onChange={(e) => setEditing({ ...editing, priceCache: Number(e.target.value) })} />
              <div className="faint small">{zh ? '单位：' : 'Unit: '}{currencyName(editing.currency || 'USD', zh)}/{priceUnitLabel(editing.priceUnit, zh)}</div>
            </div>
          </div>
          <div className="form-row">
            <div>
              <label>{zh ? '输出' : 'Output'}</label>
              <input type="number" step="0.01" value={editing.priceOutput || 0} onChange={(e) => setEditing({ ...editing, priceOutput: Number(e.target.value) })} />
              <div className="faint small">{zh ? '单位：' : 'Unit: '}{currencyName(editing.currency || 'USD', zh)}/{priceUnitLabel(editing.priceUnit, zh)}</div>
            </div>
            <div />
          </div>
          <div className="form-group">
            <label>{zh ? '备注' : 'Notes'}</label>
            <textarea value={editing.notes || ''} onChange={(e) => setEditing({ ...editing, notes: e.target.value })} rows={2} />
          </div>

          <div className="form-row" style={{ alignItems: 'center' }}>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={editing.enabled !== false} onChange={(e) => setEditing({ ...editing, enabled: e.target.checked })} />
              {zh ? '启用' : 'Enabled'}
            </label>
            <button className="btn sm" type="button" onClick={testConn} disabled={testing}>
              {testing ? <span className="spin" /> : (zh ? '测试连接' : 'Test connection')}
            </button>
          </div>
        </Modal>
      )}
    </div>
  );
}

import { useEffect, useState } from 'react';
import { api, Provider, ProviderSettings } from '../api';
import { Modal, Empty, Badge, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

const PROTOCOLS = ['openai_chat', 'openai_responses', 'anthropic', 'gemini'];

const blank = (): Partial<Provider> => ({
  name: '',
  category: 'openai',
  protocol: 'openai_chat',
  baseUrl: 'https://api.openai.com/v1',
  defaultModel: '',
  timeoutMs: 60000,
  retries: 0,
  retryIntervalMs: 1000,
  enabled: true,
  failoverGroup: '',
  priority: 100,
  networkMode: 'global',
  notes: '',
  settings: {},
});

const NETWORK_MODES = [
  { value: 'global', zh: '跟随全局', en: 'Use global' },
  { value: 'direct', zh: '直连', en: 'Direct' },
  { value: 'manual', zh: '手动', en: 'Manual' },
];

export default function Providers() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<Provider[]>([]);
  const [editing, setEditing] = useState<Partial<Provider> | null>(null);
  const [apiKey, setApiKey] = useState('');
  const [settings, setSettings] = useState<ProviderSettings>({});
  const [imageKey, setImageKey] = useState('');
  const [jsonText, setJsonText] = useState('{}');
  const [testing, setTesting] = useState<string | null>(null);

  const load = async () => {
    try {
      setItems(await api.get<Provider[]>('/api/v1/providers'));
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const openNew = () => {
    setEditing(blank());
    setApiKey('');
    setSettings({ image: { enabled: true, protocol: 'openai_images', model: 'gpt-image-2' } });
    setImageKey('');
    setJsonText('{}');
  };

  const openEdit = (p: Provider) => {
    const s: ProviderSettings = { ...(p.settings || {}) };
    s.image = { ...(s.image || {}) };
    delete s.image.apiKey;
    setEditing(p);
    setApiKey('');
    setSettings(s);
    setImageKey('');
    setJsonText(JSON.stringify(s.json || {}, null, 2));
  };

  const save = async () => {
    if (!editing) return;
    let parsedJson: any = {};
    try {
      parsedJson = jsonText.trim() ? JSON.parse(jsonText) : {};
    } catch {
      toast.error(zh ? '设置 JSON 格式无效' : 'Settings JSON is invalid');
      return;
    }
    const mergedSettings: ProviderSettings = { ...settings, json: parsedJson };
    if (mergedSettings.image && imageKey) mergedSettings.image.apiKey = imageKey;
    const payload = { ...editing, settings: mergedSettings };
    try {
      let saved: Provider;
      if (editing.id) {
        saved = await api.put<Provider>(`/api/v1/providers/${editing.id}`, payload);
      } else {
        saved = await api.post<Provider>('/api/v1/providers', payload);
      }
      if (apiKey) {
        await api.put(`/api/v1/providers/${saved.id}/key`, { apiKey });
      }
      toast.success(zh ? '服务商已保存' : 'Provider saved');
      setEditing(null);
      setApiKey('');
      setImageKey('');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (p: Provider) => {
    if (!confirm(zh ? `确定删除服务商"${p.name}"？` : `Delete provider "${p.name}"?`)) return;
    try {
      await api.del(`/api/v1/providers/${p.id}`);
      toast.success(zh ? '已删除' : 'Deleted');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const test = async (p: Provider) => {
    setTesting(p.id);
    try {
      const r = await api.post<any>(`/api/v1/providers/${p.id}/test`, { model: p.defaultModel });
      if (r.ok) toast.success(zh ? `连接成功（${r.status}）` : `Connection OK (${r.status})`);
      else toast.error(zh ? `连接失败：${r.error || r.status || '未知'}` : `Connection failed: ${r.error || r.status || 'unknown'}`);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setTesting(null);
    }
  };

  const img = settings.image || {};
  const setImg = (patch: Partial<NonNullable<ProviderSettings['image']>>) =>
    setSettings((s) => ({ ...s, image: { ...(s.image || {}), ...patch } }));

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">
          {zh ? '上游模型服务商。API 密钥使用 Windows DPAPI 加密存储，界面不显示明文。' : 'Upstream model providers. API keys are encrypted with Windows DPAPI.'}
        </span>
        <div className="spacer" />
        <button className="btn primary" onClick={openNew}>+ {zh ? '新增服务商' : 'Add Provider'}</button>
      </div>

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有配置服务商。新增一个即可把请求转发到真实模型。' : 'No providers configured. Add one to start forwarding to a real model.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th>{zh ? '名称' : 'Name'}</th>
                <th><Term term="protocol">{zh ? '协议' : 'Protocol'}</Term></th>
                <th>{zh ? '接口地址' : 'Base URL'}</th>
                <th><Term term="apiKey">{zh ? '密钥' : 'Key'}</Term></th>
                <th>{zh ? '网络' : 'Network'}</th>
                <th>{zh ? '启用' : 'Enabled'}</th>
                <th>{zh ? '健康' : 'Health'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((p) => (
                <tr key={p.id} style={{ cursor: 'default' }}>
                  <td><strong>{p.name}</strong><div className="faint small">{p.defaultModel}</div></td>
                  <td><Badge kind="blue">{p.protocol}</Badge></td>
                  <td className="mono dim small">{p.baseUrl}</td>
                  <td>{p.hasKey ? <Badge kind="green">{zh ? '已配置' : 'set'}</Badge> : <Badge kind="orange">{zh ? '未配置' : 'missing'}</Badge>}</td>
                  <td className="dim small">{p.networkMode || 'global'}</td>
                  <td>{p.enabled ? <Badge kind="green">{zh ? '开' : 'on'}</Badge> : <Badge kind="gray">{zh ? '关' : 'off'}</Badge>}</td>
                  <td><Badge kind={p.healthStatus === 'healthy' ? 'green' : p.healthStatus === 'unhealthy' ? 'red' : p.healthStatus === 'degraded' ? 'orange' : 'gray'}>{p.healthStatus || 'unknown'}</Badge></td>
                  <td className="nowrap" style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => test(p)} disabled={testing === p.id}>
                      {testing === p.id ? <span className="spin" /> : zh ? '测试' : 'Test'}
                    </button>{' '}
                    <button className="btn sm" onClick={() => openEdit(p)}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn sm danger" onClick={() => del(p)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}

      {editing && (
        <Modal
          title={editing.id ? (zh ? '编辑服务商' : 'Edit Provider') : (zh ? '新增服务商' : 'Add Provider')}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={save}>{zh ? '保存' : 'Save'}</button>}
        >
          <div className="form-group">
            <label>{zh ? '名称' : 'Name'}</label>
            <input value={editing.name || ''} onChange={(e) => setEditing({ ...editing, name: e.target.value })} />
          </div>
          <div className="form-row">
            <div>
              <label><Term term="protocol">{zh ? '协议' : 'Protocol'}</Term></label>
              <Select value={editing.protocol} onChange={(e) => setEditing({ ...editing, protocol: e.target.value })}>
                {PROTOCOLS.map((p) => <option key={p} value={p}>{p}</option>)}
              </Select>
            </div>
            <div>
              <label>{zh ? '超时（毫秒）' : 'Timeout (ms)'}</label>
              <input type="number" value={editing.timeoutMs || 60000} onChange={(e) => setEditing({ ...editing, timeoutMs: Number(e.target.value) })} />
            </div>
          </div>
          <div className="form-row">
            <div>
              <label>{zh ? '重试次数' : 'Retries'}</label>
              <input type="number" min={0} value={editing.retries ?? 0} onChange={(e) => setEditing({ ...editing, retries: Number(e.target.value) })} />
            </div>
            <div>
              <label>{zh ? '重试间隔（毫秒）' : 'Retry interval (ms)'}</label>
              <input type="number" min={0} value={editing.retryIntervalMs ?? 1000} onChange={(e) => setEditing({ ...editing, retryIntervalMs: Number(e.target.value) })} />
            </div>
          </div>
          <div className="form-row">
            <div>
              <label>{zh ? '故障转移组' : 'Failover group'}</label>
              <input value={editing.failoverGroup || ''} onChange={(e) => setEditing({ ...editing, failoverGroup: e.target.value })} placeholder="shared-pool" />
            </div>
            <div>
              <label>{zh ? '优先级（越小越高）' : 'Priority (lower first)'}</label>
              <input type="number" value={editing.priority ?? 100} onChange={(e) => setEditing({ ...editing, priority: Number(e.target.value) })} />
            </div>
          </div>
          <div className="form-group">
            <label>{zh ? '接口地址' : 'Base URL'}</label>
            <input value={editing.baseUrl || ''} onChange={(e) => setEditing({ ...editing, baseUrl: e.target.value })} />
          </div>
          <div className="form-group">
            <label>{zh ? '默认模型' : 'Default model'}</label>
            <input value={editing.defaultModel || ''} onChange={(e) => setEditing({ ...editing, defaultModel: e.target.value })} />
          </div>
          <div className="form-group">
            <label><Term term="apiKey">{zh ? 'API 密钥' : 'API Key'}</Term> {editing.hasKey && <span className="faint">{zh ? '（留空则保持当前密钥）' : '(leave blank to keep current)'}</span>}</label>
            <input type="password" value={apiKey} onChange={(e) => setApiKey(e.target.value)} placeholder="sk-…" />
          </div>

          <div className="form-group">
            <label>{zh ? '网络代理' : 'Network proxy'}</label>
            <Select value={editing.networkMode || 'global'} onChange={(e) => setEditing({ ...editing, networkMode: e.target.value })}>
              {NETWORK_MODES.map((m) => <option key={m.value} value={m.value}>{zh ? m.zh : m.en}</option>)}
            </Select>
            <div className="faint small">{zh ? '仅作用于该提供商的上游请求，不影响其余提供商与全局网络代理。' : 'Applies only to this provider’s upstream requests.'}</div>
          </div>
          {editing.networkMode === 'manual' && (
            <div className="form-group">
              <label>{zh ? '代理地址' : 'Proxy URL'}</label>
              <input value={editing.proxyUrl || ''} onChange={(e) => setEditing({ ...editing, proxyUrl: e.target.value })} placeholder="http://127.0.0.1:7890" />
            </div>
          )}

          <div className="card" style={{ padding: 8, marginBottom: 8 }}>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={img.enabled !== false} onChange={(e) => setImg({ enabled: e.target.checked })} />
              {zh ? '启用图片生成' : 'Enable image generation'}
            </label>
            <div className="faint small" style={{ marginBottom: 8 }}>
              {zh ? '允许聊天通过该服务商生成和编辑图片，凭证保存在服务商设置中，不写进 Skill。' : 'Allow chat to generate/edit images through this provider; credentials stay in provider settings.'}
            </div>
            {img.enabled !== false && (
              <>
                <div className="form-row">
                  <div>
                    <label>{zh ? '图片 API 协议' : 'Image API protocol'}</label>
                    <Select value={img.protocol || 'openai_images'} onChange={(e) => setImg({ protocol: e.target.value })}>
                      <option value="openai_images">{zh ? 'OpenAI 兼容 Images' : 'OpenAI-compatible Images'}</option>
                    </Select>
                  </div>
                  <div>
                    <label>{zh ? '生图模型' : 'Image model'} <span className="faint">*</span></label>
                    <input value={img.model || ''} onChange={(e) => setImg({ model: e.target.value })} placeholder="gpt-image-2" />
                  </div>
                </div>
                <div className="form-group">
                  <label>{zh ? '生图 API 地址（可选）' : 'Image API base URL (optional)'}</label>
                  <input value={img.baseUrl || ''} onChange={(e) => setImg({ baseUrl: e.target.value })} placeholder={zh ? '留空则复用聊天服务商的接口地址' : 'Blank = reuse chat base URL'} />
                </div>
                <div className="form-group">
                  <label>{zh ? '生图 API Key（可选）' : 'Image API key (optional)'} {img.hasApiKey && <span className="faint">{zh ? '（已配置，留空保持）' : '(set; blank keeps)'}</span>}</label>
                  <input type="password" value={imageKey} onChange={(e) => setImageKey(e.target.value)} placeholder={zh ? '留空则复用聊天服务商的 API Key' : 'Blank = reuse chat API key'} />
                </div>
              </>
            )}
          </div>

          <div className="form-group">
            <label>{zh ? '设置 JSON（默认服务商时写入 settings.json）' : 'Settings JSON'}</label>
            <textarea
              className="mono"
              rows={4}
              value={jsonText}
              onChange={(e) => setJsonText(e.target.value)}
              placeholder='{"defaultEffort": "medium"}'
            />
            <div className="faint small">{zh ? '此服务商设为默认后 ~/.claude/settings.json 的内容；保存不会改动当前默认服务商。' : 'Written to settings.json when this provider is set as default.'}</div>
          </div>

          <div className="form-group">
            <label>{zh ? '备注' : 'Notes'}</label>
            <textarea value={editing.notes || ''} onChange={(e) => setEditing({ ...editing, notes: e.target.value })} rows={2} />
          </div>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={editing.enabled !== false} onChange={(e) => setEditing({ ...editing, enabled: e.target.checked })} />
            {zh ? '启用' : 'Enabled'}
          </label>
        </Modal>
      )}
    </div>
  );
}

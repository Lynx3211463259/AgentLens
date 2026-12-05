import { useEffect, useState } from 'react';
import { api, Rule } from '../api';
import { Modal, Empty, Badge, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term, GLOSSARY } from '../i18n';

const COND_TYPES = [
  'keyword', 'user_prompt', 'system_prompt', 'model', 'provider', 'agent',
  'path', 'method', 'stream', 'body_size', 'tool_name', 'json_path', 'header',
];
const OPS = ['contains', 'not_contains', 'equals', 'not_equals', 'regex', 'gt', 'lt', 'gte', 'lte', 'exists'];
const ACTIONS = ['allow', 'block', 'intercept', 'mock', 'modify_model', 'modify_param', 'modify_prompt', 'add_tag', 'notify'];

// map raw code -> glossary key
const COND_TERM: Record<string, string> = {
  keyword: 'keyword', user_prompt: 'userPrompt', system_prompt: 'systemPrompt', model: 'model',
  provider: 'provider', agent: 'agent', path: 'path', method: 'method', stream: 'stream',
  body_size: 'bodySize', tool_name: 'toolName', json_path: 'jsonPath', header: 'header',
};
const OP_TERM: Record<string, string> = {
  contains: 'contains', not_contains: 'notContains', equals: 'equals', not_equals: 'notEquals',
  regex: 'regex', gt: 'gt', lt: 'lt', gte: 'gte', lte: 'lte', exists: 'exists',
};
const ACT_TERM: Record<string, string> = {
  allow: 'allow', block: 'block', intercept: 'intercept', mock: 'mock', modify_model: 'modifyModel',
  modify_param: 'modifyParam', modify_prompt: 'modifyPrompt', add_tag: 'addTag', notify: 'notify',
};

const COND_ZH: Record<string, string> = {
  keyword: '关键词', user_prompt: '用户提示词', system_prompt: '系统提示词', model: '模型',
  provider: '服务商', agent: 'Agent', path: '路径', method: '方法', stream: '流式',
  body_size: '请求体大小', tool_name: '工具名', json_path: 'JSON 路径', header: '请求头',
};
const OP_ZH: Record<string, string> = {
  contains: '包含', not_contains: '不包含', equals: '等于', not_equals: '不等于',
  regex: '正则匹配', gt: '大于', lt: '小于', gte: '大于等于', lte: '小于等于', exists: '存在',
};
const ACT_ZH: Record<string, string> = {
  allow: '放行', block: '阻断', intercept: '拦截审核', mock: '返回模拟', modify_model: '改模型',
  modify_param: '改参数', modify_prompt: '改提示词', add_tag: '加标签', notify: '通知',
};

const blank = (): any => ({
  name: '',
  description: '',
  enabled: true,
  priority: 100,
  matchMode: 'all',
  conditions: [{ type: 'keyword', op: 'contains', value: '' }],
  actions: [{ type: 'block', params: {} }],
});

export default function Rules() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<Rule[]>([]);
  const [editing, setEditing] = useState<any | null>(null);
  const [simBody, setSimBody] = useState('{"model":"gpt-4o-mini","messages":[{"role":"user","content":"hello"}]}');
  const [simResult, setSimResult] = useState<any>(null);

  const load = async () => {
    try {
      setItems(await api.get<Rule[]>('/api/v1/rules'));
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const save = async () => {
    if (!editing) return;
    try {
      if (editing.id) await api.put(`/api/v1/rules/${editing.id}`, editing);
      else await api.post('/api/v1/rules', editing);
      toast.success(zh ? '规则已保存' : 'Rule saved');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (r: Rule) => {
    if (!confirm(zh ? `确定删除规则"${r.name}"？` : `Delete rule "${r.name}"?`)) return;
    try {
      await api.del(`/api/v1/rules/${r.id}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const simulate = async () => {
    try {
      const body = JSON.parse(simBody);
      const r = await api.post('/api/v1/rules/simulate', { body, model: body.model || '' });
      setSimResult(r);
    } catch (e: any) {
      toast.error(e.message === 'Unexpected end of JSON input' ? (zh ? 'JSON 格式无效' : 'Invalid JSON') : e.message);
    }
  };

  const updCond = (i: number, patch: any) => {
    const c = [...editing.conditions];
    c[i] = { ...c[i], ...patch };
    setEditing({ ...editing, conditions: c });
  };
  const updAct = (i: number, type: string) => {
    const a = [...editing.actions];
    a[i] = { ...a[i], type };
    setEditing({ ...editing, actions: a });
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? <><Term term="rule">规则</Term>匹配<Term term="request">请求</Term>，可在转发前对其阻断、<Term term="interception">拦截</Term>、<Term term="mock">模拟</Term>或改写。</> : <><Term term="rule">Rules</Term> match <Term term="request">requests</Term> and can block, <Term term="interception">intercept</Term>, <Term term="mock">mock</Term>, or rewrite them before forwarding.</>}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing(blank())}>+ {zh ? '新增规则' : 'Add Rule'}</button>
      </div>

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有规则。所有请求将原样通过。' : 'No rules. Requests pass through untouched.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th><Term term="priority">{zh ? '优先级' : 'Priority'}</Term></th>
                <th>{zh ? '名称' : 'Name'}</th>
                <th><Term term="condition">{zh ? '条件' : 'Conditions'}</Term></th>
                <th><Term term="action">{zh ? '动作' : 'Actions'}</Term></th>
                <th>{zh ? '启用' : 'Enabled'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((r) => (
                <tr key={r.id} style={{ cursor: 'default' }}>
                  <td>{r.priority}</td>
                  <td><strong>{r.name}</strong><div className="faint small">{r.description}</div></td>
                  <td className="small">
                    {r.conditions.map((c: any, i: number) => (
                      <span key={i} className="chip">{zh ? COND_ZH[c.type] || c.type : c.type} {zh ? OP_ZH[c.op] || c.op : c.op} "{c.value}"</span>
                    ))}
                  </td>
                  <td>
                    {r.actions.map((a: any, i: number) => (
                      <Badge key={i} kind={a.type === 'block' ? 'red' : a.type === 'mock' ? 'purple' : 'blue'}>{zh ? ACT_ZH[a.type] || a.type : a.type}</Badge>
                    ))}
                  </td>
                  <td>{r.enabled ? <Badge kind="green">{zh ? '开' : 'on'}</Badge> : <Badge kind="gray">{zh ? '关' : 'off'}</Badge>}</td>
                  <td style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => setEditing(JSON.parse(JSON.stringify(r)))}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn sm danger" onClick={() => del(r)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}

      <div className="card" style={{ marginTop: 16 }}>
        <h3 className="card-title">{zh ? '支持的匹配条件' : 'Supported match conditions'}</h3>
        <div className="split">
          <div>
            <div className="small dim" style={{ marginBottom: 6 }}><Term term="condition">{zh ? '条件类型' : 'Condition types'}</Term></div>
            <ul style={{ listStyle: 'none', padding: 0, margin: 0 }}>
              {COND_TYPES.map((t) => {
                const g = GLOSSARY[COND_TERM[t]];
                return (
                  <li key={t} style={{ marginBottom: 6 }}>
                    <Term term={COND_TERM[t]}>{zh ? COND_ZH[t] || t : t}</Term>{' '}
                    <span className="mono faint small">{t}</span>
                    <div className="faint small">{zh ? g?.zhExplain : g?.enExplain}</div>
                  </li>
                );
              })}
            </ul>
          </div>
          <div>
            <div className="small dim" style={{ marginBottom: 6 }}><Term term="operator">{zh ? '操作符' : 'Operators'}</Term></div>
            <ul style={{ listStyle: 'none', padding: 0, margin: 0 }}>
              {OPS.map((o) => {
                const g = GLOSSARY[OP_TERM[o]];
                return (
                  <li key={o} style={{ marginBottom: 6 }}>
                    <Term term={OP_TERM[o]}>{zh ? OP_ZH[o] || o : o}</Term>{' '}
                    <span className="mono faint small">{o}</span>
                    <div className="faint small">{zh ? g?.zhExplain : g?.enExplain}</div>
                  </li>
                );
              })}
            </ul>
          </div>
        </div>
        <div style={{ marginTop: 12 }}>
          <div className="small dim" style={{ marginBottom: 6 }}><Term term="action">{zh ? '动作' : 'Actions'}</Term></div>
          <ul style={{ listStyle: 'none', padding: 0, margin: 0 }}>
            {ACTIONS.map((a) => {
              const g = GLOSSARY[ACT_TERM[a]];
              return (
                <li key={a} style={{ marginBottom: 6 }}>
                  <Term term={ACT_TERM[a]}>{zh ? ACT_ZH[a] || a : a}</Term>{' '}
                  <span className="mono faint small">{a}</span>
                  <div className="faint small">{zh ? g?.zhExplain : g?.enExplain}</div>
                </li>
              );
            })}
          </ul>
        </div>
        <div className="faint small" style={{ marginTop: 8 }}>
          <Term term="matchMode">{zh ? '匹配方式' : 'Match mode'}</Term>
          {' — '}
          {zh ? 'all 需全部条件成立，any 任一条件成立即命中。' : 'all requires every condition, any matches on the first one.'}
        </div>
      </div>

      <div className="card" style={{ marginTop: 16 }}>
        <h3 className="card-title">{zh ? '规则模拟器' : 'Rule Simulator'}</h3>
        <div className="split">
          <div>
            <label>{zh ? '示例请求体' : 'Sample request body'}</label>
            <textarea value={simBody} onChange={(e) => setSimBody(e.target.value)} rows={8} />
            <button className="btn primary sm" style={{ marginTop: 8 }} onClick={simulate}>{zh ? '模拟' : 'Simulate'}</button>
          </div>
          <div>
            <label>{zh ? '命中的规则' : 'Matched rules'}</label>
            <div className="pre" style={{ maxHeight: 220 }}>
              {simResult ? JSON.stringify(simResult, null, 2) : (zh ? '运行模拟以查看哪些规则会命中。' : 'Run a simulation to see which rules match.')}
            </div>
          </div>
        </div>
      </div>

      {editing && (
        <Modal
          title={editing.id ? (zh ? '编辑规则' : 'Edit Rule') : (zh ? '新增规则' : 'Add Rule')}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={save}>{zh ? '保存' : 'Save'}</button>}
        >
          <div className="form-row">
            <div>
              <label>{zh ? '名称' : 'Name'}</label>
              <input value={editing.name} onChange={(e) => setEditing({ ...editing, name: e.target.value })} />
            </div>
            <div>
              <label><Term term="priority">{zh ? '优先级（数字越小越先执行）' : 'Priority (lower = first)'}</Term></label>
              <input type="number" value={editing.priority} onChange={(e) => setEditing({ ...editing, priority: Number(e.target.value) })} />
            </div>
          </div>
          <div className="form-group">
            <label><Term term="condition">{zh ? '匹配方式' : 'Match mode'}</Term></label>
            <Select value={editing.matchMode} onChange={(e) => setEditing({ ...editing, matchMode: e.target.value })}>
              <option value="all">{zh ? '满足全部条件' : 'all conditions'}</option>
              <option value="any">{zh ? '满足任一条件' : 'any condition'}</option>
            </Select>
          </div>

          <label><Term term="condition">{zh ? '条件' : 'Conditions'}</Term></label>
          {editing.conditions.map((c: any, i: number) => (
            <div className="form-row" key={i} style={{ marginBottom: 8 }}>
              <Select value={c.type} onChange={(e) => updCond(i, { type: e.target.value })}>
                {COND_TYPES.map((t) => <option key={t} value={t}>{zh ? COND_ZH[t] || t : t}</option>)}
              </Select>
              <Select value={c.op} onChange={(e) => updCond(i, { op: e.target.value })}>
                {OPS.map((o) => <option key={o} value={o}>{zh ? OP_ZH[o] || o : o}</option>)}
              </Select>
              <input placeholder={zh ? '值' : 'value'} value={c.value} onChange={(e) => updCond(i, { value: e.target.value })} />
              <button className="btn sm danger" style={{ flex: '0 0 auto' }} onClick={() => setEditing({ ...editing, conditions: editing.conditions.filter((_: any, j: number) => j !== i) })}>✕</button>
            </div>
          ))}
          <button className="btn sm" onClick={() => setEditing({ ...editing, conditions: [...editing.conditions, { type: 'keyword', op: 'contains', value: '' }] })}>+ {zh ? '条件' : 'condition'}</button>

          <label style={{ marginTop: 14 }}><Term term="action">{zh ? '动作' : 'Actions'}</Term></label>
          {editing.actions.map((a: any, i: number) => (
            <div className="form-row" key={i} style={{ marginBottom: 8 }}>
              <Select value={a.type} onChange={(e) => updAct(i, e.target.value)}>
                {ACTIONS.map((t) => <option key={t} value={t}>{zh ? ACT_ZH[t] || t : t}</option>)}
              </Select>
              {a.type === 'modify_model' && (
                <input placeholder={zh ? '新模型' : 'new model'} value={a.params?.model || ''} onChange={(e) => {
                  const acts = [...editing.actions]; acts[i] = { ...a, params: { ...a.params, model: e.target.value } }; setEditing({ ...editing, actions: acts });
                }} />
              )}
              {a.type === 'add_tag' && (
                <input placeholder={zh ? '标签' : 'tag'} value={a.params?.tag || ''} onChange={(e) => {
                  const acts = [...editing.actions]; acts[i] = { ...a, params: { ...a.params, tag: e.target.value } }; setEditing({ ...editing, actions: acts });
                }} />
              )}
              <button className="btn sm danger" style={{ flex: '0 0 auto' }} onClick={() => setEditing({ ...editing, actions: editing.actions.filter((_: any, j: number) => j !== i) })}>✕</button>
            </div>
          ))}
          <button className="btn sm" onClick={() => setEditing({ ...editing, actions: [...editing.actions, { type: 'block', params: {} }] })}>+ {zh ? '动作' : 'action'}</button>
        </Modal>
      )}
    </div>
  );
}

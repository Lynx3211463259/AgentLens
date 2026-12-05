import { useEffect, useState } from 'react';
import { api, MockScenario } from '../api';
import { Modal, Empty, Badge, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Mock() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [enabled, setEnabled] = useState(false);
  const [items, setItems] = useState<MockScenario[]>([]);
  const [editing, setEditing] = useState<any | null>(null);

  const load = async () => {
    try {
      const [st, sc] = await Promise.all([
        api.get<{ enabled: boolean }>('/api/v1/mock/status'),
        api.get<MockScenario[]>('/api/v1/mock/scenarios'),
      ]);
      setEnabled(st.enabled);
      setItems(sc);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const toggle = async (on: boolean) => {
    try {
      await api.post('/api/v1/mock/toggle', { enabled: on });
      setEnabled(on);
      toast.success(zh ? `模拟模式已${on ? '开启' : '关闭'}` : `Mock mode ${on ? 'enabled' : 'disabled'}`);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const save = async () => {
    if (!editing) return;
    try {
      const payload = {
        name: editing.name,
        description: editing.description,
        enabled: editing.enabled,
        match: safeParse(editing.matchText, {}),
        steps: (editing.steps || []).map((s: any) => ({
          kind: s.kind,
          statusCode: Number(s.statusCode),
          body: s.body,
          stream: s.stream,
          delayMs: Number(s.delayMs || 0),
        })),
      };
      if (editing.id) await api.put(`/api/v1/mock/scenarios/${editing.id}`, payload);
      else await api.post('/api/v1/mock/scenarios', payload);
      toast.success(zh ? '场景已保存' : 'Scenario saved');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (s: MockScenario) => {
    if (!confirm(zh ? `确定删除场景"${s.name}"？` : `Delete scenario "${s.name}"?`)) return;
    try {
      await api.del(`/api/v1/mock/scenarios/${s.id}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const reset = async (s: MockScenario) => {
    try {
      await api.post(`/api/v1/mock/scenarios/${s.id}/reset`);
      toast.success(zh ? '执行状态已重置' : 'Execution state reset');
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const openNew = () => setEditing({
    name: '', description: '', enabled: true,
    matchText: '{}',
    steps: [{ kind: 'text', statusCode: 200, body: '', stream: false, delayMs: 0 }],
  });

  const openEdit = async (s: MockScenario) => {
    try {
      const full = await api.get<any>(`/api/v1/mock/scenarios/${s.id}`);
      setEditing({
        ...full,
        matchText: JSON.stringify(full.match || {}, null, 2),
        steps: (full.steps || []).map((st: any) => ({ ...st })),
      });
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '开启模拟模式后，所有请求都在本地返回，不调用真实模型。' : 'When mock mode is on, all requests are served locally without a real model.'}</span>
        <label className="toggle" style={{ marginLeft: 12 }}>
          <input type="checkbox" checked={enabled} onChange={(e) => toggle(e.target.checked)} />
          <span className="slider" />
        </label>
        <span className={enabled ? 'badge purple' : 'badge gray'}>{enabled ? (zh ? '模拟开' : 'MOCK ON') : (zh ? '模拟关' : 'MOCK OFF')}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={openNew}>+ {zh ? '新增场景' : 'Add Scenario'}</button>
      </div>

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有模拟场景。新增一个即可编排固定响应。' : 'No mock scenarios. Add one to script canned responses.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th>{zh ? '名称' : 'Name'}</th>
                <th><Term term="match">{zh ? '匹配条件' : 'Match'}</Term></th>
                <th>{zh ? '步骤数' : 'Steps'}</th>
                <th>{zh ? '启用' : 'Enabled'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((s) => (
                <tr key={s.id} style={{ cursor: 'default' }}>
                  <td><strong>{s.name}</strong><div className="faint small">{s.description}</div></td>
                  <td className="mono small dim">{Object.keys(s.match || {}).length ? JSON.stringify(s.match) : (zh ? '总是匹配' : 'always')}</td>
                  <td>{s.steps?.length ?? 0}</td>
                  <td>{s.enabled ? <Badge kind="green">{zh ? '开' : 'on'}</Badge> : <Badge kind="gray">{zh ? '关' : 'off'}</Badge>}</td>
                  <td style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => reset(s)}>{zh ? '重置' : 'Reset'}</button>{' '}
                    <button className="btn sm" onClick={() => openEdit(s)}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn sm danger" onClick={() => del(s)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}

      {editing && (
        <Modal
          title={editing.id ? (zh ? '编辑场景' : 'Edit Scenario') : (zh ? '新增场景' : 'Add Scenario')}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={save}>{zh ? '保存' : 'Save'}</button>}
        >
          <div className="form-row">
            <div>
              <label>{zh ? '名称' : 'Name'}</label>
              <input value={editing.name} onChange={(e) => setEditing({ ...editing, name: e.target.value })} />
            </div>
            <div>
              <label>{zh ? '启用' : 'Enabled'}</label>
              <Select value={editing.enabled ? '1' : '0'} onChange={(e) => setEditing({ ...editing, enabled: e.target.value === '1' })}>
                <option value="1">{zh ? '是' : 'yes'}</option>
                <option value="0">{zh ? '否' : 'no'}</option>
              </Select>
            </div>
          </div>
          <div className="form-group">
            <label>{zh ? '描述' : 'Description'}</label>
            <input value={editing.description || ''} onChange={(e) => setEditing({ ...editing, description: e.target.value })} />
          </div>
          <div className="form-group">
            <label><Term term="match">{zh ? '匹配条件' : 'Match'}</Term>{zh ? '（JSON，例如 ' : ' (JSON — e.g. '}<span className="mono">{'{"body_contains":"关键词"}'}</span>{zh ? ' 或 ' : ' or '}<span className="mono">{'{"model":"gpt-4o"}'}</span>{zh ? '）' : ')'}</label>
            <textarea value={editing.matchText} onChange={(e) => setEditing({ ...editing, matchText: e.target.value })} rows={3} />
          </div>

          <label>{zh ? '步骤（按顺序依次返回，最后一步会重复）' : 'Steps (served in order, then last repeats)'}</label>
          {editing.steps.map((st: any, i: number) => (
            <div key={i} className="card" style={{ marginBottom: 8, background: 'var(--bg-input)' }}>
              <div className="form-row">
                <div>
                  <label>{zh ? '状态码' : 'Status'}</label>
                  <input type="number" value={st.statusCode} onChange={(e) => { const s = [...editing.steps]; s[i] = { ...st, statusCode: e.target.value }; setEditing({ ...editing, steps: s }); }} />
                </div>
                <div>
                  <label>{zh ? '类型' : 'Kind'}</label>
                  <Select value={st.kind} onChange={(e) => { const s = [...editing.steps]; s[i] = { ...st, kind: e.target.value }; setEditing({ ...editing, steps: s }); }}>
                    <option value="text">text</option>
                    <option value="json">json</option>
                  </Select>
                </div>
                <div>
                  <label>{zh ? '延迟（毫秒）' : 'Delay ms'}</label>
                  <input type="number" value={st.delayMs || 0} onChange={(e) => { const s = [...editing.steps]; s[i] = { ...st, delayMs: e.target.value }; setEditing({ ...editing, steps: s }); }} />
                </div>
              </div>
              <label>{zh ? '响应体' : 'Body'}</label>
              <textarea value={st.body} onChange={(e) => { const s = [...editing.steps]; s[i] = { ...st, body: e.target.value }; setEditing({ ...editing, steps: s }); }} rows={3} />
              <button className="btn sm danger" style={{ marginTop: 6 }} onClick={() => setEditing({ ...editing, steps: editing.steps.filter((_: any, j: number) => j !== i) })}>{zh ? '删除此步骤' : 'Remove step'}</button>
            </div>
          ))}
          <button className="btn sm" onClick={() => setEditing({ ...editing, steps: [...editing.steps, { kind: 'text', statusCode: 200, body: '', stream: false, delayMs: 0 }] })}>+ {zh ? '步骤' : 'step'}</button>
        </Modal>
      )}
    </div>
  );
}

function safeParse(s: string, def: any) {
  try {
    return JSON.parse(s);
  } catch {
    return def;
  }
}

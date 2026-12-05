import { useEffect, useState } from 'react';
import { api } from '../api';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';
import { Select } from '../ui';

interface Rule {
  id: string;
  kind: string;
  pattern: string;
  replacement: string;
  enabled: boolean;
  scope: string;
  priority: number;
}

const KINDS = ['key', 'value', 'regex', 'header', 'json_path'];
const KIND_TERM: Record<string, string> = {
  key: 'key', value: 'value', regex: 'regex', header: 'header', json_path: 'jsonPath',
};

export default function Masking() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [rules, setRules] = useState<Rule[]>([]);
  const [editing, setEditing] = useState<Rule | null>(null);
  const [preview, setPreview] = useState('');

  const load = async () => {
    try { setRules(await api.get<Rule[]>('/api/v1/masking/rules')); }
    catch (e: any) { toast.error(e.message); }
  };
  useEffect(() => { load(); }, []);

  const save = async () => {
    if (!editing) return;
    try {
      const body = { ...editing };
      if (editing.id) await api.put(`/api/v1/masking/rules/${editing.id}`, body);
      else await api.post('/api/v1/masking/rules', body);
      toast.success(zh ? '规则已保存' : 'Rule saved');
      setEditing(null);
      load();
    } catch (e: any) { toast.error(e.message); }
  };

  const remove = async (id: string) => {
    try {
      await api.del(`/api/v1/masking/rules/${id}`);
      toast.success(zh ? '规则已删除' : 'Rule deleted');
      load();
    } catch (e: any) { toast.error(e.message); }
  };

  const runPreview = async () => {
    try {
      let value: any;
      try { value = JSON.parse(preview); } catch { value = preview; }
      const r = await api.post<any>('/api/v1/masking/preview', { scope: 'display', value });
      setPreview(JSON.stringify(r.value, null, 2));
    } catch (e: any) { toast.error(e.message); }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small"><Term term="rule">{zh ? '规则' : 'Rules'}</Term> {zh ? '仅对新增数据生效，不改写历史记录。' : 'apply only to newly captured data; historical rows are unchanged.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing({ id: '', kind: 'key', pattern: '', replacement: '****', enabled: true, scope: 'display,log,export', priority: 100 })}>
          {zh ? '新增规则' : 'New rule'}
        </button>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <table className="table">
          <thead><tr><th><Term term="masking">{zh ? '类型' : 'Masking'}</Term></th><th><Term term="pattern">{zh ? '匹配' : 'Pattern'}</Term></th><th><Term term="replacement">{zh ? '替换' : 'Replacement'}</Term></th><th><Term term="scope">{zh ? '作用域' : 'Scope'}</Term></th><th><Term term="priority">{zh ? '优先级' : 'Priority'}</Term></th><th /></tr></thead>
          <tbody>
            {rules.map((r) => (
              <tr key={r.id}>
                <td className="mono"><Term term={r.kind === 'json_path' ? 'jsonPath' : r.kind}>{r.kind}</Term></td>
                <td className="mono">{r.pattern}</td>
                <td className="mono">{r.replacement}</td>
                <td className="mono">{r.scope}</td>
                <td>{r.priority}</td>
                <td>
                  <button className="btn" onClick={() => setEditing({ ...r })}>{zh ? '编辑' : 'Edit'}</button>{' '}
                  <button className="btn" onClick={() => remove(r.id)}>{zh ? '删除' : 'Delete'}</button>
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>

      {editing && (
        <div className="card" style={{ marginBottom: 16 }}>
          <h3 className="card-title">{editing.id ? (zh ? '编辑规则' : 'Edit rule') : (zh ? '新增规则' : 'New rule')}</h3>
          <div className="form-row">
            <div>
              <label><Term term="masking">{zh ? '类型' : 'Masking kind'}</Term></label>
              <Select value={editing.kind} onChange={(e) => setEditing({ ...editing, kind: e.target.value })}>
                {KINDS.map((k) => <option key={k} value={k}>{k}</option>)}
              </Select>
              <div className="faint small" style={{ marginTop: 4 }}>
                {KINDS.map((k, i) => (
                  <span key={k}>
                    {i > 0 && ' · '}
                    <Term term={KIND_TERM[k]}>{k}</Term>
                  </span>
                ))}
              </div>
            </div>
            <div>
              <label><Term term="pattern">{zh ? '匹配' : 'Pattern'}</Term></label>
              <input value={editing.pattern} onChange={(e) => setEditing({ ...editing, pattern: e.target.value })} />
            </div>
            <div>
              <label><Term term="replacement">{zh ? '替换' : 'Replacement'}</Term></label>
              <input value={editing.replacement} onChange={(e) => setEditing({ ...editing, replacement: e.target.value })} />
            </div>
            <div>
              <label><Term term="scope">{zh ? '作用域' : 'Scope'}</Term></label>
              <input value={editing.scope} onChange={(e) => setEditing({ ...editing, scope: e.target.value })} />
            </div>
            <div>
              <label><Term term="priority">{zh ? '优先级' : 'Priority'}</Term></label>
              <input type="number" value={editing.priority} onChange={(e) => setEditing({ ...editing, priority: Number(e.target.value) })} />
            </div>
          </div>
          <button className="btn primary" style={{ marginTop: 12 }} onClick={save}>{zh ? '保存' : 'Save'}</button>{' '}
          <button className="btn" style={{ marginTop: 12 }} onClick={() => setEditing(null)}>{zh ? '取消' : 'Cancel'}</button>
        </div>
      )}

      <div className="card">
        <h3 className="card-title">{zh ? '预览' : 'Preview'}</h3>
        <textarea rows={6} value={preview} onChange={(e) => setPreview(e.target.value)} placeholder='{"access_token":"abc"}' />
        <div style={{ marginTop: 8 }}>
          <button className="btn" onClick={runPreview}>{zh ? '应用规则' : 'Apply rules'}</button>
        </div>
      </div>
    </div>
  );
}

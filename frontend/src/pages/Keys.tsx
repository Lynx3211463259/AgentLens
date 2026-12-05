import { useEffect, useState } from 'react';
import { api, LocalKey, Project, ModelRecord } from '../api';
import { Modal, Empty, Badge, fmtTime, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Keys() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<LocalKey[]>([]);
  const [projects, setProjects] = useState<Project[]>([]);
  const [models, setModels] = useState<ModelRecord[]>([]);
  const [editing, setEditing] = useState<any | null>(null);
  const [revealed, setRevealed] = useState<string | null>(null);

  const load = async () => {
    try {
      const [k, p, m] = await Promise.all([
        api.get<LocalKey[]>('/api/v1/keys'),
        api.get<Project[]>('/api/v1/projects'),
        api.get<ModelRecord[]>('/api/v1/models'),
      ]);
      setItems(k);
      setProjects(p);
      setModels(m);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const create = async () => {
    try {
      const r = await api.post<any>('/api/v1/keys', {
        name: editing.name || (zh ? '新密钥' : 'New Key'),
        projectId: editing.projectId || '',
        modelBinding: editing.modelBinding || '',
      });
      setRevealed(r.key);
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (k: LocalKey) => {
    if (!confirm(zh ? `确定删除密钥"${k.name}"？` : `Delete key "${k.name}"?`)) return;
    try {
      await api.del(`/api/v1/keys/${k.id}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">
          {zh
            ? '本地 Key 用于让 Agent 通过鉴权访问代理；明文只在创建时显示一次，本地只保存哈希。'
            : 'Local keys authenticate agents to the proxy. The plaintext is shown only once at creation.'}
        </span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing({ name: zh ? 'Agent 密钥' : 'Agent Key', projectId: '', modelBinding: '' })}>
          + {zh ? '创建密钥' : 'Create Key'}
        </button>
      </div>

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有本地密钥。' : 'No local keys yet.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th>{zh ? '名称' : 'Name'}</th>
                <th>{zh ? '项目' : 'Project'}</th>
                <th>{zh ? '模型绑定' : 'Model binding'}</th>
                <th>{zh ? '创建时间' : 'Created'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((k) => (
                <tr key={k.id} style={{ cursor: 'default' }}>
                  <td><strong>{k.name}</strong><div className="faint mono small">{k.id}</div></td>
                  <td className="dim small">{projects.find((p) => p.id === k.projectId)?.name || (k.projectId ? k.projectId : '—')}</td>
                  <td>{k.modelBinding ? <Badge kind="blue">{k.modelBinding}</Badge> : <span className="faint">—</span>}</td>
                  <td className="dim small">{fmtTime(k.createdAt)}</td>
                  <td style={{ textAlign: 'right' }}>
                    <button className="btn sm danger" onClick={() => del(k)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      )}

      {editing && (
        <Modal
          title={zh ? '创建本地密钥' : 'Create Local Key'}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={create}>{zh ? '创建' : 'Create'}</button>}
        >
          <div className="form-group">
            <label>{zh ? '名称' : 'Name'}</label>
            <input value={editing.name} onChange={(e) => setEditing({ ...editing, name: e.target.value })} />
          </div>
          <div className="form-group">
            <label>{zh ? '项目（可选）' : 'Project (optional)'}</label>
            <Select value={editing.projectId} onChange={(e) => setEditing({ ...editing, projectId: e.target.value })}>
              <option value="">{zh ? '— 无 —' : '— none —'}</option>
              {projects.map((p) => <option key={p.id} value={p.id}>{p.name}</option>)}
            </Select>
          </div>
          <div className="form-group">
            <label>{zh ? '强制模型（可选，会覆盖请求中的模型）' : 'Force model (optional — overrides the model in requests)'}</label>
            <Select value={editing.modelBinding} onChange={(e) => setEditing({ ...editing, modelBinding: e.target.value })}>
              <option value="">{zh ? '— 不覆盖 —' : '— no override —'}</option>
              {models.map((m) => <option key={m.id} value={m.modelId}>{m.modelId}</option>)}
            </Select>
          </div>
        </Modal>
      )}

      {revealed && (
        <Modal
          title={zh ? '密钥已创建' : 'Key Created'}
          onClose={() => setRevealed(null)}
          actions={<button className="btn primary" onClick={() => setRevealed(null)}>{zh ? '完成' : 'Done'}</button>}
        >
          <p className="dim small">{zh ? '请立即复制此密钥，之后将不再显示。' : 'Copy this key now. It will not be shown again.'}</p>
          <div className="pre" style={{ userSelect: 'all' }}>{revealed}</div>
          <button className="btn sm" style={{ marginTop: 10 }} onClick={() => { navigator.clipboard.writeText(revealed); toast.success(zh ? '已复制' : 'Copied'); }}>
            {zh ? '复制到剪贴板' : 'Copy to clipboard'}
          </button>
        </Modal>
      )}
    </div>
  );
}

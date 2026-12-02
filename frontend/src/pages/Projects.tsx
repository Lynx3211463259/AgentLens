import { useEffect, useState } from 'react';
import { api, Project } from '../api';
import { Modal, Empty, fmtTime } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

export default function Projects() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<Project[]>([]);
  const [editing, setEditing] = useState<Partial<Project> | null>(null);

  const load = async () => {
    try {
      setItems(await api.get<Project[]>('/api/v1/projects'));
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const save = async () => {
    if (!editing) return;
    try {
      if (editing.id) await api.put(`/api/v1/projects/${editing.id}`, editing);
      else await api.post('/api/v1/projects', editing);
      toast.success(zh ? '项目已保存' : 'Project saved');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (p: Project) => {
    if (!confirm(zh ? `确定删除项目"${p.name}"及其全部数据？` : `Delete project "${p.name}" and all its data?`)) return;
    try {
      await api.del(`/api/v1/projects/${p.id}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '项目用于隔离请求、服务商与规则。' : 'Projects isolate requests, providers, and rules.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing({ name: '', description: '' })}>+ {zh ? '新增项目' : 'Add Project'}</button>
      </div>

      {items.length === 0 ? (
        <div className="card"><Empty>{zh ? '还没有项目。系统会隐式使用默认（空）项目。' : 'No projects yet. The default (empty) project is used implicitly.'}</Empty></div>
      ) : (
        <div className="card" style={{ padding: 0 }}>
          <table>
            <thead>
              <tr>
                <th>{zh ? '名称' : 'Name'}</th>
                <th>{zh ? '描述' : 'Description'}</th>
                <th>{zh ? '创建时间' : 'Created'}</th>
                <th></th>
              </tr>
            </thead>
            <tbody>
              {items.map((p) => (
                <tr key={p.id} style={{ cursor: 'default' }}>
                  <td><strong>{p.name}</strong><div className="faint mono small">{p.id}</div></td>
                  <td className="dim">{p.description || '—'}</td>
                  <td className="dim small">{fmtTime(p.createdAt)}</td>
                  <td style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => setEditing(p)}>{zh ? '编辑' : 'Edit'}</button>{' '}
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
          title={editing.id ? (zh ? '编辑项目' : 'Edit Project') : (zh ? '新增项目' : 'Add Project')}
          onClose={() => setEditing(null)}
          actions={<button className="btn primary" onClick={save}>{zh ? '保存' : 'Save'}</button>}
        >
          <div className="form-group">
            <label>{zh ? '名称' : 'Name'}</label>
            <input value={editing.name || ''} onChange={(e) => setEditing({ ...editing, name: e.target.value })} />
          </div>
          <div className="form-group">
            <label>{zh ? '描述' : 'Description'}</label>
            <textarea value={editing.description || ''} onChange={(e) => setEditing({ ...editing, description: e.target.value })} rows={3} />
          </div>
        </Modal>
      )}
    </div>
  );
}

import { useEffect, useState } from 'react';
import { api } from '../api';
import { Modal, Empty, Badge, fmtTime } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

export default function Prompts() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<any[]>([]);
  const [selected, setSelected] = useState<any | null>(null);
  const [editing, setEditing] = useState<any | null>(null);
  const [versionDraft, setVersionDraft] = useState<any | null>(null);

  const load = async () => {
    try {
      setItems(await api.get<any[]>('/api/v1/prompts'));
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const open = async (id: string) => {
    try {
      setSelected(await api.get(`/api/v1/prompts/${id}`));
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const create = async () => {
    if (!editing?.name) {
      toast.error(zh ? '名称为必填项' : 'Name is required');
      return;
    }
    try {
      const r = await api.post<any>('/api/v1/prompts', {
        name: editing.name,
        category: editing.category,
        notes: editing.notes,
        content: editing.content || '',
      });
      toast.success(zh ? '提示词已创建' : 'Prompt created');
      setEditing(null);
      await load();
      if (r.id) open(r.id);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const addVersion = async () => {
    if (!selected || !versionDraft) return;
    try {
      await api.post(`/api/v1/prompts/${selected.id}/versions`, {
        content: versionDraft.content,
        note: versionDraft.note,
      });
      toast.success(zh ? '版本已添加' : 'Version added');
      setVersionDraft(null);
      open(selected.id);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async (p: any) => {
    if (!confirm(zh ? `确定删除提示词"${p.name}"？` : `Delete prompt "${p.name}"?`)) return;
    try {
      await api.del(`/api/v1/prompts/${p.id}`);
      if (selected?.id === p.id) setSelected(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const copy = (text: string) => {
    navigator.clipboard?.writeText(text);
    toast.success(zh ? '已复制到剪贴板' : 'Copied to clipboard');
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '可版本化的提示词库。每次保存都会生成一个不可变的新版本。' : 'Versioned prompt library. Each save creates a new immutable version.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing({ name: '', category: '', notes: '', content: '' })}>+ {zh ? '新增提示词' : 'Add Prompt'}</button>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: '320px 1fr', gap: 16 }}>
        <div className="card" style={{ padding: 0 }}>
          <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '提示词' : 'Prompts'}</div>
          {items.length === 0 ? <Empty>{zh ? '还没有提示词。' : 'No prompts yet.'}</Empty> : (
            <div style={{ maxHeight: 560, overflow: 'auto' }}>
              {items.map((p) => (
                <div
                  key={p.id}
                  onClick={() => open(p.id)}
                  style={{
                    padding: '10px 16px', cursor: 'pointer', borderBottom: '1px solid var(--border-soft)',
                    background: selected?.id === p.id ? 'rgba(76,141,255,.1)' : undefined,
                  }}
                >
                  <strong className="small">{p.name}</strong>
                  <div className="faint small">
                    {p.category || (zh ? '未分类' : 'uncategorized')} · v{p.currentVersion}
                    {p.favorite && ' · ★'}
                  </div>
                </div>
              ))}
            </div>
          )}
        </div>

        <div>
          {!selected ? (
            <div className="card"><Empty>{zh ? '选择一个提示词以查看其版本。' : 'Select a prompt to view its versions.'}</Empty></div>
          ) : (
            <div className="card">
              <div className="toolbar">
                <strong>{selected.name}</strong>
                <span className="dim small">{selected.category}</span>
                <div className="spacer" />
                <button className="btn sm" onClick={() => setVersionDraft({ content: latestContent(selected), note: '' })}>+ {zh ? '版本' : 'Version'}</button>
                <button className="btn sm danger" onClick={() => del(selected)}>{zh ? '删除' : 'Delete'}</button>
              </div>
              {(selected.versions || []).length === 0 ? <Empty>{zh ? '没有版本。' : 'No versions.'}</Empty> : (
                <table>
                  <thead>
                    <tr><th>{zh ? '版本' : 'Version'}</th><th>{zh ? '备注' : 'Note'}</th><th>{zh ? '创建时间' : 'Created'}</th><th></th></tr>
                  </thead>
                  <tbody>
                    {selected.versions.map((v: any) => (
                      <tr key={v.id} style={{ cursor: 'default' }}>
                        <td>
                          <Badge kind={v.versionNo === selected.currentVersion ? 'green' : 'gray'}>v{v.versionNo}</Badge>
                        </td>
                        <td className="small dim">{v.note || '—'}</td>
                        <td className="dim small nowrap">{fmtTime(v.createdAt)}</td>
                        <td style={{ textAlign: 'right' }}>
                          <button className="btn sm" onClick={() => copy(v.content)}>{zh ? '复制' : 'Copy'}</button>
                        </td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              )}
              {selected.versions?.length > 0 && (
                <div style={{ marginTop: 14 }}>
                  <label>{zh ? '最新内容' : 'Latest content'}</label>
                  <div className="pre" style={{ maxHeight: 300, whiteSpace: 'pre-wrap' }}>
                    {latestContent(selected)}
                  </div>
                </div>
              )}
            </div>
          )}
        </div>
      </div>

      {editing && (
        <Modal title={zh ? '新增提示词' : 'Add Prompt'} onClose={() => setEditing(null)} actions={<button className="btn primary" onClick={create}>{zh ? '创建' : 'Create'}</button>}>
          <div className="form-row">
            <div><label>{zh ? '名称' : 'Name'}</label><input value={editing.name} onChange={(e) => setEditing({ ...editing, name: e.target.value })} /></div>
            <div><label>{zh ? '分类' : 'Category'}</label><input value={editing.category} onChange={(e) => setEditing({ ...editing, category: e.target.value })} /></div>
          </div>
          <div className="form-group"><label>{zh ? '备注' : 'Notes'}</label><input value={editing.notes} onChange={(e) => setEditing({ ...editing, notes: e.target.value })} /></div>
          <div className="form-group"><label>{zh ? '初始内容（v1）' : 'Initial content (v1)'}</label><textarea rows={8} value={editing.content} onChange={(e) => setEditing({ ...editing, content: e.target.value })} /></div>
        </Modal>
      )}

      {versionDraft && (
        <Modal title={zh ? '新版本' : 'New Version'} onClose={() => setVersionDraft(null)} actions={<button className="btn primary" onClick={addVersion}>{zh ? '保存版本' : 'Save Version'}</button>}>
          <div className="form-group"><label>{zh ? '变更说明' : 'Change note'}</label><input value={versionDraft.note} onChange={(e) => setVersionDraft({ ...versionDraft, note: e.target.value })} /></div>
          <div className="form-group"><label>{zh ? '内容' : 'Content'}</label><textarea rows={10} value={versionDraft.content} onChange={(e) => setVersionDraft({ ...versionDraft, content: e.target.value })} /></div>
        </Modal>
      )}
    </div>
  );
}

function latestContent(p: any): string {
  const vs = p.versions || [];
  const cur = vs.find((v: any) => v.versionNo === p.currentVersion);
  return (cur || vs[vs.length - 1])?.content || '';
}

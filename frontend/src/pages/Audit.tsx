import { useCallback, useEffect, useState } from 'react';
import { api, AuditEntry } from '../api';
import { Badge, Empty, fmtTime, Modal, Select } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

interface Filters {
  actor: string;
  action: string;
  resourceType: string;
  resourceId: string;
  result: string;
  from: string;
  to: string;
}

const emptyFilters = (): Filters => ({
  actor: '', action: '', resourceType: '', resourceId: '', result: '', from: '', to: '',
});

function resultKind(result: string) {
  if (result === 'success') return 'green';
  if (result === 'failure' || result === 'error') return 'red';
  return 'gray';
}

function saveBlob(blob: Blob, fileName: string) {
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url;
  a.download = fileName;
  document.body.appendChild(a);
  a.click();
  a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export default function Audit() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [filters, setFilters] = useState<Filters>(emptyFilters);
  const [items, setItems] = useState<AuditEntry[]>([]);
  const [total, setTotal] = useState(0);
  const [limit, setLimit] = useState(50);
  const [offset, setOffset] = useState(0);
  const [selected, setSelected] = useState<AuditEntry | null>(null);

  const set = (patch: Partial<Filters>) => {
    setFilters((old) => ({ ...old, ...patch }));
    setOffset(0);
  };

  const query = useCallback(async () => {
    const q = new URLSearchParams();
    Object.entries(filters).forEach(([k, v]) => { if (v) q.set(k, v); });
    q.set('limit', String(limit));
    q.set('offset', String(offset));
    try {
      const r = await api.get<{ items: AuditEntry[]; total: number }>(`/api/v1/audit?${q}`);
      setItems(r.items || []);
      setTotal(r.total || 0);
    } catch (e: any) {
      toast.error(e.message);
    }
  }, [filters, limit, offset, toast]);
  useEffect(() => { query(); }, [query]);

  const exportJson = async () => {
    const q = new URLSearchParams();
    Object.entries(filters).forEach(([k, v]) => { if (v) q.set(k, v); });
    try {
      const { blob, fileName } = await api.download(`/api/v1/audit/export?${q}`);
      saveBlob(blob, fileName || 'agentlens-audit.json');
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const open = async (id: string) => {
    try {
      setSelected(await api.get<AuditEntry>(`/api/v1/audit/${encodeURIComponent(id)}`));
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{zh ? '筛选' : 'Filters'}</h3>
        <div className="form-row">
          <div>
            <label>{zh ? '操作者' : 'Actor'}</label>
            <input value={filters.actor} onChange={(e) => set({ actor: e.target.value })} placeholder="local" />
          </div>
          <div>
            <label>{zh ? '操作' : 'Action'}</label>
            <input value={filters.action} onChange={(e) => set({ action: e.target.value })} placeholder="provider.create" />
          </div>
          <div>
            <label>{zh ? '资源类型' : 'Resource type'}</label>
            <input value={filters.resourceType} onChange={(e) => set({ resourceType: e.target.value })} placeholder="provider" />
          </div>
          <div>
            <label>{zh ? '资源 ID' : 'Resource ID'}</label>
            <input value={filters.resourceId} onChange={(e) => set({ resourceId: e.target.value })} />
          </div>
        </div>
        <div className="form-row">
          <div>
            <label>{zh ? '结果' : 'Result'}</label>
            <Select value={filters.result} onChange={(e) => set({ result: e.target.value })}>
              <option value="">{zh ? '全部' : 'All'}</option>
              <option value="success">success</option>
              <option value="failure">failure</option>
              <option value="error">error</option>
            </Select>
          </div>
          <div>
            <label>{zh ? '起始时间' : 'From'}</label>
            <input value={filters.from} onChange={(e) => set({ from: e.target.value })} placeholder="2026-01-01T00:00:00Z" />
          </div>
          <div>
            <label>{zh ? '结束时间' : 'To'}</label>
            <input value={filters.to} onChange={(e) => set({ to: e.target.value })} placeholder="2026-01-02T00:00:00Z" />
          </div>
        </div>
        <div className="toolbar">
          <button className="btn primary" onClick={query}>{zh ? '查询' : 'Search'}</button>
          <button className="btn" onClick={() => { setFilters(emptyFilters()); setOffset(0); }}>
            {zh ? '重置' : 'Reset'}
          </button>
          <div className="spacer" />
          <button className="btn" onClick={exportJson}>{zh ? '导出 JSON' : 'Export JSON'}</button>
        </div>
      </div>

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>
          {zh ? '审计日志' : 'Audit Log'} ({total})
        </div>
        {items.length === 0 ? <Empty>{zh ? '没有匹配的审计记录。' : 'No matching audit entries.'}</Empty> : (
          <div className="scroll-x"><table>
            <thead><tr>
              <th>{zh ? '时间' : 'Time'}</th><th>{zh ? '操作者' : 'Actor'}</th>
              <th>{zh ? '操作' : 'Action'}</th><th>{zh ? '资源' : 'Resource'}</th>
              <th>{zh ? '结果' : 'Result'}</th><th />
            </tr></thead>
            <tbody>{items.map((row) => (
              <tr key={row.id}>
                <td className="small dim nowrap">{fmtTime(row.createdAt)}</td>
                <td>{row.actor || '—'}</td>
                <td className="mono small">{row.action}</td>
                <td className="small">
                  {row.resourceType || '—'}
                  {row.resourceId && <span className="mono dim"> · {row.resourceId.slice(0, 18)}</span>}
                </td>
                <td><Badge kind={resultKind(row.result)}>{row.result}</Badge></td>
                <td><button className="btn sm" onClick={() => open(row.id)}>
                  {zh ? '详情' : 'Detail'}
                </button></td>
              </tr>
            ))}</tbody>
          </table></div>
        )}
        <div className="toolbar" style={{ padding: '8px 16px' }}>
          <button className="btn sm" disabled={offset === 0} onClick={() => setOffset(Math.max(0, offset - limit))}>
            {zh ? '上一页' : 'Prev'}
          </button>
          <button className="btn sm" disabled={offset + limit >= total} onClick={() => setOffset(offset + limit)}>
            {zh ? '下一页' : 'Next'}
          </button>
          <span className="spacer" />
          <span className="small dim">{offset + 1}–{Math.min(offset + limit, total)} / {total}</span>
        </div>
      </div>

      {selected && (
        <Modal title={zh ? '审计详情' : 'Audit Detail'} onClose={() => setSelected(null)}>
          <dl className="kv">
            <dt>ID</dt><dd className="mono small">{selected.id}</dd>
            <dt>{zh ? '时间' : 'Time'}</dt><dd className="small">{fmtTime(selected.createdAt)}</dd>
            <dt>{zh ? '操作者' : 'Actor'}</dt><dd>{selected.actor || '—'}</dd>
            <dt>{zh ? '操作' : 'Action'}</dt><dd className="mono small">{selected.action}</dd>
            <dt>{zh ? '资源' : 'Resource'}</dt><dd className="small">{selected.resourceType || '—'} · {selected.resourceId || '—'}</dd>
            <dt>{zh ? '结果' : 'Result'}</dt><dd><Badge kind={resultKind(selected.result)}>{selected.result}</Badge></dd>
          </dl>
          <h4>{zh ? '详情数据' : 'Detail'}</h4>
          <div className="pre" style={{ maxHeight: 320 }}>
            {JSON.stringify(selected.detail, null, 2)}
          </div>
        </Modal>
      )}
    </div>
  );
}

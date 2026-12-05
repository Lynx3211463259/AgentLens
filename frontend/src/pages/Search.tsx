import { useCallback, useEffect, useState } from 'react';
import { useNavigate } from 'react-router-dom';
import { api, RequestSummary } from '../api';
import { Empty, fmtTime, StateBadge, Select } from '../ui';
import { useLang, Term } from '../i18n';
import { useToast } from '../toast';

interface SearchItem extends RequestSummary { snippet: string }

export default function Search() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const nav = useNavigate();
  const [q, setQ] = useState('');
  const [mode, setMode] = useState('text');
  const [items, setItems] = useState<SearchItem[]>([]);
  const [total, setTotal] = useState(0);
  const [offset, setOffset] = useState(0);
  const [busy, setBusy] = useState(false);

  const run = useCallback(async () => {
    if (!q.trim()) { setItems([]); setTotal(0); return; }
    setBusy(true);
    try {
      const p = new URLSearchParams();
      p.set('q', q); p.set('mode', mode);
      p.set('limit', '50'); p.set('offset', String(offset));
      const r = await api.get<{ items: SearchItem[]; total: number }>(`/api/v1/search?${p}`);
      setItems(r.items || []); setTotal(r.total || 0);
    } catch (e: any) {
      toast.error(e.message);
    } finally { setBusy(false); }
  }, [q, mode, offset, toast]);

  useEffect(() => { run(); }, [run]);

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <div className="toolbar" style={{ marginBottom: 0 }}>
          <input value={q} onChange={(e) => { setQ(e.target.value); setOffset(0); }}
                 placeholder={zh ? '搜索请求内容、路径、模型…' : 'Search body, path, model…'} />
          <Select value={mode} onChange={(e) => { setMode(e.target.value); setOffset(0); }} style={{ maxWidth: 140 }}>
            <option value="text">{zh ? <Term term="fts5">全文 (FTS5)</Term> : <Term term="fts5">Full text (FTS5)</Term>}</option>
            <option value="regex">{zh ? '子串' : 'Substring'}</option>
          </Select>
          <button className="btn primary" onClick={run} disabled={busy}>
            {busy ? <span className="spin" /> : zh ? '搜索' : 'Search'}
          </button>
          <button className="btn" disabled={busy || items.length === 0}
                  onClick={() => nav(`/exports?query=${encodeURIComponent(q)}`)}>
            {zh ? '导出结果' : 'Export Results'}
          </button>
        </div>
      </div>
      <div className="card" style={{ padding: 0 }}>
        <div className="scroll-x"><table>
          <thead><tr>
            <th>{zh ? '时间' : 'Time'}</th><th>{zh ? '模型' : 'Model'}</th><th>{zh ? '路径' : 'Path'}</th>
            <th>{zh ? '状态' : 'State'}</th><th>{zh ? '摘要' : 'Snippet'}</th>
          </tr></thead>
          <tbody>{items.map((r) => (
            <tr key={r.id} onClick={() => nav(`/requests/${r.id}`)}>
              <td className="dim nowrap small">{fmtTime(r.createdAt)}</td>
              <td className="mono">{r.model || '—'}</td>
              <td className="mono dim small">{r.path}</td>
              <td><StateBadge state={r.state} /></td>
              <td className="small" style={{ maxWidth: 480, overflow: 'hidden', textOverflow: 'ellipsis', whiteSpace: 'nowrap' }}>
                {r.snippet || '—'}
              </td>
            </tr>
          ))}</tbody>
        </table></div>
        {items.length === 0 && !busy && <Empty>{zh ? '没有匹配结果。' : 'No matches.'}</Empty>}
      </div>
      <div className="pager">
        <button className="btn sm" disabled={offset === 0} onClick={() => setOffset(Math.max(0, offset - 50))}>
          {zh ? '上一页' : 'Prev'}
        </button>
        <span className="dim small">{zh ? `共 ${total} 条` : `${total} total`}</span>
        <button className="btn sm" disabled={offset + 50 >= total} onClick={() => setOffset(offset + 50)}>
          {zh ? '下一页' : 'Next'}
        </button>
      </div>
    </div>
  );
}

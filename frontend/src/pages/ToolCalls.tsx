import { useCallback, useEffect, useState } from 'react';
import { useSearchParams } from 'react-router-dom';
import { api, ToolCall } from '../api';
import { Empty, fmtTime, tryPretty } from '../ui';
import { useLang, Term } from '../i18n';
import { useToast } from '../toast';

const LIMIT = 50;

export default function ToolCalls() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [searchParams] = useSearchParams();
  const [items, setItems] = useState<ToolCall[]>([]);
  const [total, setTotal] = useState(0);
  const [offset, setOffset] = useState(0);
  const [name, setName] = useState('');
  const [model, setModel] = useState('');
  const [requestId, setRequestId] = useState(searchParams.get('requestId') || '');
  const [sessionId, setSessionId] = useState(searchParams.get('sessionId') || '');
  const [detail, setDetail] = useState<ToolCall | null>(null);
  const [loading, setLoading] = useState(false);

  const load = useCallback(async () => {
    setLoading(true);
    try {
      const p = new URLSearchParams();
      p.set('limit', String(LIMIT));
      p.set('offset', String(offset));
      if (name) p.set('name', name);
      if (model) p.set('model', model);
      if (requestId) p.set('requestId', requestId);
      if (sessionId) p.set('sessionId', sessionId);
      const r = await api.get<{ items: ToolCall[]; total: number }>(`/api/v1/tool-calls?${p}`);
      setItems(r.items || []);
      setTotal(r.total || 0);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setLoading(false);
    }
  }, [name, model, requestId, sessionId, offset, toast]);

  useEffect(() => { load(); }, [load]);

  return (
    <div style={{ display: 'grid', gridTemplateColumns: detail ? '1fr 380px' : '1fr', gap: 16 }}>
      <div>
        <div className="toolbar">
          <input value={name} onChange={(e) => { setName(e.target.value); setOffset(0); }}
                 placeholder={zh ? '工具名' : 'Tool name'} style={{ maxWidth: 160 }} />
          <input value={model} onChange={(e) => { setModel(e.target.value); setOffset(0); }}
                 placeholder={zh ? '模型' : 'Model'} style={{ maxWidth: 160 }} />
          <input value={requestId} onChange={(e) => { setRequestId(e.target.value); setOffset(0); }}
                 placeholder="Request ID" style={{ maxWidth: 200 }} />
          <input value={sessionId} onChange={(e) => { setSessionId(e.target.value); setOffset(0); }}
                 placeholder="Session ID" style={{ maxWidth: 200 }} />
          <div className="spacer" />
          <span className="dim small">{zh ? `共 ${total} 条` : `${total} total`}</span>
          <button className="btn sm" onClick={load} disabled={loading}>
            {loading ? <span className="spin" /> : zh ? '刷新' : 'Refresh'}
          </button>
        </div>
        <div className="card" style={{ padding: 0 }}>
          <div className="scroll-x">
            <table>
              <thead>
                <tr>
                  <th>{zh ? '时间' : 'Time'}</th>
                  <th>{zh ? '工具' : 'Tool'}</th>
                  <th><Term term="model">{zh ? '模型' : 'Model'}</Term></th>
                  <th>{zh ? '参数' : 'Arguments'}</th>
                  <th>{zh ? '结果' : 'Result'}</th>
                  <th>{zh ? '请求' : 'Request'}</th>
                </tr>
              </thead>
              <tbody>
                {items.map((t) => (
                  <tr key={t.id} className={t.id === detail?.id ? 'selected' : ''}
                      onClick={() => setDetail(t)}>
                    <td className="dim nowrap small">{fmtTime(t.createdAt)}</td>
                    <td className="mono">{t.name || '—'}</td>
                    <td className="mono">{t.model || '—'}</td>
                    <td className="mono dim small">{t.argumentsText || '—'}</td>
                    <td>{t.hasResult ? <span className="badge green">{zh ? '有' : 'yes'}</span>
                                     : <span className="badge gray">{zh ? '无' : 'no'}</span>}</td>
                    <td className="mono dim small">{t.requestId}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {items.length === 0 && !loading && (
            <Empty>{zh ? '没有匹配的工具调用。' : 'No tool calls match.'}</Empty>
          )}
        </div>
        <div className="pager">
          <button className="btn sm" disabled={offset === 0}
                  onClick={() => setOffset(Math.max(0, offset - LIMIT))}>
            {zh ? '上一页' : 'Prev'}
          </button>
          <button className="btn sm" disabled={offset + LIMIT >= total}
                  onClick={() => setOffset(offset + LIMIT)}>
            {zh ? '下一页' : 'Next'}
          </button>
        </div>
      </div>

      {detail && (
        <div className="card" style={{ overflow: 'auto' }}>
          <div className="toolbar" style={{ marginBottom: 10 }}>
            <strong>{detail.name || (zh ? '工具调用' : 'Tool call')}</strong>
            <div className="spacer" />
            <button className="btn sm" onClick={() => setDetail(null)}>✕</button>
          </div>
          <dl className="kv" style={{ marginBottom: 12 }}>
            <dt>ID</dt><dd className="mono small">{detail.toolCallId || detail.id}</dd>
            <dt>{zh ? '请求' : 'Request'}</dt><dd className="mono small">{detail.requestId}</dd>
            <dt>{zh ? '会话' : 'Session'}</dt><dd className="mono small">{detail.sessionId || '—'}</dd>
            <dt><Term term="model">{zh ? '模型' : 'Model'}</Term></dt><dd className="mono">{detail.model || '—'}</dd>
            <dt>{zh ? '时间' : 'Time'}</dt><dd className="small">{fmtTime(detail.createdAt)}</dd>
          </dl>
          <h4 style={{ margin: '12px 0 6px' }}>{zh ? '参数' : 'Arguments'}</h4>
          <div className="pre" style={{ maxHeight: 220 }}>{tryPretty(detail.argumentsText) || '—'}</div>
          <h4 style={{ margin: '12px 0 6px' }}>{zh ? '结果' : 'Result'}</h4>
          <div className="pre" style={{ maxHeight: 260 }}>
            {detail.hasResult ? tryPretty(detail.result || '') : (zh ? '未记录结果' : 'No result recorded')}
          </div>
        </div>
      )}
    </div>
  );
}

import { useEffect, useState, useCallback } from 'react';
import { useParams, useNavigate, useSearchParams } from 'react-router-dom';
import { api, RequestSummary, RequestDetail } from '../api';
import { StateBadge, FlagBadges, fmtTime, fmtMs, tryPretty, Empty, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

const STATES = ['', 'COMPLETED', 'MOCKED', 'BLOCKED', 'FAILED', 'TIMEOUT', 'REJECTED', 'INTERCEPTED'];

const STATE_LABEL_ZH: Record<string, string> = {
  COMPLETED: '已完成',
  MOCKED: '已模拟',
  BLOCKED: '已拦截',
  FAILED: '失败',
  TIMEOUT: '超时',
  REJECTED: '已拒绝',
  INTERCEPTED: '已拦截',
};

export default function Requests() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const { id } = useParams();
  const nav = useNavigate();
  const [searchParams] = useSearchParams();
  const toast = useToast();
  const [items, setItems] = useState<RequestSummary[]>([]);
  const [total, setTotal] = useState(0);
  const [loading, setLoading] = useState(false);

  const [q, setQ] = useState('');
  const [state, setState] = useState('');
  const [protocol, setProtocol] = useState('');
  const [model, setModel] = useState('');
  const [limit] = useState(50);
  const [offset, setOffset] = useState(0);

  const [detail, setDetail] = useState<RequestDetail | null>(null);
  const [tab, setTab] = useState<'request' | 'response' | 'headers' | 'versions'>(
    (searchParams.get('tab') as any) || 'request');
  const [versions, setVersions] = useState<any[]>([]);
  const [editBody, setEditBody] = useState('');
  const [editing, setEditing] = useState(false);

  const load = useCallback(async () => {
    setLoading(true);
    try {
      const params = new URLSearchParams();
      params.set('limit', String(limit));
      params.set('offset', String(offset));
      if (q) params.set('query', q);
      if (state) params.set('state', state);
      if (protocol) params.set('protocol', protocol);
      if (model) params.set('model', model);
      const r = await api.get<{ items: RequestSummary[]; total: number }>(`/api/v1/requests?${params}`);
      setItems(r.items);
      setTotal(r.total);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setLoading(false);
    }
  }, [q, state, model, offset, limit, toast]);

  useEffect(() => {
    load();
  }, [load]);

  useEffect(() => {
    if (!id) {
      setDetail(null);
      return;
    }
    (async () => {
      try {
        const d = await api.get<RequestDetail>(`/api/v1/requests/${id}`);
        setDetail(d);
        setEditBody(d.body || '');
        const v = await api.get<any[]>(`/api/v1/requests/${id}/versions`);
        setVersions(v);
      } catch (e: any) {
        toast.error(e.message);
      }
    })();
  }, [id, toast]);

  const saveBody = async () => {
    if (!detail) return;
    try {
      await api.put(`/api/v1/requests/${detail.id}/body`, { body: editBody, note: 'manual edit' });
      toast.success(zh ? '已保存为新版本' : 'Body saved as new version');
      setEditing(false);
      const d = await api.get<RequestDetail>(`/api/v1/requests/${detail.id}`);
      setDetail(d);
      setVersions(await api.get<any[]>(`/api/v1/requests/${detail.id}/versions`));
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const replay = async () => {
    if (!detail) return;
    try {
      const r = await api.post<any>('/api/v1/replay', { requestId: detail.id });
      toast.success(zh ? `已回放 → ${r.statusCode}，耗时 ${fmtMs(r.latencyMs)}` : `Replayed → ${r.statusCode} in ${fmtMs(r.latencyMs)}`);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const del = async () => {
    if (!detail) return;
    if (!confirm(zh ? '确定删除此请求及其响应？' : 'Delete this request and its response?')) return;
    try {
      await api.del(`/api/v1/requests/${detail.id}`);
      toast.success(zh ? '已删除' : 'Deleted');
      nav('/requests');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const resp = detail?.response;
  const respBody = resp?.body || '';
  const reqPretty = tryPretty(detail?.body || '');

  return (
    <div style={{ display: 'grid', gridTemplateColumns: detail ? '1fr 1fr' : '1fr', gap: 16, height: '100%' }}>
      <div>
        <div className="toolbar">
          <input
            placeholder={zh ? '搜索 ID / 内容 / 路径 / 模型…' : 'Search id / body / path / model…'}
            value={q}
            onChange={(e) => {
              setQ(e.target.value);
              setOffset(0);
            }}
            style={{ maxWidth: 280 }}
          />
          <Select value={state} onChange={(e) => { setState(e.target.value); setOffset(0); }} style={{ maxWidth: 150 }}>
            {STATES.map((s) => (
              <option key={s} value={s}>{s ? (zh ? STATE_LABEL_ZH[s] || s : s) : zh ? '全部状态' : 'All states'}</option>
            ))}
          </Select>
          <Select value={protocol} onChange={(e) => { setProtocol(e.target.value); setOffset(0); }} style={{ maxWidth: 150 }}>
            <option value="">{zh ? '全部协议' : 'All protocols'}</option>
            {['openai_chat', 'openai_responses', 'anthropic', 'gemini', 'mcp'].map((p) => (
              <option key={p} value={p}>{p}</option>
            ))}
          </Select>
          <input placeholder={zh ? '模型' : 'model'} value={model} onChange={(e) => { setModel(e.target.value); setOffset(0); }} style={{ maxWidth: 140 }} />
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
                  <th>{zh ? '模型' : 'Model'}</th>
                  <th>{zh ? '路径' : 'Path'}</th>
                  <th>{zh ? '状态' : 'State'}</th>
                  <th>{zh ? '延迟' : 'Latency'}</th>
                  <th>{zh ? '标记' : 'Flags'}</th>
                </tr>
              </thead>
              <tbody>
                {items.map((r) => (
                  <tr key={r.id} className={r.id === id ? 'selected' : ''} onClick={() => nav(`/requests/${r.id}`)}>
                    <td className="dim nowrap small">{fmtTime(r.createdAt)}</td>
                    <td className="mono">{r.model || '—'}</td>
                    <td className="mono dim nowrap">{r.path}</td>
                    <td><StateBadge state={r.state} /></td>
                    <td className="nowrap">{fmtMs(r.latencyMs)}</td>
                    <td><FlagBadges r={r} /></td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {items.length === 0 && !loading && <Empty>{zh ? '没有匹配的请求。' : 'No requests match.'}</Empty>}
        </div>

        <div className="pager">
          <button className="btn sm" disabled={offset === 0} onClick={() => setOffset(Math.max(0, offset - limit))}>
            {zh ? '上一页' : 'Prev'}
          </button>
          <span className="dim small">
            {offset + 1}–{Math.min(offset + limit, total)} / {total}
          </span>
          <button className="btn sm" disabled={offset + limit >= total} onClick={() => setOffset(offset + limit)}>
            {zh ? '下一页' : 'Next'}
          </button>
        </div>
      </div>

      {detail && (
        <div className="card" style={{ overflow: 'auto' }}>
          <div className="toolbar" style={{ marginBottom: 10 }}>
            <strong className="mono" style={{ fontSize: 12 }}>{detail.id}</strong>
            <div className="spacer" />
            <button className="btn sm" onClick={replay}>↻ {zh ? '回放' : 'Replay'}</button>
            <button className="btn sm" onClick={() => nav(`/tool-calls?requestId=${detail.id}`)}>
              {zh ? '工具调用' : 'Tool Calls'}
            </button>
            <button className="btn sm" onClick={() => nav(`/diff?left=${detail.id}&auto=1`)}>{zh ? '对比' : 'Diff'}</button>
            <button className="btn sm" onClick={() => nav(`/exports?requestId=${detail.id}`)}>{zh ? '导出' : 'Export'}</button>
            <button className="btn sm danger" onClick={del}>{zh ? '删除' : 'Delete'}</button>
            <button className="btn sm" onClick={() => nav('/requests')}>✕</button>
          </div>

          <dl className="kv" style={{ marginBottom: 14 }}>
            <dt>{zh ? '状态' : 'State'}</dt><dd><StateBadge state={detail.state} /></dd>
            <dt>{zh ? '模型' : 'Model'}</dt><dd className="mono">{detail.model || '—'}</dd>
            <dt>{zh ? '路径' : 'Path'}</dt><dd className="mono">{detail.method} {detail.path}</dd>
            <dt><Term term="protocol">{zh ? '协议' : 'Protocol'}</Term></dt><dd>{detail.protocol || '—'}</dd>
            <dt><Term term="provider">{zh ? '服务商' : 'Provider'}</Term></dt><dd className="mono small">{detail.providerId || '—'}</dd>
            <dt><Term term="latency">{zh ? '延迟' : 'Latency'}</Term></dt><dd>{fmtMs(detail.latencyMs)}</dd>
            <dt><Term term="agentSource">{zh ? 'Agent 来源' : 'Agent'}</Term></dt><dd className="small dim">{detail.agentSource || '—'}</dd>
            <dt>{zh ? '创建时间' : 'Created'}</dt><dd className="small">{fmtTime(detail.createdAt)}</dd>
            {detail.error && (<><dt>{zh ? '错误' : 'Error'}</dt><dd style={{ color: 'var(--red)' }}>{detail.error}</dd></>)}
          </dl>

          <div className="tabs">
            <button className={`tab${tab === 'request' ? ' active' : ''}`} onClick={() => setTab('request')}>{zh ? '请求' : 'Request'}</button>
            <button className={`tab${tab === 'response' ? ' active' : ''}`} onClick={() => setTab('response')}>{zh ? '响应' : 'Response'}</button>
            <button className={`tab${tab === 'headers' ? ' active' : ''}`} onClick={() => setTab('headers')}>{zh ? '请求头' : 'Headers'}</button>
            <button className={`tab${tab === 'versions' ? ' active' : ''}`} onClick={() => setTab('versions')}>{zh ? '版本' : 'Versions'} ({versions.length})</button>
          </div>

          {tab === 'request' && (
            <div>
              <div className="toolbar" style={{ marginBottom: 8 }}>
                <span className="dim small">{zh ? '请求体' : 'Request body'}</span>
                <div className="spacer" />
                {!editing ? (
                  <button className="btn sm" onClick={() => setEditing(true)}>{zh ? '编辑' : 'Edit'}</button>
                ) : (
                  <>
                    <button className="btn sm primary" onClick={saveBody}>{zh ? '保存为新版本' : 'Save version'}</button>
                    <button className="btn sm" onClick={() => { setEditing(false); setEditBody(detail.body || ''); }}>{zh ? '取消' : 'Cancel'}</button>
                  </>
                )}
              </div>
              {editing ? (
                <textarea value={editBody} onChange={(e) => setEditBody(e.target.value)} rows={18} />
              ) : (
                <div className="pre">{reqPretty || (zh ? '（空）' : '(empty)')}</div>
              )}
            </div>
          )}

          {tab === 'response' && (
            <div>
              {resp ? (
                <>
                  <dl className="kv" style={{ marginBottom: 12 }}>
                    <dt>{zh ? '状态码' : 'Status'}</dt><dd>{resp.statusCode}</dd>
                    <dt>{zh ? '结束原因' : 'Finish'}</dt><dd>{resp.finishReason || '—'}</dd>
                    <dt><Term term="stream">{zh ? '流式' : 'Stream'}</Term></dt><dd>{resp.stream ? (zh ? '是' : 'yes') : zh ? '否' : 'no'} {resp.chunkCount ? (zh ? `（${resp.chunkCount} 个分片）` : `(${resp.chunkCount} chunks)`) : ''}</dd>
                    <dt><Term term="ttft">{zh ? '首字延迟' : 'TTFT'}</Term></dt><dd>{fmtMs(resp.ttftMs)}</dd>
                    <dt><Term term="usage">{zh ? '用量' : 'Usage'}</Term></dt><dd className="mono small">{JSON.stringify(resp.usage || {})}</dd>
                  </dl>
                  <div className="pre">{tryPretty(respBody) || (zh ? '（空）' : '(empty)')}</div>
                </>
              ) : (
                <Empty>{zh ? '没有记录到响应（被拦截或仍在等待）。' : 'No response recorded (blocked or pending).'}</Empty>
              )}
            </div>
          )}

          {tab === 'headers' && (
            <div className="pre">
              {detail.headers?.length
                ? detail.headers.map((h) => `${h.name}: ${h.value}`).join('\n')
                : zh ? '（无请求头）' : '(no headers)'}
            </div>
          )}

          {tab === 'versions' && (
            <div>
              {versions.length === 0 ? (
                <Empty>{zh ? '暂无版本。' : 'No versions.'}</Empty>
              ) : (
                versions.map((v) => (
                  <div key={v.id} style={{ marginBottom: 10 }}>
                    <div className="toolbar" style={{ marginBottom: 4 }}>
                      <strong className="small">v{v.versionNo}</strong>
                      <span className="dim small">{v.note}</span>
                      <span className="faint small">{fmtTime(v.createdAt)}</span>
                    </div>
                    <div className="pre" style={{ maxHeight: 160 }}>{tryPretty(v.body)}</div>
                  </div>
                ))
              )}
            </div>
          )}
        </div>
      )}
    </div>
  );
}

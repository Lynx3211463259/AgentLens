import { useEffect, useState } from 'react';
import { api, RequestSummary } from '../api';
import { Empty, fmtTime, fmtMs } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Replay() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [requests, setRequests] = useState<RequestSummary[]>([]);
  const [selected, setSelected] = useState<RequestSummary | null>(null);
  const [jobs, setJobs] = useState<any[]>([]);
  const [result, setResult] = useState<any | null>(null);
  const [busy, setBusy] = useState(false);

  const load = async () => {
    try {
      const [r, j] = await Promise.all([
        api.get<{ items: RequestSummary[] }>('/api/v1/requests?limit=100&state=COMPLETED'),
        api.get<any[]>('/api/v1/replay/jobs'),
      ]);
      setRequests(r.items);
      setJobs(j);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const replay = async () => {
    if (!selected) return;
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/replay', { requestId: selected.id });
      setResult(r);
      toast.success(zh ? '回放完成' : 'Replay complete');
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const batch = async () => {
    if (!selected) return;
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/replay/batch', { requestIds: [selected.id], iterations: 3 });
      toast.success(zh ? '批量回放已启动' : 'Batch replay started');
      setResult(r);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? <>将已捕获的请求重新发送到上游，并比对响应差异。</> : 'Re-send a captured request upstream and diff the response.'}</span>
        <div className="spacer" />
        <button className="btn" onClick={batch} disabled={!selected || busy}>{zh ? '批量 ×3' : 'Batch ×3'}</button>
        <button className="btn primary" onClick={replay} disabled={!selected || busy}>
          {busy ? <span className="spin" /> : (zh ? '↻ 回放所选' : '↻ Replay Selected')}
        </button>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: 16 }}>
        <div className="card" style={{ padding: 0 }}>
          <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '已完成的请求' : 'Completed requests'}</div>
          <div className="scroll-x" style={{ maxHeight: 520, overflow: 'auto' }}>
            <table>
              <thead>
                <tr><th>{zh ? '时间' : 'Time'}</th><th>{zh ? '模型' : 'Model'}</th><th>{zh ? '路径' : 'Path'}</th></tr>
              </thead>
              <tbody>
                {requests.map((r) => (
                  <tr key={r.id} className={selected?.id === r.id ? 'selected' : ''} onClick={() => setSelected(r)}>
                    <td className="dim small nowrap">{fmtTime(r.createdAt)}</td>
                    <td className="mono">{r.model || '—'}</td>
                    <td className="mono dim small">{r.path}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
          {requests.length === 0 && <Empty>{zh ? '没有可回放的已完成请求。' : 'No completed requests to replay.'}</Empty>}
        </div>

        <div>
          {result && (
            <div className="card" style={{ marginBottom: 16 }}>
              <h3 className="card-title">{zh ? '回放结果' : 'Replay Result'}</h3>
              <dl className="kv" style={{ marginBottom: 12 }}>
                <dt>{zh ? '状态码' : 'Status'}</dt><dd>{result.statusCode}</dd>
                <dt><Term term="latency">{zh ? '延迟' : 'Latency'}</Term></dt><dd>{fmtMs(result.latencyMs)}</dd>
                <dt>{zh ? '模型' : 'Model'}</dt><dd className="mono">{result.model}</dd>
                {result.diff && (
                  <>
                    <dt>{zh ? '差异' : 'Diff'}</dt>
                    <dd>
                      {result.diff.identical ? (
                        <span className="badge green">{zh ? '完全一致' : 'identical'}</span>
                      ) : (
                        <span className="badge orange">{result.diff.changeCount} {zh ? '处变化' : 'change(s)'}</span>
                      )}
                    </dd>
                  </>
                )}
              </dl>
              {result.diff?.json && (
                <div className="pre" style={{ maxHeight: 200 }}>
                  {result.diff.json.map((d: any, i: number) => `${d.kind} ${d.path}\n  - ${JSON.stringify(d.before)}\n  + ${JSON.stringify(d.after)}`).join('\n')}
                </div>
              )}
              <div style={{ marginTop: 10 }}>
                <label>{zh ? '输出文本' : 'Output text'}</label>
                <div className="pre" style={{ maxHeight: 160 }}>{result.outputText || (zh ? '（无）' : '(none)')}</div>
              </div>
            </div>
          )}

          <div className="card" style={{ padding: 0 }}>
            <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '回放任务' : 'Replay Jobs'}</div>
            <div className="scroll-x" style={{ maxHeight: 260, overflow: 'auto' }}>
              <table>
                <thead>
                  <tr><th>ID</th><th>{zh ? '状态' : 'Status'}</th><th>{zh ? '创建时间' : 'Created'}</th></tr>
                </thead>
                <tbody>
                  {jobs.map((j) => (
                    <tr key={j.id} style={{ cursor: 'default' }}>
                      <td className="mono small">{j.id}</td>
                      <td>{j.status}</td>
                      <td className="dim small">{fmtTime(j.createdAt)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
            {jobs.length === 0 && <Empty>{zh ? '还没有回放任务。' : 'No replay jobs yet.'}</Empty>}
          </div>
        </div>
      </div>
    </div>
  );
}

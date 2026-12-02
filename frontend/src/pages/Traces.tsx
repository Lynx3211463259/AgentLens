import { useEffect, useState } from 'react';
import { api } from '../api';
import { Empty, Badge, fmtTime, fmtMs } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

interface TraceRow {
  id: string;
  rootSpanId: string;
  status: string;
  startedAt: string;
  endedAt: string;
  requestCount: number;
}

export default function Traces() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [traces, setTraces] = useState<TraceRow[]>([]);
  const [selected, setSelected] = useState<any | null>(null);

  const load = async () => {
    try {
      setTraces(await api.get<TraceRow[]>('/api/v1/traces?limit=100'));
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const open = async (id: string) => {
    try {
      setSelected(await api.get(`/api/v1/traces/${id}`));
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">
          {zh
            ? <>按 <Term term="trace">追踪</Term> 分组的请求 <Term term="span">跨度</Term>。每个经代理的请求记录一个跨度。</>
            : <><Term term="request">Requests</Term> grouped by <Term term="trace">trace</Term> as <Term term="span">spans</Term>. Each proxied request records one span.</>}
        </span>
        <div className="spacer" />
        <button className="btn" onClick={load}>{zh ? '刷新' : 'Refresh'}</button>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: '1fr 1fr', gap: 16 }}>
        <div className="card" style={{ padding: 0 }}>
          <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}><Term term="trace">{zh ? '追踪列表' : 'Traces'}</Term></div>
          {traces.length === 0 ? <Empty>{zh ? '还没有记录到追踪。' : 'No traces recorded yet.'}</Empty> : (
            <div className="scroll-x" style={{ maxHeight: 540, overflow: 'auto' }}>
              <table>
                <thead><tr><th><Term term="trace">{zh ? '追踪' : 'Trace'}</Term></th><th>{zh ? '状态' : 'Status'}</th><th><Term term="span">{zh ? '跨度数' : 'Spans'}</Term></th><th>{zh ? '开始时间' : 'Started'}</th></tr></thead>
                <tbody>
                  {traces.map((t) => (
                    <tr key={t.id} className={selected?.id === t.id ? 'selected' : ''} onClick={() => open(t.id)}>
                      <td className="mono small">{t.id.slice(0, 18)}</td>
                      <td><Badge kind={t.status === 'error' ? 'red' : t.status === 'completed' ? 'green' : 'blue'}>{t.status}</Badge></td>
                      <td>{t.requestCount}</td>
                      <td className="dim small nowrap">{fmtTime(t.startedAt)}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            </div>
          )}
        </div>

        <div>
          {!selected ? (
            <div className="card"><Empty>{zh ? '选择一个追踪以查看跨度与事件。' : 'Select a trace to inspect spans and events.'}</Empty></div>
          ) : (
            <>
              <div className="card" style={{ marginBottom: 16 }}>
                <h3 className="card-title"><Term term="trace">{zh ? '追踪' : 'Trace'}</Term> {selected.id.slice(0, 18)}</h3>
                <dl className="kv">
                  <dt>{zh ? '状态' : 'Status'}</dt><dd><Badge kind={selected.status === 'error' ? 'red' : 'green'}>{selected.status}</Badge></dd>
                  <dt><Term term="rootSpan">{zh ? '根跨度' : 'Root span'}</Term></dt><dd className="mono small">{selected.rootSpanId || '—'}</dd>
                  <dt>{zh ? '开始时间' : 'Started'}</dt><dd className="small">{fmtTime(selected.startedAt)}</dd>
                  <dt>{zh ? '结束时间' : 'Ended'}</dt><dd className="small">{fmtTime(selected.endedAt)}</dd>
                  <dt>{zh ? '耗时' : 'Duration'}</dt><dd>{duration(selected.startedAt, selected.endedAt)}</dd>
                </dl>
              </div>

              <div className="card" style={{ padding: 0 }}>
                <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}><Term term="span">{zh ? '跨度' : 'Spans'}</Term> ({(selected.spans || []).length})</div>
                {(selected.spans || []).length === 0 ? <Empty>{zh ? '没有跨度。' : 'No spans.'}</Empty> : (
                  <table>
                    <thead><tr><th>{zh ? '名称' : 'Name'}</th><th>{zh ? '状态' : 'Status'}</th><th>{zh ? '开始时间' : 'Started'}</th><th>{zh ? '耗时' : 'Duration'}</th></tr></thead>
                    <tbody>
                      {selected.spans.map((s: any) => (
                        <tr key={s.id} style={{ cursor: 'default' }}>
                          <td>
                            <strong className="small">{s.name}</strong>
                            <div className="faint mono small">{s.kind} · {s.id.slice(0, 12)}</div>
                          </td>
                          <td><Badge kind={s.status === 'error' ? 'red' : s.status === 'completed' ? 'green' : 'blue'}>{s.status}</Badge></td>
                          <td className="dim small nowrap">{fmtTime(s.startedAt)}</td>
                          <td>{duration(s.startedAt, s.endedAt)}</td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                )}
              </div>

              {(selected.events || []).length > 0 && (
                <div className="card" style={{ marginTop: 16 }}>
                  <h3 className="card-title"><Term term="event">{zh ? '事件' : 'Events'}</Term> ({selected.events.length})</h3>
                  <div className="pre" style={{ maxHeight: 200 }}>
                    {selected.events.map((e: any) => `${fmtTime(e.createdAt)}  ${e.kind}  ${JSON.stringify(e.data)}`).join('\n')}
                  </div>
                </div>
              )}
            </>
          )}
        </div>
      </div>
    </div>
  );
}

function duration(start: string, end: string): string {
  if (!start || !end) return '—';
  const ms = new Date(end).getTime() - new Date(start).getTime();
  if (isNaN(ms)) return '—';
  return fmtMs(ms);
}

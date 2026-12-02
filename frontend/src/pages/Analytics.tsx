import { useEffect, useState } from 'react';
import { api, Overview } from '../api';
import { Empty, fmtMs, fmtTime } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

interface SeriesPoint { bucket: string; count: number; avgLatencyMs: number; }
interface ByModel { model: string; count: number; tokens: number; cost: number; }
interface ByAgent { agentSource: string; count: number; }
interface Usage {
  id: string; requestId: string; model: string; promptTokens: number; completionTokens: number;
  totalTokens: number; cost: number; currency: string; createdAt: string;
}

const RANGES = ['1h', '24h', '7d', '30d'];

export default function Analytics() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [range, setRange] = useState('7d');
  const [ov, setOv] = useState<Overview | null>(null);
  const [series, setSeries] = useState<SeriesPoint[]>([]);
  const [byModel, setByModel] = useState<ByModel[]>([]);
  const [byAgent, setByAgent] = useState<ByAgent[]>([]);
  const [usage, setUsage] = useState<Usage[]>([]);
  const [loading, setLoading] = useState(false);

  const load = async (r: string) => {
    setLoading(true);
    try {
      const [o, s, m, a, u] = await Promise.all([
        api.get<Overview>(`/api/v1/analytics/overview?range=${r}`),
        api.get<SeriesPoint[]>(`/api/v1/analytics/timeseries?range=${r}`),
        api.get<ByModel[]>(`/api/v1/analytics/by-model?range=${r}`),
        api.get<ByAgent[]>(`/api/v1/analytics/by-agent?range=${r}`),
        api.get<Usage[]>(`/api/v1/analytics/usage?range=${r}&limit=100`),
      ]);
      setOv(o); setSeries(s); setByModel(m); setByAgent(a); setUsage(u);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setLoading(false);
    }
  };
  useEffect(() => { load(range); }, [range]);

  const maxCount = Math.max(1, ...series.map((p) => p.count));
  const totalModelTokens = byModel.reduce((a, m) => a + m.tokens, 0) || 1;

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '流量、延迟、词元与成本明细。' : 'Traffic, latency, token and cost breakdowns.'}</span>
        <div className="spacer" />
        <div className="seg">
          {RANGES.map((r) => (
            <button key={r} className={`seg-btn${range === r ? ' active' : ''}`} onClick={() => setRange(r)}>{r}</button>
          ))}
        </div>
      </div>

      {loading && !ov ? <div className="empty"><span className="spin" /> {zh ? '加载中…' : 'Loading…'}</div> : ov && (
        <>
          <div className="stat-grid" style={{ marginBottom: 18 }}>
            <Stat label={zh ? '请求数' : 'Requests'} value={ov.requests} sub={zh ? `${ov.completed} 已完成 / ${ov.failed} 失败` : `${ov.completed} completed / ${ov.failed} failed`} />
            <Stat label={<Term term="latency">{zh ? '平均延迟' : 'Avg Latency'}</Term>} value={fmtMs(ov.avgLatencyMs)} sub={zh ? `范围 ${range}` : `range ${range}`} />
            <Stat label={<Term term="token">{zh ? '总词元数' : 'Total Tokens'}</Term>} value={ov.totalTokens.toLocaleString()} sub={zh ? `${ov.promptTokens} 输入 / ${ov.completionTokens} 输出` : `${ov.promptTokens} in / ${ov.completionTokens} out`} />
            <Stat label={<Term term="cost">{zh ? '预估成本' : 'Est. Cost'}</Term>} value={`$${ov.totalCost.toFixed(4)}`} />
            <Stat label={<Term term="interception">{zh ? '已拦截' : 'Intercepted'}</Term>} value={ov.intercepted} sub={zh ? `${ov.mocked} 模拟 / ${ov.replayed} 回放` : `${ov.mocked} mocked / ${ov.replayed} replayed`} />
          </div>

          <div className="card" style={{ marginBottom: 16 }}>
            <h3 className="card-title">{zh ? '请求量随时间变化' : 'Requests over time'}</h3>
            {series.length === 0 ? <Empty>{zh ? '此范围内没有数据。' : 'No data in this range.'}</Empty> : (
              <div style={{ display: 'flex', alignItems: 'flex-end', gap: 2, height: 160, paddingTop: 10 }}>
                {series.map((p, i) => (
                  <div key={i} title={zh ? `${p.bucket} — ${p.count} 次请求，平均 ${fmtMs(p.avgLatencyMs)}` : `${p.bucket} — ${p.count} req, ${fmtMs(p.avgLatencyMs)} avg`}
                    style={{
                      flex: 1, height: `${Math.max(3, (p.count / maxCount) * 100)}%`,
                      background: 'linear-gradient(180deg, var(--accent), rgba(76,141,255,.3))',
                      borderRadius: '3px 3px 0 0', minWidth: 2,
                    }} />
                ))}
              </div>
            )}
          </div>

          <div className="split" style={{ marginBottom: 16 }}>
            <div className="card">
              <h3 className="card-title">{zh ? '按模型' : 'By Model'}</h3>
              {byModel.length === 0 ? <Empty>{zh ? '没有用量数据。' : 'No usage.'}</Empty> : (
                <table>
                  <thead><tr><th><Term term="model">{zh ? '模型' : 'Model'}</Term></th><th>{zh ? '请求数' : 'Requests'}</th><th><Term term="token">{zh ? '词元' : 'Tokens'}</Term></th><th>{zh ? '占比' : 'Share'}</th><th><Term term="cost">{zh ? '成本' : 'Cost'}</Term></th></tr></thead>
                  <tbody>
                    {byModel.map((m, i) => (
                      <tr key={i} style={{ cursor: 'default' }}>
                        <td className="mono">{m.model || '—'}</td>
                        <td>{m.count}</td>
                        <td>{m.tokens.toLocaleString()}</td>
                        <td style={{ minWidth: 90 }}>
                          <div className="meter"><div style={{ width: `${(m.tokens / totalModelTokens) * 100}%` }} /></div>
                        </td>
                        <td className="dim">${m.cost.toFixed(4)}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              )}
            </div>
            <div className="card">
              <h3 className="card-title">{zh ? '按 Agent 来源' : 'By Agent Source'}</h3>
              {byAgent.length === 0 ? <Empty>{zh ? '没有数据。' : 'No data.'}</Empty> : (
                <table>
                  <thead><tr><th><Term term="agentSource">{zh ? 'Agent' : 'Agent'}</Term></th><th>{zh ? '请求数' : 'Requests'}</th></tr></thead>
                  <tbody>
                    {byAgent.map((a, i) => (
                      <tr key={i} style={{ cursor: 'default' }}>
                        <td className="mono">{a.agentSource || (zh ? '（未知）' : '(unknown)')}</td>
                        <td>{a.count}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              )}
            </div>
          </div>

          <div className="card" style={{ padding: 0 }}>
            <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '最近用量记录' : 'Recent Usage Records'}</div>
            {usage.length === 0 ? <Empty>{zh ? '没有用量记录。' : 'No usage records.'}</Empty> : (
              <div className="scroll-x" style={{ maxHeight: 360, overflow: 'auto' }}>
                <table>
                  <thead><tr><th>{zh ? '时间' : 'Time'}</th><th><Term term="model">{zh ? '模型' : 'Model'}</Term></th><th><Term term="token">{zh ? '输入' : 'Prompt'}</Term></th><th><Term term="token">{zh ? '输出' : 'Completion'}</Term></th><th><Term term="token">{zh ? '合计' : 'Total'}</Term></th><th><Term term="cost">{zh ? '成本' : 'Cost'}</Term></th></tr></thead>
                  <tbody>
                    {usage.map((u) => (
                      <tr key={u.id} style={{ cursor: 'default' }}>
                        <td className="dim small nowrap">{fmtTime(u.createdAt)}</td>
                        <td className="mono">{u.model || '—'}</td>
                        <td>{u.promptTokens}</td>
                        <td>{u.completionTokens}</td>
                        <td>{u.totalTokens}</td>
                        <td className="dim">{u.currency} {u.cost.toFixed(4)}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              </div>
            )}
          </div>
        </>
      )}
    </div>
  );
}

function Stat({ label, value, sub }: { label: React.ReactNode; value: React.ReactNode; sub?: string }) {
  return (
    <div className="stat">
      <div className="stat-label">{label}</div>
      <div className="stat-value">{value}</div>
      {sub && <div className="stat-sub">{sub}</div>}
    </div>
  );
}

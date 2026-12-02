import { useEffect, useState } from 'react';
import { api, Overview, RequestSummary } from '../api';
import { StateBadge, fmtMs, fmtRelative, FlagBadges } from '../ui';
import { useLang, Term } from '../i18n';

interface SeriesPoint {
  bucket: string;
  count: number;
  avgLatencyMs: number;
}
interface ByModel {
  model: string;
  count: number;
  tokens: number;
  cost: number;
}

export default function Dashboard() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const [ov, setOv] = useState<Overview | null>(null);
  const [series, setSeries] = useState<SeriesPoint[]>([]);
  const [byModel, setByModel] = useState<ByModel[]>([]);
  const [recent, setRecent] = useState<RequestSummary[]>([]);
  const [err, setErr] = useState('');

  useEffect(() => {
    (async () => {
      try {
        const [o, s, m, r] = await Promise.all([
          api.get<Overview>('/api/v1/analytics/overview?range=7d'),
          api.get<SeriesPoint[]>('/api/v1/analytics/timeseries?range=24h'),
          api.get<ByModel[]>('/api/v1/analytics/by-model?range=7d'),
          api.get<{ items: RequestSummary[] }>('/api/v1/requests?limit=8'),
        ]);
        setOv(o);
        setSeries(s);
        setByModel(m);
        setRecent(r.items);
      } catch (e: any) {
        setErr(e.message);
      }
    })();
  }, []);

  if (err) return <div className="empty">{zh ? '加载概览失败：' : 'Failed to load dashboard: '}{err}</div>;
  if (!ov)
    return (
      <div className="empty">
        <span className="spin" /> {zh ? '加载中…' : 'Loading…'}
      </div>
    );

  const successRate = ov.requests ? ((ov.completed / ov.requests) * 100).toFixed(1) : '0.0';
  const maxCount = Math.max(1, ...series.map((p) => p.count));

  return (
    <div>
      <div className="stat-grid" style={{ marginBottom: 18 }}>
        <Stat label={zh ? '请求总数' : 'Total Requests'} value={ov.requests} sub={zh ? `已完成 ${ov.completed}` : `${ov.completed} completed`} />
        <Stat label={zh ? '成功率' : 'Success Rate'} value={`${successRate}%`} sub={zh ? `失败 ${ov.failed}` : `${ov.failed} failed`} />
        <Stat label={<Term term="latency">{zh ? '平均延迟' : 'Avg Latency'}</Term>} value={fmtMs(ov.avgLatencyMs)} sub={zh ? '最近 7 天' : 'last 7 days'} />
        <Stat
          label={<Term term="token">{zh ? '总词元' : 'Total Tokens'}</Term>}
          value={ov.totalTokens.toLocaleString()}
          sub={zh ? `输入 ${ov.promptTokens} / 输出 ${ov.completionTokens}` : `${ov.promptTokens} in / ${ov.completionTokens} out`}
        />
        <Stat
          label={<Term term="interception">{zh ? '拦截' : 'Intercepted'}</Term>}
          value={ov.intercepted}
          sub={zh ? `模拟 ${ov.mocked}` : `${ov.mocked} mocked`}
        />
        <Stat label={<Term term="cost">{zh ? '预估成本' : 'Est. Cost'}</Term>} value={`$${ov.totalCost.toFixed(4)}`} sub={zh ? '按服务商定价' : 'provider pricing'} />
      </div>

      <div className="split" style={{ marginBottom: 18 }}>
        <div className="card">
          <h3 className="card-title">{zh ? '请求量（最近 24 小时）' : 'Requests (last 24h)'}</h3>
          {series.length === 0 ? (
            <div className="empty">{zh ? '该时间段内没有流量' : 'No traffic in this window'}</div>
          ) : (
            <div style={{ display: 'flex', alignItems: 'flex-end', gap: 3, height: 140, paddingTop: 10 }}>
              {series.map((p, i) => (
                <div
                  key={i}
                  title={zh ? `${p.bucket} — ${p.count} 次请求，平均 ${fmtMs(p.avgLatencyMs)}` : `${p.bucket} — ${p.count} req, ${fmtMs(p.avgLatencyMs)} avg`}
                  style={{
                    flex: 1,
                    height: `${Math.max(4, (p.count / maxCount) * 100)}%`,
                    background: 'linear-gradient(180deg, var(--accent), rgba(76,141,255,.35))',
                    borderRadius: '3px 3px 0 0',
                    minWidth: 3,
                  }}
                />
              ))}
            </div>
          )}
        </div>
        <div className="card">
          <h3 className="card-title">{zh ? '模型使用排行' : 'Top Models'}</h3>
          {byModel.length === 0 ? (
            <div className="empty">{zh ? '暂无模型使用记录' : 'No model usage yet'}</div>
          ) : (
            <table>
              <thead>
                <tr>
                  <th>{zh ? '模型' : 'Model'}</th>
                  <th>{zh ? '请求数' : 'Requests'}</th>
                  <th><Term term="token">{zh ? '词元' : 'Tokens'}</Term></th>
                </tr>
              </thead>
              <tbody>
                {byModel.slice(0, 6).map((m, i) => (
                  <tr key={i} style={{ cursor: 'default' }}>
                    <td className="mono">{m.model || '—'}</td>
                    <td>{m.count}</td>
                    <td>{m.tokens.toLocaleString()}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}
        </div>
      </div>

      <div className="card">
        <h3 className="card-title">{zh ? '最近请求' : 'Recent Requests'}</h3>
        {recent.length === 0 ? (
          <div className="empty">
            {zh
              ? '还没有捕获到请求。把 Agent 的 base_url 指向本地代理即可开始。'
              : 'No requests captured yet. Point an agent at the local proxy to get started.'}
          </div>
        ) : (
          <div className="scroll-x">
            <table>
              <thead>
                <tr>
                  <th>{zh ? '时间' : 'Time'}</th>
                  <th>{zh ? '模型' : 'Model'}</th>
                  <th>{zh ? '路径' : 'Path'}</th>
                  <th>{zh ? '状态' : 'State'}</th>
                  <th><Term term="latency">{zh ? '延迟' : 'Latency'}</Term></th>
                  <th>{zh ? '标记' : 'Flags'}</th>
                </tr>
              </thead>
              <tbody>
                {recent.map((r) => (
                  <tr key={r.id} style={{ cursor: 'default' }}>
                    <td className="dim nowrap">{fmtRelative(r.createdAt)}</td>
                    <td className="mono">{r.model || '—'}</td>
                    <td className="mono dim">{r.path}</td>
                    <td><StateBadge state={r.state} /></td>
                    <td className="nowrap">{fmtMs(r.latencyMs)}</td>
                    <td><FlagBadges r={r} /></td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        )}
      </div>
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

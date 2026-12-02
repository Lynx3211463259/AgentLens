import { useEffect, useState } from 'react';
import { api } from '../api';
import { fmtMs } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Stress() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [body, setBody] = useState('{"model":"mock-model","messages":[{"role":"user","content":"hi"}]}');
  const [path, setPath] = useState('/v1/chat/completions');
  const [model, setModel] = useState('');
  const [concurrency, setConcurrency] = useState(4);
  const [total, setTotal] = useState(20);
  const [useMock, setUseMock] = useState(true);
  const [running, setRunning] = useState(false);
  const [result, setResult] = useState<any | null>(null);
  const [jobId, setJobId] = useState('');
  const [runs, setRuns] = useState<any[]>([]);

  const loadRuns = async () => {
    try {
      const r = await api.get<any[]>('/api/v1/schedules/runs?limit=20');
      setRuns(r.filter((x) => x.jobId && x.jobId.startsWith('stressjob')));
    } catch { /* status is best-effort */ }
  };
  useEffect(() => { loadRuns(); }, []);

  useEffect(() => {
    if (!jobId) return;
    const timer = setInterval(async () => {
      try {
        const r = await api.get<any>(`/api/v1/schedules/runs?limit=100`);
        const job = r.find((x: any) => x.id === jobId);
        if (job && job.status !== 'queued' && job.status !== 'running') {
          setResult(job.result || job);
          setJobId('');
          setRunning(false);
          toast.success(zh ? '压测完成' : 'Stress test complete');
          loadRuns();
        }
      } catch { /* keep polling */ }
    }, 1000);
    return () => clearInterval(timer);
  }, [jobId, zh, toast]);

  const run = async () => {
    let parsed: any;
    try {
      parsed = JSON.parse(body);
    } catch {
      toast.error(zh ? '请求体不是合法的 JSON' : 'Request body is not valid JSON');
      return;
    }
    setRunning(true);
    try {
      const r = await api.post<any>('/api/v1/lab/stress', {
        path,
        body: JSON.stringify(parsed),
        model,
        concurrency: Number(concurrency),
        total: Number(total),
        useMock,
      });
      setJobId(r.jobId);
      toast.success(zh ? '压测已加入后台队列' : 'Stress test queued');
    } catch (e: any) {
      toast.error(e.message);
      setRunning(false);
    }
  };

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{zh ? '压力 / 负载测试' : 'Load / Stress Test'}</h3>
        <div className="split">
          <div>
            <div className="form-row">
              <div>
                <label>{zh ? '路径' : 'Path'}</label>
                <input value={path} onChange={(e) => setPath(e.target.value)} />
              </div>
              <div>
                <label>{zh ? '模型覆盖（可选）' : 'Model override (optional)'}</label>
                <input value={model} onChange={(e) => setModel(e.target.value)} placeholder={zh ? '留空则使用请求体中的模型' : 'leave blank to use body'} />
              </div>
            </div>
            <label>{zh ? '请求体' : 'Request body'}</label>
            <textarea value={body} onChange={(e) => setBody(e.target.value)} rows={10} />
          </div>
          <div>
            <div className="form-row">
              <div>
                <label><Term term="concurrency">{zh ? '并发数' : 'Concurrency'}</Term></label>
                <input type="number" min={1} max={64} value={concurrency} onChange={(e) => setConcurrency(Number(e.target.value))} />
              </div>
              <div>
                <label>{zh ? '请求总数' : 'Total requests'}</label>
                <input type="number" min={1} max={5000} value={total} onChange={(e) => setTotal(Number(e.target.value))} />
              </div>
            </div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={useMock} onChange={(e) => setUseMock(e.target.checked)} />
              <Term term="mock">{zh ? '使用模拟响应（不调用真实模型）' : 'Serve from mock (no real model calls)'}</Term>
            </label>
            <button className="btn primary" style={{ marginTop: 16 }} onClick={run} disabled={running}>
              {running ? <span className="spin" /> : (zh ? '⚡ 开始压测' : '⚡ Run Stress Test')}
            </button>
            <p className="faint small" style={{ marginTop: 10 }}>
              {zh ? '与实时流量使用同一套代理引擎。模拟模式可避免调用上游。' : 'Uses the same proxy engine as live traffic. Mock mode avoids upstream calls.'}
            </p>
          </div>
        </div>
      </div>

      {jobId && (
        <div className="card">
          <p className="dim small">{zh ? '压测正在后台运行…' : 'Stress test running in background…'} <span className="mono">{jobId}</span></p>
        </div>
      )}

      {result && (
        <div className="card">
          <h3 className="card-title">
            {zh ? '结果' : 'Results'} — <span className="badge green">{result.success} {zh ? '成功' : 'ok'}</span>{' '}
            {result.failed > 0 && <span className="badge red">{result.failed} {zh ? '失败' : 'failed'}</span>}
          </h3>
          <div className="stat-grid" style={{ marginBottom: 16 }}>
            <Stat label={zh ? '总数' : 'Total'} value={String(result.total)} />
            <Stat label={zh ? '并发数' : 'Concurrency'} value={String(result.concurrency)} />
            <Stat label={zh ? '总耗时' : 'Wall time'} value={fmtMs(result.wallMs)} />
            <Stat label={<Term term="throughput">{zh ? '吞吐量' : 'Throughput'}</Term>} value={`${(result.throughputPerSec || 0).toFixed(1)} ${zh ? '请求/秒' : 'req/s'}`} />
          </div>
          <div className="stat-grid" style={{ marginBottom: 16 }}>
            <Stat label={<Term term="latency">{zh ? '平均' : 'Avg'}</Term>} value={fmtMs(result.avgLatencyMs)} />
            <Stat label={<Term term="percentile">{zh ? 'P50 中位数' : 'P50 median'}</Term>} value={fmtMs(result.p50)} />
            <Stat label={<Term term="percentile">{zh ? 'P90 分位' : 'P90 percentile'}</Term>} value={fmtMs(result.p90)} />
            <Stat label={<Term term="percentile">{zh ? 'P99 分位' : 'P99 percentile'}</Term>} value={fmtMs(result.p99)} />
          </div>
          <div className="stat-grid">
            <Stat label={zh ? '最小' : 'Min'} value={fmtMs(result.minLatencyMs)} />
            <Stat label={zh ? '最大' : 'Max'} value={fmtMs(result.maxLatencyMs)} />
          </div>
          {result.errors?.length > 0 && (
            <div style={{ marginTop: 16 }}>
              <label>{zh ? '错误示例' : 'Sample errors'}</label>
              <div className="pre" style={{ maxHeight: 160 }}>{result.errors.join('\n')}</div>
            </div>
          )}
        </div>
      )}
    </div>
  );
}

function Stat({ label, value }: { label: React.ReactNode; value: string }) {
  return (
    <div className="stat">
      <div className="stat-value">{value}</div>
      <div className="stat-label">{label}</div>
    </div>
  );
}

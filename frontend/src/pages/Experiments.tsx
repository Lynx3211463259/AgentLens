import { useEffect, useState } from 'react';
import { api, ModelRecord } from '../api';
import { Empty, fmtTime, fmtMs } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Experiments() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [experiments, setExperiments] = useState<any[]>([]);
  const [models, setModels] = useState<ModelRecord[]>([]);
  const [body, setBody] = useState('{"messages":[{"role":"user","content":"Say hello in one sentence."}]}');
  const [selectedModels, setSelectedModels] = useState<string[]>([]);
  const [running, setRunning] = useState(false);
  const [detail, setDetail] = useState<any | null>(null);

  const load = async () => {
    try {
      const [e, m] = await Promise.all([
        api.get<any[]>('/api/v1/experiments'),
        api.get<ModelRecord[]>('/api/v1/models'),
      ]);
      setExperiments(e);
      setModels(m);
    } catch (err: any) {
      toast.error(err.message);
    }
  };
  useEffect(() => { load(); }, []);

  const toggleModel = (id: string) => {
    setSelectedModels((prev) => (prev.includes(id) ? prev.filter((x) => x !== id) : [...prev, id]));
  };

  const run = async () => {
    if (selectedModels.length < 1) {
      toast.error(zh ? '请至少选择一个模型' : 'Select at least one model');
      return;
    }
    setRunning(true);
    try {
      const r = await api.post<any>('/api/v1/experiments/run', {
        name: `${zh ? '实验' : 'Experiment'} ${new Date().toLocaleTimeString()}`,
        path: '/v1/chat/completions',
        body,
        models: selectedModels.map((m) => ({ model: m })),
      });
      toast.success(zh ? '实验已完成' : 'Experiment completed');
      setDetail(r);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setRunning(false);
    }
  };

  const open = async (id: string) => {
    try {
      setDetail(await api.get(`/api/v1/experiments/${id}`));
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{zh ? '新建多模型对比实验' : 'New Multi-Model Experiment'}</h3>
        <div className="split">
          <div>
            <label>{zh ? '请求体' : 'Request body'}</label>
            <textarea value={body} onChange={(e) => setBody(e.target.value)} rows={10} />
          </div>
          <div>
            <label>{zh ? '参与对比的模型' : 'Models to compare'}</label>
            <div style={{ maxHeight: 200, overflow: 'auto', border: '1px solid var(--border)', borderRadius: 6, padding: 8 }}>
              {models.length === 0 ? <span className="faint small">{zh ? '还没有配置模型。' : 'No models configured.'}</span> :
                models.map((m) => (
                  <label key={m.id} style={{ display: 'flex', alignItems: 'center', gap: 8, marginBottom: 6 }}>
                    <input type="checkbox" style={{ width: 'auto' }} checked={selectedModels.includes(m.modelId)} onChange={() => toggleModel(m.modelId)} />
                    <span className="mono small">{m.modelId}</span>
                  </label>
                ))}
            </div>
            <button className="btn primary" style={{ marginTop: 12 }} onClick={run} disabled={running}>
              {running ? <span className="spin" /> : (zh ? '运行实验' : 'Run Experiment')}
            </button>
          </div>
        </div>
      </div>

      {detail && (
        <div className="card" style={{ marginBottom: 16 }}>
          <h3 className="card-title">{zh ? '结果' : 'Results'} — {detail.name}</h3>
          <div className="scroll-x">
            <table>
              <thead>
                <tr><th>{zh ? '模型' : 'Model'}</th><th>{zh ? '状态' : 'Status'}</th><th><Term term="latency">{zh ? '延迟' : 'Latency'}</Term></th><th><Term term="ttft">{zh ? '首字延迟' : 'TTFT'}</Term></th><th>{zh ? '输出' : 'Output'}</th></tr>
              </thead>
              <tbody>
                {(detail.results || []).map((r: any, i: number) => (
                  <tr key={i} style={{ cursor: 'default' }}>
                    <td className="mono">{r.model}</td>
                    <td>{r.status === 'ok' ? <span className="badge green">ok</span> : <span className="badge red">{r.error}</span>}</td>
                    <td>{fmtMs(r.latencyMs)}</td>
                    <td>{fmtMs(r.ttftMs)}</td>
                    <td className="small" style={{ maxWidth: 360 }}>{r.outputText}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>
      )}

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '历史实验' : 'Past Experiments'}</div>
        {experiments.length === 0 ? <Empty>{zh ? '还没有实验。' : 'No experiments yet.'}</Empty> : (
          <table>
            <thead>
              <tr><th>{zh ? '名称' : 'Name'}</th><th>{zh ? '状态' : 'Status'}</th><th>{zh ? '创建时间' : 'Created'}</th><th></th></tr>
            </thead>
            <tbody>
              {experiments.map((e) => (
                <tr key={e.id} style={{ cursor: 'default' }}>
                  <td><strong>{e.name}</strong><div className="faint mono small">{e.id}</div></td>
                  <td><span className={`badge ${e.status === 'completed' ? 'green' : 'orange'}`}>{e.status}</span></td>
                  <td className="dim small">{fmtTime(e.createdAt)}</td>
                  <td style={{ textAlign: 'right' }}><button className="btn sm" onClick={() => open(e.id)}>{zh ? '查看' : 'View'}</button></td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>
    </div>
  );
}

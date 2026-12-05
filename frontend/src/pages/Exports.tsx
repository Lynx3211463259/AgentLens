import { useCallback, useEffect, useState } from 'react';
import { useSearchParams } from 'react-router-dom';
import { api, ExportJob } from '../api';
import { Badge, Empty, fmtTime, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

interface FormState {
  format: 'jsonl' | 'har';
  masking: boolean;
  includeResponse: boolean;
  async: boolean;
  query: string;
  projectId: string;
  model: string;
  state: string;
  from: string;
  to: string;
}

const defaultForm = (): FormState => ({
  format: 'jsonl', masking: true, includeResponse: true, async: false,
  query: '', projectId: '', model: '', state: '', from: '', to: '',
});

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

function statusKind(s: string) {
  if (s === 'done') return 'green';
  if (s === 'failed') return 'red';
  if (s === 'running') return 'cyan';
  return 'gray';
}

export default function Exports() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [params] = useSearchParams();
  const [form, setForm] = useState<FormState>(() => {
    const f = defaultForm();
    const rid = params.get('requestId');
    if (rid) f.query = rid;
    return f;
  });
  const [jobs, setJobs] = useState<ExportJob[]>([]);
  const [busy, setBusy] = useState(false);

  const set = (patch: Partial<FormState>) => setForm((old) => ({ ...old, ...patch }));

  const load = useCallback(async () => {
    try {
      const r = await api.get<{ items: ExportJob[] }>('/api/v1/export/jobs?limit=50');
      setJobs(r.items || []);
    } catch (e: any) {
      toast.error(e.message);
    }
  }, [toast]);
  useEffect(() => { load(); }, [load]);

  const run = async () => {
    setBusy(true);
    try {
      const filters: any = {};
      if (form.query.trim()) filters.query = form.query.trim();
      if (form.projectId.trim()) filters.projectId = form.projectId.trim();
      if (form.model.trim()) filters.model = form.model.trim();
      if (form.state.trim()) filters.state = form.state.trim();
      if (form.from) filters.from = form.from;
      if (form.to) filters.to = form.to;
      const payload = {
        format: form.format,
        masking: form.masking,
        includeResponse: form.includeResponse,
        async: form.async,
        filters,
      };
      if (form.async) {
        const r = await api.post<{ jobId: string }>('/api/v1/export', payload);
        toast.success(zh ? `导出任务已创建：${r.jobId}` : `Export job queued: ${r.jobId}`);
        load();
      } else {
        const { blob, fileName } = await api.download('/api/v1/export', payload);
        saveBlob(blob, fileName);
        toast.success(zh ? '导出已下载' : 'Export downloaded');
      }
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const download = async (job: ExportJob) => {
    try {
      const { blob, fileName } = await api.download(`/api/v1/export/download/${job.id}`);
      saveBlob(blob, fileName);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{zh ? '新建导出' : 'New Export'}</h3>
        <div className="form-row">
          <div>
            <label>{zh ? '格式' : 'Format'}</label>
            <Select value={form.format} onChange={(e) => set({ format: e.target.value as any })}>
              <option value="jsonl"><Term term="jsonl">JSONL</Term></option>
              <option value="har"><Term term="har">HAR 1.2</Term></option>
            </Select>
          </div>
          <div>
            <label>{zh ? '查询（ID/内容/路径/模型）' : 'Query (id/body/path/model)'}</label>
            <input value={form.query} onChange={(e) => set({ query: e.target.value })} />
          </div>
          <div>
            <label>{zh ? '项目 ID' : 'Project ID'}</label>
            <input value={form.projectId} onChange={(e) => set({ projectId: e.target.value })} />
          </div>
        </div>
        <div className="form-row">
          <div>
            <label>{zh ? '模型' : 'Model'}</label>
            <input value={form.model} onChange={(e) => set({ model: e.target.value })} />
          </div>
          <div>
            <label>{zh ? '状态' : 'State'}</label>
            <input value={form.state} onChange={(e) => set({ state: e.target.value })} />
          </div>
          <div>
            <label>{zh ? '起始时间' : 'From'}</label>
            <input value={form.from} onChange={(e) => set({ from: e.target.value })} placeholder="2026-01-01T00:00:00Z" />
          </div>
          <div>
            <label>{zh ? '结束时间' : 'To'}</label>
            <input value={form.to} onChange={(e) => set({ to: e.target.value })} placeholder="2026-01-02T00:00:00Z" />
          </div>
        </div>
        <div className="toolbar">
          <label style={{ display: 'flex', alignItems: 'center', gap: 6, margin: 0 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={form.masking}
                   onChange={(e) => set({ masking: e.target.checked })} />
            {zh ? <Term term="masking">导出时脱敏</Term> : <Term term="masking">Mask on export</Term>}
          </label>
          <label style={{ display: 'flex', alignItems: 'center', gap: 6, margin: 0 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={form.includeResponse}
                   onChange={(e) => set({ includeResponse: e.target.checked })} />
            {zh ? '包含响应' : 'Include responses'}
          </label>
          <label style={{ display: 'flex', alignItems: 'center', gap: 6, margin: 0 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={form.async}
                   onChange={(e) => set({ async: e.target.checked })} />
            {zh ? '后台任务' : 'Background job'}
          </label>
          <div className="spacer" />
          <button className="btn primary" onClick={run} disabled={busy}>
            {busy ? <span className="spin" /> : zh ? '生成导出' : 'Generate Export'}
          </button>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? <><Term term="masking">脱敏</Term>仅在导出边界生效，不会修改已存储数据。</> : <><Term term="masking">Masking</Term> is applied at export time; stored data is never modified.</>}
        </p>
      </div>

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>
          {zh ? '导出任务' : 'Export Jobs'}
          <button className="btn sm" style={{ marginLeft: 12 }} onClick={load}>{zh ? '刷新' : 'Refresh'}</button>
        </div>
        {jobs.length === 0 ? <Empty>{zh ? '暂无导出任务。' : 'No export jobs yet.'}</Empty> : (
          <div className="scroll-x"><table>
            <thead><tr>
              <th>{zh ? '创建时间' : 'Created'}</th><th>{zh ? '格式' : 'Format'}</th>
              <th>{zh ? '状态' : 'Status'}</th><th>{zh ? '总数' : 'Total'}</th>
              <th>{zh ? '已完成' : 'Done'}</th><th>{zh ? '错误' : 'Error'}</th><th />
            </tr></thead>
            <tbody>{jobs.map((j) => (
              <tr key={j.id}>
                <td className="small dim nowrap">{fmtTime(j.createdAt)}</td>
                <td className="mono">{j.format}</td>
                <td><Badge kind={statusKind(j.status)}>{j.status}</Badge></td>
                <td>{j.total}</td><td>{j.done}</td>
                <td className="small" style={{ color: j.error ? 'var(--red)' : undefined }}>{j.error || '—'}</td>
                <td>{j.status === 'done' && <button className="btn sm" onClick={() => download(j)}>
                  {zh ? '下载' : 'Download'}
                </button>}</td>
              </tr>
            ))}</tbody>
          </table></div>
        )}
      </div>
    </div>
  );
}

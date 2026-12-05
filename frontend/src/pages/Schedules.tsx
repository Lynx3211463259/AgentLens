import { useEffect, useState } from 'react';
import { api } from '../api';
import { Empty, fmtTime, Select } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

interface Schedule {
  id: string;
  kind: 'replay' | 'stress';
  name: string;
  config: any;
  cronExpr: string;
  startAt: string;
  stopAt: string;
  enabled: boolean;
  overlapPolicy: string;
  lastRunAt: string;
  nextRunAt: string;
}

interface Run {
  id: string;
  scheduleId: string;
  status: string;
  jobId: string;
  error: string;
  startedAt: string;
  endedAt: string;
}

const blank = (): Schedule => ({
  id: '', kind: 'replay', name: '', config: {}, cronExpr: '', startAt: '', stopAt: '',
  enabled: true, overlapPolicy: 'skip', lastRunAt: '', nextRunAt: '',
});

export default function Schedules() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<Schedule[]>([]);
  const [runs, setRuns] = useState<Run[]>([]);
  const [editing, setEditing] = useState<Schedule | null>(null);
  const [busy, setBusy] = useState(false);

  const load = async () => {
    try {
      const [s, r] = await Promise.all([
        api.get<Schedule[]>('/api/v1/schedules'),
        api.get<Run[]>('/api/v1/schedules/runs'),
      ]);
      setItems(s);
      setRuns(r);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const save = async () => {
    if (!editing) return;
    const payload = {
      kind: editing.kind, name: editing.name, config: editing.config,
      cronExpr: editing.cronExpr, startAt: editing.startAt, stopAt: editing.stopAt,
      enabled: editing.enabled, overlapPolicy: editing.overlapPolicy,
    };
    setBusy(true);
    try {
      if (editing.id) await api.put(`/api/v1/schedules/${editing.id}`, payload);
      else await api.post('/api/v1/schedules', payload);
      toast.success(zh ? '计划已保存' : 'Schedule saved');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const remove = async (id: string) => {
    try {
      await api.del(`/api/v1/schedules/${id}`);
      toast.success(zh ? '已删除' : 'Deleted');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const runNow = async (id: string) => {
    setBusy(true);
    try {
      await api.post(`/api/v1/schedules/${id}/run`, {});
      toast.success(zh ? '已加入执行队列' : 'Queued for execution');
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const patch = (path: string[], value: any) => {
    if (!editing) return;
    const next: any = { ...editing };
    if (path[0] === 'config') next.config = { ...next.config, [path[1]]: value };
    else next[path[0]] = value;
    setEditing(next);
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">
          {zh ? '定时执行批量回放或压力测试；作业在后台队列运行。' : 'Run batch replay or stress tests on a schedule; jobs execute in the background.'}
        </span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing(blank())}>{zh ? '+ 新建计划' : '+ New Schedule'}</button>
      </div>

      <div className="card" style={{ padding: 0, marginBottom: 16 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '计划' : 'Schedules'}</div>
        <div className="scroll-x">
          <table>
            <thead>
              <tr>
                <th>{zh ? '名称' : 'Name'}</th><th>{zh ? '类型' : 'Kind'}</th>
                <th>Cron</th><th>{zh ? '下次运行' : 'Next run'}</th>
                <th>{zh ? '上次运行' : 'Last run'}</th><th>{zh ? '状态' : 'Status'}</th><th />
              </tr>
            </thead>
            <tbody>
              {items.map((s) => (
                <tr key={s.id}>
                  <td>{s.name || '—'}</td>
                  <td><span className="badge purple">{s.kind}</span></td>
                  <td className="mono small">{s.cronExpr || fmtTime(s.startAt)}</td>
                  <td className="dim small">{fmtTime(s.nextRunAt)}</td>
                  <td className="dim small">{fmtTime(s.lastRunAt)}</td>
                  <td><span className={`badge ${s.enabled ? 'green' : 'gray'}`}>{s.enabled ? (zh ? '启用' : 'enabled') : (zh ? '停用' : 'disabled')}</span></td>
                  <td className="nowrap">
                    <button className="btn small" onClick={() => setEditing(s)}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn small" onClick={() => runNow(s.id)} disabled={busy}>{zh ? '立即运行' : 'Run now'}</button>{' '}
                    <button className="btn small" onClick={() => remove(s.id)}>{zh ? '删除' : 'Delete'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
        {items.length === 0 && <Empty>{zh ? '还没有计划。' : 'No schedules yet.'}</Empty>}
      </div>

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '运行历史' : 'Run History'}</div>
        <div className="scroll-x" style={{ maxHeight: 260, overflow: 'auto' }}>
          <table>
            <thead>
              <tr><th>ID</th><th>{zh ? '计划' : 'Schedule'}</th><th>{zh ? '状态' : 'Status'}</th><th>{zh ? '开始' : 'Started'}</th><th>{zh ? '结束' : 'Ended'}</th></tr>
            </thead>
            <tbody>
              {runs.map((r) => (
                <tr key={r.id}>
                  <td className="mono small">{r.id}</td>
                  <td className="mono small">{r.scheduleId || '—'}</td>
                  <td><span className={`badge ${r.status === 'failed' ? 'red' : r.status === 'running' ? 'orange' : 'green'}`}>{r.status}</span>{r.error ? ` ${r.error}` : ''}</td>
                  <td className="dim small">{fmtTime(r.startedAt)}</td>
                  <td className="dim small">{fmtTime(r.endedAt)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
        {runs.length === 0 && <Empty>{zh ? '还没有运行记录。' : 'No runs yet.'}</Empty>}
      </div>

      {editing && (
        <div className="modal-backdrop" onClick={() => setEditing(null)}>
          <div className="modal" onClick={(e) => e.stopPropagation()}>
            <h3 className="card-title">{editing.id ? (zh ? '编辑计划' : 'Edit Schedule') : (zh ? '新建计划' : 'New Schedule')}</h3>
            <div className="form-group">
              <label>{zh ? '名称' : 'Name'}</label>
              <input value={editing.name} onChange={(e) => patch(['name'], e.target.value)} />
            </div>
            <div className="form-row">
              <div>
                <label>{zh ? '类型' : 'Kind'}</label>
                <Select value={editing.kind} onChange={(e) => patch(['kind'], e.target.value)}>
                  <option value="replay">{zh ? '批量回放' : 'Batch replay'}</option>
                  <option value="stress">{zh ? '压力测试' : 'Stress test'}</option>
                </Select>
              </div>
              <div>
                <label>Cron（{zh ? '分 时 日 月 周，UTC' : 'min hour dom mon dow, UTC'}）</label>
                <input value={editing.cronExpr} onChange={(e) => patch(['cronExpr'], e.target.value)} placeholder="0 3 * * *" />
              </div>
            </div>
            <div className="form-row">
              <div>
                <label>{zh ? '开始时间（可选）' : 'Start at (optional)'}</label>
                <input value={editing.startAt} onChange={(e) => patch(['startAt'], e.target.value)} placeholder="2026-01-01T00:00:00.000Z" />
              </div>
              <div>
                <label>{zh ? '结束时间（可选）' : 'Stop at (optional)'}</label>
                <input value={editing.stopAt} onChange={(e) => patch(['stopAt'], e.target.value)} placeholder="2026-12-31T00:00:00.000Z" />
              </div>
            </div>
            <div className="form-group">
              <label>{zh ? '作业配置（JSON）' : 'Job config (JSON)'}</label>
              <textarea rows={8} value={JSON.stringify(editing.config, null, 2)} onChange={(e) => {
                try { patch(['config'], JSON.parse(e.target.value)); } catch { /* keep typing */ }
              }} />
            </div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }} checked={editing.enabled}
                     onChange={(e) => patch(['enabled'], e.target.checked)} />
              {zh ? '启用' : 'Enabled'}
            </label>
            <div className="toolbar" style={{ marginTop: 16 }}>
              <div className="spacer" />
              <button className="btn" onClick={() => setEditing(null)}>{zh ? '取消' : 'Cancel'}</button>
              <button className="btn primary" onClick={save} disabled={busy}>{zh ? '保存' : 'Save'}</button>
            </div>
          </div>
        </div>
      )}
    </div>
  );
}

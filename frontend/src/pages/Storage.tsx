import { useEffect, useState } from 'react';
import { api } from '../api';
import { Empty, fmtTime } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

interface StorageStats {
  requests: number;
  responses: number;
  usageRecords: number;
  databaseBytes: number;
  dbPath: string;
  dataDir: string;
  logDir: string;
  backupDir?: string;
  portable: boolean;
}

interface Backup {
  id: string;
  path: string;
  sizeBytes: number;
  kind: string;
  createdAt: string;
}

function fmtBytes(n: number): string {
  if (n == null) return '—';
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  if (n < 1024 * 1024 * 1024) return `${(n / (1024 * 1024)).toFixed(1)} MB`;
  return `${(n / (1024 * 1024 * 1024)).toFixed(2)} GB`;
}

export default function Storage() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [stats, setStats] = useState<StorageStats | null>(null);
  const [backups, setBackups] = useState<Backup[]>([]);
  const [busy, setBusy] = useState(false);
  const [pruneDays, setPruneDays] = useState(30);

  const load = async () => {
    try {
      const [s, b] = await Promise.all([
        api.get<StorageStats>('/api/v1/storage/stats'),
        api.get<Backup[]>('/api/v1/storage/backups'),
      ]);
      setStats(s);
      setBackups(b);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const backup = async () => {
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/storage/backup');
      toast.success(zh ? `备份已创建（${fmtBytes(r.sizeBytes)}）` : `Backup created (${fmtBytes(r.sizeBytes)})`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const prune = async () => {
    if (!confirm(zh ? `确定删除超过 ${pruneDays} 天的请求？此操作无法撤销。` : `Delete requests older than ${pruneDays} days? This cannot be undone.`)) return;
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/storage/prune', { days: Number(pruneDays) });
      toast.success(zh ? `已删除 ${r.deleted} 条请求` : `Deleted ${r.deleted} requests`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const restore = async (b: Backup) => {
    if (!confirm(zh
      ? `将用该备份覆盖当前数据库：\n${b.path}\n\n恢复前会自动生成一份当前状态的快照备份。继续？`
      : `Restore this backup over the current database?\n${b.path}\n\nA snapshot of the current state will be saved first.`)) return;
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/storage/restore', { backupId: b.id });
      toast.success(zh ? '已从备份恢复' : 'Restored from backup');
      if (r?.safetyBackup) toast.success(zh ? `恢复前快照：${r.safetyBackup}` : `Pre-restore snapshot: ${r.safetyBackup}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  const purge = async () => {    if (!confirm(zh ? '确定永久删除所有已捕获的请求与响应？此操作无法撤销。' : 'Permanently delete ALL captured requests and responses? This cannot be undone.')) return;
    if (!confirm(zh ? '请再次确认：没有备份将无法恢复。' : 'Are you absolutely sure? There is no recovery without a backup.')) return;
    setBusy(true);
    try {
      const r = await api.post<any>('/api/v1/storage/purge', { confirm: true });
      toast.success(zh ? `已清空 ${r.deleted} 条请求` : `Purged ${r.deleted} requests`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  };

  if (!stats) return <div className="empty"><span className="spin" /> {zh ? '加载中…' : 'Loading…'}</div>;

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '数据库位置、备份与数据保留策略。' : 'Database location, backups and retention.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={backup} disabled={busy}>{zh ? '创建备份' : 'Create Backup'}</button>
      </div>

      <div className="stat-grid" style={{ marginBottom: 18 }}>
        <Stat label={zh ? '请求数' : 'Requests'} value={stats.requests.toLocaleString()} />
        <Stat label={zh ? '响应数' : 'Responses'} value={stats.responses.toLocaleString()} />
        <Stat label={zh ? '用量记录' : 'Usage Records'} value={stats.usageRecords.toLocaleString()} />
        <Stat label={zh ? '数据库大小' : 'Database Size'} value={fmtBytes(stats.databaseBytes)} />
        <Stat label={zh ? '运行模式' : 'Mode'} value={stats.portable ? (zh ? '便携版' : 'Portable') : (zh ? '安装版' : 'Installed')} />
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="fileLocation">{zh ? '路径' : 'Paths'}</Term></h3>
        <dl className="kv">
          <dt>{zh ? '数据库' : 'Database'}</dt><dd className="mono small">{stats.dbPath}</dd>
          <dt>{zh ? '数据目录' : 'Data dir'}</dt><dd className="mono small">{stats.dataDir}</dd>
          <dt><Term term="logDir">{zh ? '日志目录' : 'Log dir'}</Term></dt><dd className="mono small">{stats.logDir}</dd>
          <dt><Term term="backupDir">{zh ? '备份目录' : 'Backup dir'}</Term></dt><dd className="mono small">{stats.backupDir || '—'}</dd>
        </dl>
      </div>

      <div className="split" style={{ marginBottom: 16 }}>
        <div className="card">
          <h3 className="card-title">{zh ? '数据保留' : 'Retention'}</h3>
          <div className="form-row">
            <div>
              <label>{zh ? '删除早于以下天数的请求' : 'Delete requests older than (days)'}</label>
              <input type="number" min={1} value={pruneDays} onChange={(e) => setPruneDays(Number(e.target.value))} />
            </div>
            <div style={{ display: 'flex', alignItems: 'flex-end' }}>
              <button className="btn" onClick={prune} disabled={busy}>{zh ? '清理旧数据' : 'Prune Old'}</button>
            </div>
          </div>
        </div>
        <div className="card" style={{ borderColor: 'rgba(248,81,73,.4)' }}>
          <h3 className="card-title" style={{ color: 'var(--red)' }}>{zh ? '危险操作区' : 'Danger Zone'}</h3>
          <p className="small dim" style={{ marginBottom: 10 }}>
            {zh ? '清空会移除全部已捕获的请求、响应与用量记录，请先做好备份。' : 'Purge removes every captured request, response and usage record. Back up first.'}
          </p>
          <button className="btn danger" onClick={purge} disabled={busy}>{zh ? '清空全部数据' : 'Purge All Data'}</button>
        </div>
      </div>

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '备份' : 'Backups'}</div>
        {backups.length === 0 ? <Empty>{zh ? '还没有备份。' : 'No backups yet.'}</Empty> : (
          <table>
            <thead><tr><th>{zh ? '创建时间' : 'Created'}</th><th>{zh ? '类型' : 'Kind'}</th><th>{zh ? '大小' : 'Size'}</th><th>{zh ? '路径' : 'Path'}</th><th></th></tr></thead>
            <tbody>
              {backups.map((b) => (
                <tr key={b.id} style={{ cursor: 'default' }}>
                  <td className="dim small nowrap">{fmtTime(b.createdAt)}</td>
                  <td>{b.kind}</td>
                  <td>{fmtBytes(b.sizeBytes)}</td>
                  <td className="mono small dim">{b.path}</td>
                  <td className="nowrap" style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => restore(b)} disabled={busy}>
                      <Term term="restore">{zh ? '从备份恢复' : 'Restore'}</Term>
                    </button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>
    </div>
  );
}

function Stat({ label, value }: { label: string; value: string }) {
  return (
    <div className="stat">
      <div className="stat-label">{label}</div>
      <div className="stat-value" style={{ fontSize: 20 }}>{value}</div>
    </div>
  );
}

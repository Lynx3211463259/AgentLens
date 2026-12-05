import { useEffect, useState } from 'react';
import { api, Settings as SettingsT } from '../api';
import { Badge, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

interface StatusSnap {
  requireAuth: boolean;
  interceptionMode: string;
  pendingInterceptions: number;
  mockEnabled: boolean;
  proxyPort: number;
  activePort: number;
  portFallback: boolean;
  dataDir: string;
  logLevel: number;
  otlpEnabled?: boolean;
  otlpQueued?: number;
  otlpLastError?: string;
  otlpLastExportAt?: string;
}

const MODES = ['auto', 'review_all', 'rules', 'selective', 'block', 'mock'];
const MODE_ZH: Record<string, string> = {
  auto: '自动', review_all: '全部审核', rules: '按规则', selective: '选择性', block: '全部阻断', mock: '全部模拟',
};

export default function Settings() {
  const { lang, setLang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [settings, setSettings] = useState<SettingsT | null>(null);
  const [status, setStatus] = useState<StatusSnap | null>(null);
  const [dirty, setDirty] = useState(false);

  const load = async () => {
    try {
      const [s, st] = await Promise.all([
        api.get<SettingsT>('/api/v1/settings'),
        api.get<StatusSnap>('/api/v1/settings/status'),
      ]);
      setSettings(s);
      setStatus(st);
      setDirty(false);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const patch = (path: string[], value: any) => {
    if (!settings) return;
    const next = JSON.parse(JSON.stringify(settings));
    let obj = next;
    for (let i = 0; i < path.length - 1; i++) obj = obj[path[i]];
    obj[path[path.length - 1]] = value;
    setSettings(next);
    setDirty(true);
  };

  const save = async () => {
    if (!settings) return;
    try {
      const r = await api.put<SettingsT>('/api/v1/settings', settings);
      setSettings(r);
      setDirty(false);
      toast.success(zh ? '设置已保存' : 'Settings saved');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const setMode = async (mode: string) => {
    try {
      await api.post('/api/v1/interceptions/mode', { mode });
      toast.success(zh ? `拦截模式：${MODE_ZH[mode] || mode}` : `Interception mode: ${mode}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const toggleMock = async (on: boolean) => {
    try {
      await api.post('/api/v1/mock/toggle', { enabled: on });
      toast.success(zh ? `模拟已${on ? '开启' : '关闭'}` : `Mock ${on ? 'enabled' : 'disabled'}`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  if (!settings) return <div className="empty"><span className="spin" /> {zh ? '加载中…' : 'Loading…'}</div>;

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '运行时配置。部分改动需要重启后生效。' : 'Runtime configuration. Some changes require a restart.'}</span>
        <div className="spacer" />
        <div className="lang-switch">
          <button className={lang === 'zh' ? 'active' : ''} onClick={() => setLang('zh')}>
            中文
          </button>
          <button className={lang === 'en' ? 'active' : ''} onClick={() => setLang('en')}>
            EN
          </button>
        </div>
        <button className="btn" onClick={load}>{zh ? '重新加载' : 'Reload'}</button>
        <button className="btn primary" onClick={save} disabled={!dirty}>{dirty ? (zh ? '保存更改' : 'Save Changes') : (zh ? '已保存' : 'Saved')}</button>
      </div>

      {status && (
        <div className="card" style={{ marginBottom: 16 }}>
          <h3 className="card-title">{zh ? '运行时状态' : 'Runtime Status'}</h3>
          <dl className="kv">
            <dt><Term term="port">{zh ? '代理端口' : 'Proxy port'}</Term></dt>
            <dd className="mono">
              {status.activePort}
              {status.portFallback && (
                <>
                  {' '}
                  <Badge kind="orange">{zh ? '临时回退' : 'fallback'}</Badge>
                </>
              )}
              {status.portFallback && (
                <div className="faint small" style={{ marginTop: 4, fontWeight: 'normal' }}>
                  {zh
                    ? `配置端口 ${status.proxyPort} 已被占用，本次临时使用 ${status.activePort}。配置端口保持不变，下次启动会再次尝试 ${status.proxyPort}。`
                    : `Configured port ${status.proxyPort} was in use; using ${status.activePort} for this session. The configured port is kept and will be retried next launch.`}
                </div>
              )}
            </dd>
            <dt><Term term="interception">{zh ? '拦截模式' : 'Interception mode'}</Term></dt>
            <dd>
              <div className="seg">
                {MODES.map((m) => (
                  <button key={m} className={`seg-btn${status.interceptionMode === m ? ' active' : ''}`} onClick={() => setMode(m)}>{zh ? MODE_ZH[m] || m : m}</button>
                ))}
              </div>
            </dd>
            <dt>{zh ? '待审核' : 'Pending'}</dt><dd>{status.pendingInterceptions}</dd>
            <dt><Term term="mock">{zh ? '模拟' : 'Mock'}</Term></dt>
            <dd>
              <label className="toggle" style={{ verticalAlign: 'middle' }}>
                <input type="checkbox" checked={status.mockEnabled} onChange={(e) => toggleMock(e.target.checked)} />
                <span className="slider" />
              </label>{' '}
              <Badge kind={status.mockEnabled ? 'purple' : 'gray'}>{status.mockEnabled ? (zh ? '开' : 'on') : (zh ? '关' : 'off')}</Badge>
            </dd>
            <dt>{zh ? '需要鉴权' : 'Auth required'}</dt><dd>{status.requireAuth ? (zh ? '是' : 'yes') : (zh ? '否' : 'no')}</dd>
            <dt>{zh ? '数据目录' : 'Data dir'}</dt><dd className="mono small">{status.dataDir}</dd>
            <dt><Term term="otlp">OTLP</Term></dt>
            <dd>
              <Badge kind={status.otlpEnabled ? 'green' : 'gray'}>{status.otlpEnabled ? (zh ? '已启用' : 'enabled') : (zh ? '未启用' : 'disabled')}</Badge>{' '}
              <span className="dim small">{zh ? '待发送' : 'queued'} {status.otlpQueued ?? 0}</span>
              {status.otlpLastExportAt && <div className="faint small mono">{status.otlpLastExportAt}</div>}
              {status.otlpLastError && <div className="faint small">{status.otlpLastError}</div>}
            </dd>
          </dl>
        </div>
      )}

      <div className="split" style={{ marginBottom: 16 }}>
        <div className="card">
          <h3 className="card-title"><Term term="proxy">{zh ? '代理' : 'Proxy'}</Term></h3>
          <div className="form-row">
            <div>
              <label>{zh ? '主机' : 'Host'}</label>
              <input value={settings.proxy.host} onChange={(e) => patch(['proxy', 'host'], e.target.value)} />
            </div>
            <div>
              <label><Term term="port">{zh ? '端口' : 'Port'}</Term></label>
              <input type="number" min={1} max={65535} value={settings.proxy.port} onChange={(e) => patch(['proxy', 'port'], Number(e.target.value))} />
            </div>
          </div>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 8 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={settings.proxy.autoStart} onChange={(e) => patch(['proxy', 'autoStart'], e.target.checked)} />
            {zh ? '启动时自动开启代理' : 'Auto-start proxy on launch'}
          </label>
          <p className="faint small" style={{ marginTop: 8 }}>
            {zh
              ? '端口更改在重启后生效。若该端口已被占用，程序本次会自动改用系统分配的临时空闲端口，并在下次启动时仍按此处设置的端口尝试。'
              : 'Port changes take effect after restart. If the port is in use, the app temporarily uses an OS-assigned free port this session and still retries the configured port next launch.'}
          </p>
        </div>

        <div className="card">
          <h3 className="card-title"><Term term="capture">{zh ? '捕获与安全' : 'Capture & Security'}</Term></h3>
          <div className="form-row">
            <div>
              <label>{zh ? '捕获模式' : 'Capture mode'}</label>
              <Select value={settings.capture.mode} onChange={(e) => patch(['capture', 'mode'], e.target.value)}>
                <option value="all">{zh ? '全部' : 'all'}</option>
                <option value="metadata">{zh ? '仅元数据' : 'metadata only'}</option>
                <option value="off">{zh ? '关闭' : 'off'}</option>
              </Select>
            </div>
            <div>
              <label>{zh ? '请求体最大字节数' : 'Max body bytes'}</label>
              <input type="number" value={settings.capture.maxBodyBytes} onChange={(e) => patch(['capture', 'maxBodyBytes'], Number(e.target.value))} />
            </div>
          </div>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 10 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={settings.security.requireAuth} onChange={(e) => patch(['security', 'requireAuth'], e.target.checked)} />
            {zh ? '管理接口需要鉴权' : 'Require management auth'}
          </label>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={settings.security.maskSensitive} onChange={(e) => patch(['security', 'maskSensitive'], e.target.checked)} />
            {zh ? '日志中屏蔽敏感信息' : 'Mask sensitive values in logs'}
          </label>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={settings.security.allowRemote} onChange={(e) => patch(['security', 'allowRemote'], e.target.checked)} />
            {zh ? '允许远程连接' : 'Allow remote connections'}
          </label>
        </div>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="fileLocation">{zh ? '文件位置' : 'File Locations'}</Term></h3>
        <div className="form-row">
          <div>
            <label><Term term="logDir">{zh ? '日志保存目录' : 'Log directory'}</Term></label>
            <input
              className="mono"
              value={settings.paths?.logDir ?? ''}
              onChange={(e) => patch(['paths', 'logDir'], e.target.value)}
              placeholder={status?.dataDir ? `${status.dataDir}\\logs` : 'C:\\path\\to\\logs'}
            />
          </div>
          <div>
            <label><Term term="backupDir">{zh ? '备份保存目录' : 'Backup directory'}</Term></label>
            <input
              className="mono"
              value={settings.paths?.backupDir ?? ''}
              onChange={(e) => patch(['paths', 'backupDir'], e.target.value)}
              placeholder={status?.dataDir ? `${status.dataDir}\\backups` : 'C:\\path\\to\\backups'}
            />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh
            ? '留空则使用数据目录下的默认子目录（logs / backups）。日志目录保存后立即切换；备份目录在下一次创建备份时生效。'
            : 'Leave blank to use the default subfolders (logs / backups) under the data directory. The log directory switches immediately after saving; the backup directory applies on the next backup.'}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="export">{zh ? '导出' : 'Export'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.export?.enabled ?? true}
                     onChange={(e) => patch(['export', 'enabled'], e.target.checked)} />
              {zh ? '启用导出' : 'Enable exports'}
            </label>
          </div>
          <div>
            <label>{zh ? '单次最大请求数' : 'Max requests per export'}</label>
            <input type="number" min={1} max={5000}
                   value={settings.export?.maxRequests ?? 5000}
                   onChange={(e) => patch(['export', 'maxRequests'], Number(e.target.value))} />
          </div>
          <div>
            <label>{zh ? '默认格式' : 'Default format'}</label>
            <Select value={settings.export?.defaultFormat ?? 'jsonl'}
                    onChange={(e) => patch(['export', 'defaultFormat'], e.target.value)}>
              <option value="jsonl"><Term term="jsonl">JSONL</Term></option>
              <option value="har"><Term term="har">HAR 1.2</Term></option>
            </Select>
          </div>
        </div>
        <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
          <input type="checkbox" style={{ width: 'auto' }}
                 checked={settings.export?.masking ?? true}
                 onChange={(e) => patch(['export', 'masking'], e.target.checked)} />
          {zh ? <Term term="masking">默认在导出时脱敏</Term> : <Term term="masking">Mask by default on export</Term>}
        </label>
        <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
          <input type="checkbox" style={{ width: 'auto' }}
                 checked={settings.export?.includeResponse ?? true}
                 onChange={(e) => patch(['export', 'includeResponse'], e.target.checked)} />
          {zh ? '默认包含响应' : 'Include responses by default'}
        </label>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="health">{zh ? '健康监控与自动切换' : 'Health & Failover'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.health?.enabled ?? true}
                     onChange={(e) => patch(['health', 'enabled'], e.target.checked)} />
              {zh ? '启用周期探测' : 'Enable periodic probes'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.health?.failoverEnabled ?? true}
                     onChange={(e) => patch(['health', 'failoverEnabled'], e.target.checked)} />
              {zh ? '启用自动切换' : 'Enable automatic failover'}
            </label>
          </div>
        </div>
        <div className="form-row">
          <div>
            <label>{zh ? '检查间隔（秒）' : 'Check interval (seconds)'}</label>
            <input type="number" min={10} value={settings.health?.checkIntervalSeconds ?? 60}
                   onChange={(e) => patch(['health', 'checkIntervalSeconds'], Math.max(10, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '失败阈值' : 'Failure threshold'}</label>
            <input type="number" min={1} value={settings.health?.failureThreshold ?? 3}
                   onChange={(e) => patch(['health', 'failureThreshold'], Math.max(1, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '冷却时间（秒）' : 'Cooldown (seconds)'}</label>
            <input type="number" min={1} value={settings.health?.cooldownSeconds ?? 300}
                   onChange={(e) => patch(['health', 'cooldownSeconds'], Math.max(1, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '每次最多探测' : 'Max probes per tick'}</label>
            <input type="number" min={1} value={settings.health?.maxProbesPerTick ?? 50}
                   onChange={(e) => patch(['health', 'maxProbesPerTick'], Math.max(1, Number(e.target.value)))} />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? '状态与切换记录可在「健康监控」页面查看。' : 'See Health page for provider status and failover log.'}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="budget">{zh ? '预算告警' : 'Budget Alerts'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.budget?.enabled ?? true}
                     onChange={(e) => patch(['budget', 'enabled'], e.target.checked)} />
              {zh ? '启用预算评估' : 'Enable budget evaluation'}
            </label>
          </div>
          <div>
            <label>{zh ? '检查间隔（秒）' : 'Check interval (seconds)'}</label>
            <input type="number" min={5} value={settings.budget?.checkIntervalSeconds ?? 30}
                   onChange={(e) => patch(['budget', 'checkIntervalSeconds'], Math.max(5, Number(e.target.value)))} />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? '规则通过「预算告警」页面管理；告警通过通知中心去重推送。' : 'Rules are managed on the Budgets page; alerts are deduped via the notification centre.'}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="schedule">{zh ? '定时任务' : 'Schedules'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.scheduler?.enabled ?? true}
                     onChange={(e) => patch(['scheduler', 'enabled'], e.target.checked)} />
              {zh ? '启用后台调度' : 'Enable background scheduling'}
            </label>
          </div>
          <div>
            <label>{zh ? '检查间隔（秒）' : 'Check interval (seconds)'}</label>
            <input type="number" min={5} value={settings.scheduler?.tickSeconds ?? 30}
                   onChange={(e) => patch(['scheduler', 'tickSeconds'], Math.max(5, Number(e.target.value)))} />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? '检查间隔影响所有周期任务；改动在下一次启动后生效。任务可在「定时任务」页面管理。' : 'Tick interval affects all periodic jobs; changes take effect after restart. Manage jobs on the Schedules page.'}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="masking">{zh ? '脱敏' : 'Masking'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.masking?.enabled ?? true}
                     onChange={(e) => patch(['masking', 'enabled'], e.target.checked)} />
              {zh ? '启用自定义脱敏规则' : 'Enable custom masking rules'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.masking?.display ?? true}
                     onChange={(e) => patch(['masking', 'display'], e.target.checked)} />
              {zh ? '展示时脱敏' : 'Mask on display'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.masking?.log ?? true}
                     onChange={(e) => patch(['masking', 'log'], e.target.checked)} />
              {zh ? '日志脱敏' : 'Mask in logs'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.masking?.export ?? true}
                     onChange={(e) => patch(['masking', 'export'], e.target.checked)} />
              {zh ? '导出脱敏' : 'Mask on export'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.masking?.storage ?? true}
                     onChange={(e) => patch(['masking', 'storage'], e.target.checked)} />
              {zh ? '存储时脱敏' : 'Mask on storage'}
            </label>
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? '规则通过「脱敏规则」页面管理；仅对新写入/展示/导出/日志生效，不改写历史数据。' : 'Manage rules on the Masking Rules page. Rules are forward-only and never rewrite historical rows.'}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="session">{zh ? '会话视图' : 'Sessions'}</Term></h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.sessions?.enabled ?? true}
                     onChange={(e) => patch(['sessions', 'enabled'], e.target.checked)} />
              {zh ? '启用会话捕获' : 'Enable session capture'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.sessions?.autoCreate ?? true}
                     onChange={(e) => patch(['sessions', 'autoCreate'], e.target.checked)} />
              {zh ? '自动创建缺失会话' : 'Create missing sessions automatically'}
            </label>
          </div>
          <div>
            <label>{zh ? '会话 ID 请求头' : 'Session ID header'}</label>
            <input value={settings.sessions?.header ?? 'X-Session-Id'}
                   onChange={(e) => patch(['sessions', 'header'], e.target.value)} />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? <><Term term="group">归组规则</Term>在「会话视图」页面管理；请求缺少会话头时会自动生成会话 ID。</> : <><Term term="group">Grouping rules</Term> live on the Sessions page. A session ID is generated when the header is absent.</>}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="mcp">MCP</Term> {zh ? '捕获' : 'Capture'}</h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.mcp?.enabled ?? true}
                     onChange={(e) => patch(['mcp', 'enabled'], e.target.checked)} />
              {zh ? '启用 MCP JSON-RPC 捕获' : 'Enable MCP JSON-RPC capture'}
            </label>
          </div>
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.mcp?.captureJsonRpc ?? true}
                     onChange={(e) => patch(['mcp', 'captureJsonRpc'], e.target.checked)} />
              {zh ? '捕获 JSON-RPC 2.0' : 'Capture JSON-RPC 2.0'}
            </label>
          </div>
          <div>
            <label>{zh ? '路由前缀' : 'Route prefix'}</label>
            <input value={settings.mcp?.routePrefix ?? '/mcp'}
                   onChange={(e) => patch(['mcp', 'routePrefix'], e.target.value)} />
          </div>
        </div>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? <>仅代理 <Term term="sse">HTTP/SSE</Term> 上的 JSON-RPC；记录可在「请求记录」按 protocol=mcp 查看，并复用<Term term="interception">拦截</Term>、<Term term="mock">Mock</Term>、<Term term="replay">回放</Term>与检索。</> : <>Only proxy JSON-RPC over <Term term="sse">HTTP/SSE</Term>. View records in Requests with protocol=mcp; <Term term="interception">interception</Term>, <Term term="mock">mock</Term>, <Term term="replay">replay</Term> and search are reused.</>}
        </p>
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title"><Term term="otlp">OTLP</Term> {zh ? '导出' : 'Export'}</h3>
        <div className="form-row">
          <div>
            <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
              <input type="checkbox" style={{ width: 'auto' }}
                     checked={settings.otlp?.enabled ?? false}
                     onChange={(e) => patch(['otlp', 'enabled'], e.target.checked)} />
              {zh ? '启用 OTLP/HTTP JSON 导出' : 'Enable OTLP/HTTP JSON export'}
            </label>
          </div>
          <div>
            <label>{zh ? '端点' : 'Endpoint'}</label>
            <input value={settings.otlp?.endpoint ?? ''}
                   onChange={(e) => patch(['otlp', 'endpoint'], e.target.value)}
                   placeholder="http://collector:4318/v1/traces" />
          </div>
          <div>
            <label>{zh ? '服务名' : 'Service name'}</label>
            <input value={settings.otlp?.serviceName ?? 'agentlens'}
                   onChange={(e) => patch(['otlp', 'serviceName'], e.target.value)} />
          </div>
        </div>
        <div className="form-row">
          <div>
            <label>{zh ? '批量大小' : 'Batch size'}</label>
            <input type="number" min={1} max={500} value={settings.otlp?.batchSize ?? 50}
                   onChange={(e) => patch(['otlp', 'batchSize'], Math.max(1, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '刷新间隔（秒）' : 'Flush interval (seconds)'}</label>
            <input type="number" min={1} value={settings.otlp?.flushIntervalSeconds ?? 5}
                   onChange={(e) => patch(['otlp', 'flushIntervalSeconds'], Math.max(1, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '超时（毫秒）' : 'Timeout (ms)'}</label>
            <input type="number" min={1000} value={settings.otlp?.timeoutMs ?? 10000}
                   onChange={(e) => patch(['otlp', 'timeoutMs'], Math.max(1000, Number(e.target.value)))} />
          </div>
          <div>
            <label>{zh ? '最大重试' : 'Max retries'}</label>
            <input type="number" min={0} value={settings.otlp?.maxRetries ?? 5}
                   onChange={(e) => patch(['otlp', 'maxRetries'], Math.max(0, Number(e.target.value)))} />
          </div>
        </div>
        <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
          <input type="checkbox" style={{ width: 'auto' }}
                 checked={settings.otlp?.maskSensitive ?? true}
                 onChange={(e) => patch(['otlp', 'maskSensitive'], e.target.checked)} />
          {zh ? <Term term="masking">导出前脱敏</Term> : <Term term="masking">Mask sensitive values before export</Term>}
        </label>
        <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
          <input type="checkbox" style={{ width: 'auto' }}
                 checked={settings.otlp?.exportMocks ?? false}
                 onChange={(e) => patch(['otlp', 'exportMocks'], e.target.checked)} />
          {zh ? '导出模拟请求' : 'Export mocked requests'}
        </label>
        <label style={{ display: 'flex', alignItems: 'center', gap: 8, marginTop: 6 }}>
          <input type="checkbox" style={{ width: 'auto' }}
                 checked={settings.otlp?.exportReplays ?? false}
                 onChange={(e) => patch(['otlp', 'exportReplays'], e.target.checked)} />
          {zh ? '导出回放请求' : 'Export replayed requests'}
        </label>
        <p className="faint small" style={{ marginBottom: 0 }}>
          {zh ? 'OTLP/HTTP JSON 导出在后台线程执行；失败按指数退避重试。端点鉴权头应通过配置文件中的 otlp.headers 设置。' : 'OTLP/HTTP JSON export runs on a background thread with exponential backoff. Endpoint auth headers belong in otlp.headers in the config file.'}
        </p>
      </div>

      <div className="split">
        <div className="card">
          <h3 className="card-title"><Term term="interception">{zh ? '拦截' : 'Interception'}</Term></h3>
          <div className="form-row">
            <div>
              <label>{zh ? '默认模式' : 'Default mode'}</label>
              <Select value={settings.interception.mode} onChange={(e) => patch(['interception', 'mode'], e.target.value)}>
                {MODES.map((m) => <option key={m} value={m}>{zh ? MODE_ZH[m] || m : m}</option>)}
              </Select>
            </div>
            <div>
              <label>{zh ? '超时（秒）' : 'Timeout (seconds)'}</label>
              <input type="number" value={settings.interception.timeoutSeconds} onChange={(e) => patch(['interception', 'timeoutSeconds'], Number(e.target.value))} />
            </div>
          </div>
          <div className="form-group" style={{ marginTop: 8 }}>
            <label>{zh ? '超时后处理' : 'On timeout'}</label>
            <Select value={settings.interception.timeoutPolicy} onChange={(e) => patch(['interception', 'timeoutPolicy'], e.target.value)}>
              <option value="release">{zh ? '放行' : 'release'}</option>
              <option value="block">{zh ? '阻断' : 'block'}</option>
            </Select>
          </div>
        </div>

        <div className="card">
          <h3 className="card-title">{zh ? '日志' : 'Logging'}</h3>
          <div className="form-row">
            <div>
              <label>{zh ? '级别' : 'Level'}</label>
              <Select value={settings.logging.level} onChange={(e) => patch(['logging', 'level'], e.target.value)}>
                <option value="trace">trace</option>
                <option value="debug">debug</option>
                <option value="info">info</option>
                <option value="warn">warn</option>
                <option value="error">error</option>
              </Select>
            </div>
            <div>
              <label>{zh ? '单文件最大字节数' : 'Max file bytes'}</label>
              <input type="number" value={settings.logging.maxBytes} onChange={(e) => patch(['logging', 'maxBytes'], Number(e.target.value))} />
            </div>
          </div>
          <div className="form-group" style={{ marginTop: 8 }}>
            <label>{zh ? '最大文件数' : 'Max files'}</label>
            <input type="number" value={settings.logging.maxFiles} onChange={(e) => patch(['logging', 'maxFiles'], Number(e.target.value))} />
          </div>
        </div>
      </div>
    </div>
  );
}

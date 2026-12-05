import { useEffect, useState } from 'react';
import { api } from '../api';
import { Modal, Empty, Badge, fmtTime, tryPretty, Select } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

interface SessionItem {
  id: string;
  projectId: string;
  agentSource: string;
  title: string;
  startedAt: string;
  endedAt: string;
  status: string;
  requestCount: number;
  taskCount: number;
}

interface SessionRule {
  id: string;
  kind: string;
  config: any;
  priority: number;
  enabled: boolean;
}

const KINDS = ['sessionId', 'agent', 'time_window', 'field'];
const KIND_ZH: Record<string, string> = {
  sessionId: '会话 ID', agent: 'Agent', time_window: '时间窗口', field: '字段',
};

const blankRule = (): SessionRule => ({
  id: '', kind: 'sessionId', config: { value: '' }, priority: 100, enabled: true,
});

export default function Sessions() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [items, setItems] = useState<SessionItem[]>([]);
  const [total, setTotal] = useState(0);
  const [filters, setFilters] = useState({ sessionId: '', projectId: '', agentSource: '', status: '', from: '', to: '' });
  const [detail, setDetail] = useState<any>(null);
  const [timeline, setTimeline] = useState<any[]>([]);
  const [rules, setRules] = useState<SessionRule[]>([]);
  const [editingRule, setEditingRule] = useState<SessionRule | null>(null);

  const load = async () => {
    try {
      const qs = new URLSearchParams();
      Object.entries(filters).forEach(([k, v]) => { if (v) qs.set(k, v); });
      qs.set('limit', '100');
      const r = await api.get<{ items: SessionItem[]; total: number }>(`/api/v1/sessions?${qs}`);
      setItems(r.items || []);
      setTotal(r.total || 0);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  const loadRules = async () => {
    try { setRules(await api.get<SessionRule[]>('/api/v1/sessions/rules')); }
    catch (e: any) { toast.error(e.message); }
  };
  useEffect(() => { load(); loadRules(); }, []);

  const openDetail = async (id: string) => {
    try {
      const [s, t] = await Promise.all([
        api.get<any>(`/api/v1/sessions/${encodeURIComponent(id)}`),
        api.get<any[]>(`/api/v1/sessions/${encodeURIComponent(id)}/timeline?limit=200`),
      ]);
      setDetail(s);
      setTimeline(t || []);
    } catch (e: any) { toast.error(e.message); }
  };

  const close = async (id: string) => {
    try {
      await api.post(`/api/v1/sessions/${encodeURIComponent(id)}/close`);
      toast.success(zh ? '会话已关闭' : 'Session closed');
      setDetail(null);
      load();
    } catch (e: any) { toast.error(e.message); }
  };

  const regroup = async () => {
    try {
      const r = await api.post<{ changed: number }>('/api/v1/sessions/regroup', { projectId: filters.projectId });
      toast.success(zh ? `已重新归组 ${r.changed} 条请求` : `Regrouped ${r.changed} requests`);
      load();
    } catch (e: any) { toast.error(e.message); }
  };

  const saveRule = async () => {
    if (!editingRule) return;
    try {
      if (editingRule.id) await api.put(`/api/v1/sessions/rules/${editingRule.id}`, editingRule);
      else await api.post('/api/v1/sessions/rules', editingRule);
      setEditingRule(null);
      loadRules();
      toast.success(zh ? '规则已保存' : 'Rule saved');
    } catch (e: any) { toast.error(e.message); }
  };

  const delRule = async (r: SessionRule) => {
    try {
      await api.del(`/api/v1/sessions/rules/${r.id}`);
      loadRules();
    } catch (e: any) { toast.error(e.message); }
  };

  return (
    <div>
      <div className="toolbar card" style={{ display: 'flex', gap: 8, flexWrap: 'wrap' }}>
        <input placeholder={zh ? '会话 ID' : 'Session ID'} value={filters.sessionId}
               onChange={(e) => setFilters({ ...filters, sessionId: e.target.value })} />
        <input placeholder={zh ? '项目' : 'Project'} value={filters.projectId}
               onChange={(e) => setFilters({ ...filters, projectId: e.target.value })} />
        <input placeholder={zh ? 'Agent' : 'Agent'} value={filters.agentSource}
               onChange={(e) => setFilters({ ...filters, agentSource: e.target.value })} />
        <Select value={filters.status} onChange={(e) => setFilters({ ...filters, status: e.target.value })}>
          <option value="">{zh ? '全部状态' : 'All statuses'}</option>
          <option value="active">{zh ? '进行中' : 'Active'}</option>
          <option value="closed">{zh ? '已关闭' : 'Closed'}</option>
        </Select>
        <button className="btn primary" onClick={load}>{zh ? '筛选' : 'Filter'}</button>
        <div className="spacer" />
        <button className="btn" onClick={regroup}>{zh ? '按规则重新归组' : 'Regroup by rules'}</button>
      </div>

      <div className="card" style={{ padding: 0 }}>
        <table>
          <thead>
            <tr>
              <th>{zh ? '会话' : 'Session'}</th>
              <th>{zh ? 'Agent' : 'Agent'}</th>
              <th>{zh ? '开始时间' : 'Started'}</th>
              <th>{zh ? '请求' : 'Requests'}</th>
              <th>{zh ? '任务' : 'Tasks'}</th>
              <th>{zh ? '状态' : 'Status'}</th>
            </tr>
          </thead>
          <tbody>
            {items.map((s) => (
              <tr key={s.id} style={{ cursor: 'pointer' }} onClick={() => openDetail(s.id)}>
                <td><strong className="mono small">{s.id}</strong><div className="faint small">{s.title}</div></td>
                <td className="small">{s.agentSource || '—'}</td>
                <td className="small">{fmtTime(s.startedAt)}</td>
                <td>{s.requestCount}</td>
                <td>{s.taskCount}</td>
                <td><Badge kind={s.status === 'closed' ? 'gray' : 'green'}>{s.status === 'closed' ? (zh ? '已关闭' : 'closed') : (zh ? '进行中' : 'active')}</Badge></td>
              </tr>
            ))}
          </tbody>
        </table>
        {items.length === 0 && <Empty>{zh ? '没有匹配的会话。' : 'No sessions matched.'}</Empty>}
      </div>
      <div className="dim small" style={{ marginTop: 8 }}>{zh ? `共 ${total} 个会话` : `${total} sessions total`}</div>

      <div className="card" style={{ marginTop: 16 }}>
        <div className="toolbar" style={{ padding: 0 }}>
          <h3 className="card-title" style={{ margin: 0 }}>{zh ? '会话归组规则' : 'Session Grouping Rules'}</h3>
          <div className="spacer" />
          <button className="btn primary sm" onClick={() => setEditingRule(blankRule())}>+ {zh ? '新增规则' : 'Add Rule'}</button>
        </div>
        {rules.length === 0 ? <Empty>{zh ? '尚无规则，使用请求头中的会话 ID。' : 'No rules; use X-Session-Id from requests.'}</Empty> : (
          <table>
            <thead><tr><th>{zh ? '类型' : 'Kind'}</th><th>{zh ? '配置' : 'Config'}</th><th>{zh ? '优先级' : 'Priority'}</th><th>{zh ? '启用' : 'Enabled'}</th><th></th></tr></thead>
            <tbody>
              {rules.map((r) => (
                <tr key={r.id}>
                  <td>{zh ? KIND_ZH[r.kind] || r.kind : r.kind}</td>
                  <td className="mono small">{JSON.stringify(r.config)}</td>
                  <td>{r.priority}</td>
                  <td>{r.enabled ? <Badge kind="green">on</Badge> : <Badge kind="gray">off</Badge>}</td>
                  <td style={{ textAlign: 'right' }}>
                    <button className="btn sm" onClick={() => setEditingRule(JSON.parse(JSON.stringify(r)))}>{zh ? '编辑' : 'Edit'}</button>{' '}
                    <button className="btn sm danger" onClick={() => delRule(r)}>{zh ? '删除' : 'Del'}</button>
                  </td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>

      {detail && (
        <Modal title={detail.id} onClose={() => setDetail(null)}
               actions={<button className="btn danger" onClick={() => close(detail.id)}>{zh ? '关闭会话' : 'Close session'}</button>}>
          <dl className="kv">
            <dt>{zh ? 'Agent' : 'Agent'}</dt><dd>{detail.agentSource || '—'}</dd>
            <dt>{zh ? '请求' : 'Requests'}</dt><dd>{detail.stats?.requests ?? detail.requestCount}</dd>
            <dt>{zh ? '开始' : 'Started'}</dt><dd>{fmtTime(detail.startedAt)}</dd>
            <dt>{zh ? '结束' : 'Ended'}</dt><dd>{fmtTime(detail.endedAt)}</dd>
          </dl>
          <h4>{zh ? '任务' : 'Tasks'}</h4>
          {(detail.tasks || []).length === 0 ? <Empty>{zh ? '无任务' : 'No tasks'}</Empty> : (
            <table><thead><tr><th>{zh ? '标题' : 'Title'}</th><th>{zh ? '状态' : 'Status'}</th></tr></thead>
              <tbody>{(detail.tasks || []).map((t: any) => <tr key={t.id}><td>{t.title}</td><td>{t.status}</td></tr>)}</tbody></table>
          )}
          <h4>{zh ? '时间线' : 'Timeline'}</h4>
          <div className="pre" style={{ maxHeight: 280 }}>
            {timeline.map((ev) => (
              <div key={`${ev.kind}-${ev.id}`}>
                <span className="faint small">{fmtTime(ev.at)}</span> <Badge kind={ev.kind === 'tool' ? 'purple' : 'blue'}>{ev.kind}</Badge> {ev.title}
                {ev.detail && <div className="faint small mono">{tryPretty(ev.detail).slice(0, 400)}</div>}
              </div>
            ))}
            {timeline.length === 0 && (zh ? '无事件' : 'No events')}
          </div>
        </Modal>
      )}

      {editingRule && (
        <Modal title={editingRule.id ? (zh ? '编辑规则' : 'Edit Rule') : (zh ? '新增规则' : 'Add Rule')}
               onClose={() => setEditingRule(null)}
               actions={<button className="btn primary" onClick={saveRule}>{zh ? '保存' : 'Save'}</button>}>
          <div className="form-group">
            <label>{zh ? '类型' : 'Kind'}</label>
            <Select value={editingRule.kind} onChange={(e) => setEditingRule({ ...editingRule, kind: e.target.value })}>
              {KINDS.map((k) => <option key={k} value={k}>{zh ? KIND_ZH[k] : k}</option>)}
            </Select>
          </div>
          {(editingRule.kind === 'sessionId' || editingRule.kind === 'agent' || editingRule.kind === 'field') && (
            <div className="form-row">
              <div>
                <label>{zh ? '匹配值' : 'Contains'}</label>
                <input value={editingRule.config?.value || ''}
                       onChange={(e) => setEditingRule({ ...editingRule, config: { ...editingRule.config, value: e.target.value } })} />
              </div>
              {editingRule.kind === 'field' && (
                <div>
                  <label>{zh ? '字段' : 'Field'}</label>
                  <Select value={editingRule.config?.field || 'path'}
                          onChange={(e) => setEditingRule({ ...editingRule, config: { ...editingRule.config, field: e.target.value } })}>
                    {['path', 'model', 'providerId', 'taskId', 'agentSource', 'traceId'].map((f) => <option key={f} value={f}>{f}</option>)}
                  </Select>
                </div>
              )}
            </div>
          )}
          <div className="form-group">
            <label>{zh ? '优先级' : 'Priority'}</label>
            <input type="number" value={editingRule.priority}
                   onChange={(e) => setEditingRule({ ...editingRule, priority: Number(e.target.value) })} />
          </div>
          <label style={{ display: 'flex', alignItems: 'center', gap: 8 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={editingRule.enabled}
                   onChange={(e) => setEditingRule({ ...editingRule, enabled: e.target.checked })} />
            {zh ? '启用' : 'Enabled'}
          </label>
        </Modal>
      )}
    </div>
  );
}

import { useCallback, useEffect, useState } from 'react';
import { api, BudgetRule } from '../api';
import { Badge, Empty, fmtTime, Select } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

interface FormState {
  name: string;
  projectId: string;
  scope: string;
  scopeId: string;
  metric: string;
  threshold: string;
  period: string;
  cooldownSeconds: string;
  enabled: boolean;
}

const emptyForm = (): FormState => ({
  name: '', projectId: '', scope: 'global', scopeId: '', metric: 'cost',
  threshold: '10', period: '1h', cooldownSeconds: '3600', enabled: true,
});

export default function Budgets() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [rules, setRules] = useState<BudgetRule[]>([]);
  const [alerts, setAlerts] = useState<any[]>([]);
  const [form, setForm] = useState<FormState>(emptyForm);
  const [editing, setEditing] = useState<string | null>(null);

  const load = useCallback(async () => {
    try {
      const [r, s] = await Promise.all([
        api.get<BudgetRule[]>('/api/v1/budgets'),
        api.get<{ alerts: any[] }>('/api/v1/budgets/status'),
      ]);
      setRules(r || []);
      setAlerts(s.alerts || []);
    } catch (e: any) {
      toast.error(e.message);
    }
  }, [toast]);
  useEffect(() => { load(); }, [load]);

  const set = (patch: Partial<FormState>) => setForm((old) => ({ ...old, ...patch }));

  const submit = async () => {
    const threshold = Number(form.threshold);
    if (!isFinite(threshold) || threshold <= 0) {
      toast.error(zh ? '阈值必须为正数' : 'Threshold must be positive');
      return;
    }
    const payload = {
      name: form.name.trim() || (zh ? '未命名预算' : 'Untitled budget'),
      projectId: form.projectId,
      scope: form.scope,
      scopeId: form.scopeId,
      metric: form.metric,
      threshold,
      period: form.period,
      cooldownSeconds: Number(form.cooldownSeconds) || 3600,
      enabled: form.enabled,
    };
    try {
      if (editing) await api.put(`/api/v1/budgets/${editing}`, payload);
      else await api.post('/api/v1/budgets', payload);
      toast.success(zh ? '预算规则已保存' : 'Budget rule saved');
      setForm(emptyForm());
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const edit = (r: BudgetRule) => {
    setEditing(r.id);
    setForm({
      name: r.name, projectId: r.projectId, scope: r.scope, scopeId: r.scopeId,
      metric: r.metric, threshold: String(r.threshold), period: r.period,
      cooldownSeconds: String(r.cooldownSeconds), enabled: r.enabled,
    });
  };

  const remove = async (id: string) => {
    try {
      await api.del(`/api/v1/budgets/${id}`);
      toast.success(zh ? '规则已删除' : 'Rule deleted');
      if (editing === id) { setEditing(null); setForm(emptyForm()); }
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const evaluate = async () => {
    try {
      await api.post('/api/v1/budgets/evaluate');
      toast.success(zh ? '已触发评估' : 'Evaluation triggered');
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{editing ? (zh ? '编辑规则' : 'Edit Rule') : (zh ? '新建预算规则' : 'New Budget Rule')}</h3>
        <div className="form-row">
          <div><label>{zh ? '名称' : 'Name'}</label><input value={form.name} onChange={(e) => set({ name: e.target.value })} /></div>
          <div><label>{zh ? '项目 ID' : 'Project ID'}</label><input value={form.projectId} onChange={(e) => set({ projectId: e.target.value })} /></div>
          <div>
            <label>{zh ? '范围' : 'Scope'}</label>
            <Select value={form.scope} onChange={(e) => set({ scope: e.target.value })}>
              <option value="global">{zh ? '全局' : 'Global'}</option>
              <option value="model">{zh ? '模型' : 'Model'}</option>
              <option value="provider">{zh ? '服务商' : 'Provider'}</option>
              <option value="project">{zh ? '项目' : 'Project'}</option>
            </Select>
          </div>
          <div><label>{zh ? '范围 ID' : 'Scope ID'}</label><input value={form.scopeId} onChange={(e) => set({ scopeId: e.target.value })} /></div>
        </div>
        <div className="form-row">
          <div>
            <label>{zh ? '指标' : 'Metric'}</label>
            <Select value={form.metric} onChange={(e) => set({ metric: e.target.value })}>
              <option value="cost">{zh ? '成本' : 'Cost'}</option>
              <option value="tokens">{zh ? '词元数' : 'Tokens'}</option>
              <option value="requests">{zh ? '请求数' : 'Requests'}</option>
              <option value="latency">{zh ? '平均延迟 (ms)' : 'Avg latency (ms)'}</option>
            </Select>
          </div>
          <div><label>{zh ? '阈值' : 'Threshold'}</label><input value={form.threshold} onChange={(e) => set({ threshold: e.target.value })} /></div>
          <div><label>{zh ? '周期' : 'Period'}</label><input value={form.period} onChange={(e) => set({ period: e.target.value })} placeholder="1h / 30m / 1d" /></div>
          <div><label>{zh ? '冷却（秒）' : 'Cooldown (s)'}</label><input value={form.cooldownSeconds} onChange={(e) => set({ cooldownSeconds: e.target.value })} /></div>
        </div>
        <div className="toolbar">
          <label style={{ display: 'flex', alignItems: 'center', gap: 6, margin: 0 }}>
            <input type="checkbox" style={{ width: 'auto' }} checked={form.enabled}
                   onChange={(e) => set({ enabled: e.target.checked })} />
            {zh ? '启用' : 'Enabled'}
          </label>
          <div className="spacer" />
          {editing && <button className="btn" onClick={() => { setEditing(null); setForm(emptyForm()); }}>{zh ? '取消' : 'Cancel'}</button>}
          <button className="btn primary" onClick={submit}>{zh ? '保存' : 'Save'}</button>
        </div>
      </div>

      <div className="card" style={{ padding: 0, marginBottom: 16 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>
          {zh ? '规则' : 'Rules'} ({rules.length})
          <button className="btn sm" style={{ marginLeft: 12 }} onClick={load}>{zh ? '刷新' : 'Refresh'}</button>
          <button className="btn sm" style={{ marginLeft: 8 }} onClick={evaluate}>{zh ? '立即评估' : 'Evaluate now'}</button>
        </div>
        {rules.length === 0 ? <Empty>{zh ? '还没有预算规则。' : 'No budget rules yet.'}</Empty> : (
          <div className="scroll-x"><table>
            <thead><tr>
              <th>{zh ? '名称' : 'Name'}</th><th>{zh ? '指标' : 'Metric'}</th>
              <th>{zh ? '阈值' : 'Threshold'}</th><th>{zh ? '周期' : 'Period'}</th>
              <th>{zh ? '范围' : 'Scope'}</th><th>{zh ? '状态' : 'Status'}</th><th />
            </tr></thead>
            <tbody>{rules.map((r) => (
              <tr key={r.id}>
                <td>{r.name}</td>
                <td className="mono small">{r.metric}</td>
                <td>{r.threshold}</td>
                <td className="mono small">{r.period}</td>
                <td className="small">{r.scope}{r.scopeId && ` · ${r.scopeId}`}</td>
                <td><Badge kind={r.enabled ? 'green' : 'gray'}>{r.enabled ? (zh ? '启用' : 'enabled') : (zh ? '禁用' : 'disabled')}</Badge></td>
                <td className="nowrap">
                  <button className="btn sm" onClick={() => edit(r)}>{zh ? '编辑' : 'Edit'}</button>
                  <button className="btn sm" style={{ marginLeft: 6 }} onClick={() => remove(r.id)}>{zh ? '删除' : 'Delete'}</button>
                </td>
              </tr>
            ))}</tbody>
          </table></div>
        )}
      </div>

      <div className="card" style={{ padding: 0 }}>
        <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '告警状态' : 'Alert Status'} ({alerts.length})</div>
        {alerts.length === 0 ? <Empty>{zh ? '暂无告警。' : 'No alerts yet.'}</Empty> : (
          <div className="scroll-x"><table>
            <thead><tr>
              <th>{zh ? '规则' : 'Rule'}</th><th>{zh ? '指标' : 'Metric'}</th>
              <th>{zh ? '触发时间' : 'Fired'}</th><th>{zh ? '静默至' : 'Muted until'}</th>
            </tr></thead>
            <tbody>{alerts.map((a: any) => (
              <tr key={`${a.ruleId}-${a.windowKey}`}>
                <td>{a.name || a.ruleId}</td>
                <td className="mono small">{a.metric}</td>
                <td className="small dim">{fmtTime(a.lastFiredAt)}</td>
                <td className="small dim">{fmtTime(a.mutedUntil)}</td>
              </tr>
            ))}</tbody>
          </table></div>
        )}
      </div>
    </div>
  );
}

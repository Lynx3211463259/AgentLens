import { useEffect, useState } from 'react';
import { api, FailoverEvent, ProviderHealth } from '../api';
import { Badge, Empty } from '../ui';
import { useToast } from '../toast';
import { useLang } from '../i18n';

export default function Health() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [data, setData] = useState<{ enabled: boolean; failoverEnabled: boolean; providers: ProviderHealth[] } | null>(null);
  const [events, setEvents] = useState<FailoverEvent[]>([]);
  const [probing, setProbing] = useState<string | null>(null);

  const load = async () => {
    try {
      const [h, f] = await Promise.all([
        api.get<{ enabled: boolean; failoverEnabled: boolean; providers: ProviderHealth[] }>('/api/v1/providers/health'),
        api.get<FailoverEvent[]>('/api/v1/failover/log'),
      ]);
      setData(h);
      setEvents(f);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const probe = async (id: string) => {
    setProbing(id);
    try {
      await api.post(`/api/v1/providers/${id}/health/probe`);
      toast.success(zh ? '探测完成' : 'Probe completed');
      load();
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setProbing(null);
    }
  };

  const badge = (status: string) => (
    <Badge kind={status === 'healthy' ? 'green' : status === 'unhealthy' ? 'red' : status === 'degraded' ? 'orange' : 'gray'}>{status}</Badge>
  );

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">
          {zh
            ? '健康探测与自动故障转移。熔断的供应商在冷却期内自动跳过，冷却后探测恢复。'
            : 'Health probes and automatic failover. Unhealthy providers are skipped during cooldown.'}
        </span>
        <div className="spacer" />
        <button className="btn" onClick={load}>{zh ? '刷新' : 'Refresh'}</button>
      </div>
      {data && (
        <div className="card" style={{ marginBottom: 16 }}>
          <div className="faint small">
            {zh ? '健康监控' : 'Monitoring'}: {data.enabled ? (zh ? '开启' : 'on') : (zh ? '关闭' : 'off')} · {zh ? '自动切换' : 'Failover'}: {data.failoverEnabled ? (zh ? '开启' : 'on') : (zh ? '关闭' : 'off')}
          </div>
          {data.providers.length === 0 ? (
            <Empty>{zh ? '还没有服务商' : 'No providers configured'}</Empty>
          ) : (
            <table>
              <thead><tr>
                <th>{zh ? '服务商' : 'Provider'}</th><th>{zh ? '状态' : 'Status'}</th>
                <th>{zh ? '连续失败' : 'Failures'}</th><th>{zh ? '上次检查' : 'Last check'}</th>
                <th>{zh ? '冷却至' : 'Cooldown until'}</th><th></th>
              </tr></thead>
              <tbody>
                {data.providers.map((p) => (
                  <tr key={p.providerId}>
                    <td><strong>{p.providerName || p.providerId}</strong>{p.lastError && <div className="faint small">{p.lastError}</div>}</td>
                    <td>{badge(p.status)}</td>
                    <td>{p.consecutiveFailures}</td>
                    <td className="mono small">{p.lastCheckAt || '-'}</td>
                    <td className="mono small">{p.cooldownUntil || '-'}</td>
                    <td><button className="btn sm" disabled={probing === p.providerId} onClick={() => probe(p.providerId)}>{probing === p.providerId ? <span className="spin" /> : (zh ? '探测' : 'Probe')}</button></td>
                  </tr>
                ))}
              </tbody>
            </table>
          )}
        </div>
      )}
      <div className="card" style={{ padding: 0 }}>
        <h3 className="card-title" style={{ padding: '12px 16px 0' }}>{zh ? '故障转移记录' : 'Failover Log'}</h3>
        {events.length === 0 ? (
          <div style={{ padding: 16 }}><Empty>{zh ? '暂无切换记录' : 'No failover events'}</Empty></div>
        ) : (
          <table>
            <thead><tr>
              <th>{zh ? '时间' : 'Time'}</th><th>{zh ? '从' : 'From'}</th><th>{zh ? '到' : 'To'}</th>
              <th>{zh ? '请求' : 'Request'}</th><th>{zh ? '原因' : 'Reason'}</th>
            </tr></thead>
            <tbody>
              {events.map((e) => (
                <tr key={e.id}>
                  <td className="mono small">{e.createdAt}</td>
                  <td className="mono small">{e.fromProvider}</td>
                  <td className="mono small">{e.toProvider}</td>
                  <td className="mono small">{e.requestId}</td>
                  <td className="small">{e.reason}</td>
                </tr>
              ))}
            </tbody>
          </table>
        )}
      </div>
    </div>
  );
}

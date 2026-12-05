import { useEffect, useState, useCallback } from 'react';
import { api, Interception } from '../api';
import { fmtRelative, Empty, Select } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

const MODES = ['auto', 'review_all', 'rules', 'selective', 'block', 'mock'];

const MODE_ZH: Record<string, string> = {
  auto: '自动（全部放行）',
  review_all: '全部人工审核',
  rules: '按规则拦截',
  selective: '选择性拦截',
  block: '全部阻断',
  mock: '全部模拟',
};

export default function Interceptions() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [mode, setMode] = useState('auto');
  const [pending, setPending] = useState<Interception[]>([]);
  const [selectedIds, setSelectedIds] = useState<string[]>([]);
  const [batchBusy, setBatchBusy] = useState(false);
  const [filterModel, setFilterModel] = useState('');
  const [filterPath, setFilterPath] = useState('');
  const [selected, setSelected] = useState<Interception | null>(null);
  const [body, setBody] = useState('');
  const [mockBody, setMockBody] = useState('');

  const load = useCallback(async () => {
    try {
      const r = await api.get<{ mode: string; pending: Interception[]; count: number }>('/api/v1/interceptions');
      setMode(r.mode);
      setPending(r.pending);
    } catch (e: any) {
      toast.error(e.message);
    }
  }, [toast]);

  useEffect(() => {
    load();
    const iv = setInterval(load, 3000);
    return () => clearInterval(iv);
  }, [load]);

  const setMode2 = async (m: string) => {
    try {
      await api.post('/api/v1/interceptions/mode', { mode: m });
      setMode(m);
      toast.success(zh ? `拦截模式：${MODE_ZH[m] || m}` : `Interception mode: ${m}`);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const pick = async (p: Interception) => {
    setSelected(p);
    try {
      const d = await api.get<any>(`/api/v1/requests/${p.id}`);
      setBody(d.body || '');
      setMockBody(JSON.stringify({ statusCode: 200, body: '{"choices":[{"message":{"content":"mocked"}}]}' }, null, 2));
    } catch {
      setBody('');
    }
  };

  const decide = async (decision: string) => {
    if (!selected) return;
    try {
      const payload: any = { decision };
      if (decision === 'release' && body) payload.body = body;
      if (decision === 'mock' && mockBody) {
        try {
          payload.mockResponse = JSON.parse(mockBody);
        } catch {
          toast.error(zh ? '模拟响应的 JSON 格式无效' : 'Mock JSON is invalid');
          return;
        }
      }
      await api.post(`/api/v1/interceptions/${selected.id}/decide`, payload);
      toast.success(zh ? '决策已提交' : `Decision sent: ${decision}`);
      setSelected(null);
      setTimeout(load, 300);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const toggleSelected = (id: string) => {
    setSelectedIds((old) => old.includes(id) ? old.filter((x) => x !== id) : [...old, id]);
  };

  const batchSelect = async () => {
    try {
      const r = await api.post<{ requestIds: string[] }>('/api/v1/interceptions/batch-select', {
        model: filterModel, path: filterPath,
      });
      setSelectedIds(r.requestIds || []);
      toast.success(zh ? `已选择 ${r.requestIds.length} 条` : `Selected ${r.requestIds.length} requests`);
    } catch (e: any) { toast.error(e.message); }
  };

  const batchDecide = async (decision: string) => {
    if (selectedIds.length === 0) return;
    if (decision === 'block' && !confirm(zh ? `确定阻断选中的 ${selectedIds.length} 条请求？` : `Block ${selectedIds.length} selected requests?`)) return;
    setBatchBusy(true);
    try {
      const r = await api.post<{ ok: number; failed: number }>('/api/v1/interceptions/batch-decide', {
        requestIds: selectedIds, decision,
      });
      toast.success(zh ? `批量完成：成功 ${r.ok}，失败 ${r.failed}` : `Batch done: ${r.ok} ok, ${r.failed} failed`);
      setSelectedIds([]);
      load();
    } catch (e: any) { toast.error(e.message); }
    finally { setBatchBusy(false); }
  };

  const cancelAll = async () => {
    if (!confirm(zh ? '确定阻断所有待审核的请求？' : 'Block all pending interceptions?')) return;
    try {
      await api.post('/api/v1/interceptions/cancel-all');
      toast.success(zh ? '已取消全部待审核请求' : 'All pending cancelled');
      setTimeout(load, 300);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <label style={{ margin: 0 }}><Term term="interception">{zh ? '拦截模式' : 'Interception Mode'}</Term></label>
        <Select value={mode} onChange={(e) => setMode2(e.target.value)} style={{ maxWidth: 200 }}>
          {MODES.map((m) => (
            <option key={m} value={m}>{zh ? MODE_ZH[m] : m}</option>
          ))}
        </Select>
        <span className="dim small">
          {mode === 'auto' && (zh ? '全部直接转发，不拦截。' : 'Forward everything without review.')}
          {mode === 'review_all' && (zh ? '每个请求都暂停，等待人工决策后才放行。' : 'Block every request until a human decides.')}
          {mode === 'rules' && (zh ? '仅命中"拦截"规则的请求会被暂停。' : 'Only requests matching an intercept rule are held.')}
          {mode === 'selective' && (zh ? '按选择性条件（如含工具/流式）暂停。' : 'Hold requests matching selective filters.')}
          {mode === 'block' && (zh ? '所有请求立即阻断，不转发。' : 'Block every request immediately.')}
          {mode === 'mock' && (zh ? '所有请求都返回模拟响应，不调用真实模型。' : 'Serve mock responses for all requests.')}
        </span>
        <div className="spacer" />
        {pending.length > 0 && (
          <button className="btn sm danger" onClick={cancelAll}>{zh ? '全部取消' : 'Cancel all'} ({pending.length})</button>
        )}
      </div>

      <div className="card" style={{ marginBottom: 16 }}>
        <h3 className="card-title">{zh ? '批量操作' : 'Batch Operations'}</h3>
        <div className="toolbar" style={{ marginBottom: 0 }}>
          <input value={filterModel} onChange={(e) => setFilterModel(e.target.value)}
                 placeholder={zh ? '按模型筛选' : 'Filter by model'} style={{ maxWidth: 180 }} />
          <input value={filterPath} onChange={(e) => setFilterPath(e.target.value)}
                 placeholder={zh ? '按路径筛选' : 'Filter by path'} style={{ maxWidth: 220 }} />
          <button className="btn sm" onClick={batchSelect}>{zh ? '按条件全选' : 'Select Matching'}</button>
          <span className="dim small">{zh ? `已选 ${selectedIds.length} 条` : `${selectedIds.length} selected`}</span>
          <div className="spacer" />
          <button className="btn sm primary" disabled={batchBusy || selectedIds.length === 0}
                  onClick={() => batchDecide('release')}>{zh ? '批量放行' : 'Release All'}</button>
          <button className="btn sm" disabled={batchBusy || selectedIds.length === 0}
                  onClick={() => batchDecide('mock')}>{zh ? '批量模拟' : 'Mock All'}</button>
          <button className="btn sm danger" disabled={batchBusy || selectedIds.length === 0}
                  onClick={() => batchDecide('reject')}>{zh ? '批量拒绝' : 'Reject All'}</button>
          <button className="btn sm danger" disabled={batchBusy || selectedIds.length === 0}
                  onClick={() => batchDecide('block')}>{zh ? '批量阻断' : 'Block All'}</button>
          <button className="btn sm" disabled={batchBusy || selectedIds.length === 0}
                  onClick={() => setSelectedIds([])}>{zh ? '清除选择' : 'Clear'}</button>
        </div>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: selected ? '340px 1fr' : '1fr', gap: 16 }}>
        <div>
          {pending.length === 0 ? (
            <div className="card"><Empty>{zh ? '当前没有等待审核的请求。' : 'No requests are waiting for review.'}</Empty></div>
          ) : (
            <div style={{ display: 'flex', flexDirection: 'column', gap: 10 }}>
              {pending.map((p) => (
                <div
                  key={p.id}
                  className="card"
                  style={{ cursor: 'pointer', borderColor: selected?.id === p.id ? 'var(--accent)' : undefined }}
                  onClick={() => pick(p)}
                >
                  <div style={{ display: 'flex', justifyContent: 'space-between', marginBottom: 6 }}>
                    <label className="small" style={{ display: 'flex', alignItems: 'center', gap: 6, margin: 0 }}
                           onClick={(e) => e.stopPropagation()}>
                      <input type="checkbox" style={{ width: 'auto' }}
                             checked={selectedIds.includes(p.id)} onChange={() => toggleSelected(p.id)} />
                      <strong className="mono">{p.model || (zh ? '未知模型' : 'unknown model')}</strong>
                    </label>
                    <span className="badge orange">{fmtRelative(new Date(Date.now() - p.waitingMs).toISOString())} {zh ? '等待中' : 'waiting'}</span>
                  </div>
                  <div className="dim small mono">{p.path}</div>
                  <div className="faint small" style={{ marginTop: 4 }}>{p.reason}</div>
                  <div className="faint small">{p.agentSource || (zh ? '未知 Agent' : 'unknown agent')}</div>
                </div>
              ))}
            </div>
          )}
        </div>

        {selected && (
          <div className="card">
            <div className="toolbar">
              <strong className="mono small">{selected.id}</strong>
              <div className="spacer" />
              <button className="btn sm" onClick={() => setSelected(null)}>✕</button>
            </div>

            <label>{zh ? '请求体（放行前可编辑，修改后的内容才会发送到上游）' : 'Request body (edit before releasing to modify what reaches upstream)'}</label>
            <textarea value={body} onChange={(e) => setBody(e.target.value)} rows={12} />

            <div className="toolbar" style={{ marginTop: 14 }}>
              <button className="btn primary" onClick={() => decide('release')}>{zh ? '放行 →' : 'Release →'}</button>
              <button className="btn danger" onClick={() => decide('block')}>{zh ? '阻断' : 'Block'}</button>
              <button className="btn" onClick={() => decide('reject')}>{zh ? '拒绝' : 'Reject'}</button>
              <button className="btn" onClick={() => decide('mock')}>{zh ? '返回模拟响应' : 'Respond with Mock'}</button>
            </div>

            <details style={{ marginTop: 14 }}>
              <summary className="dim small" style={{ cursor: 'pointer' }}>{zh ? '模拟响应内容（选择"返回模拟响应"时使用）' : 'Mock response spec (used when choosing "Respond with Mock")'}</summary>
              <textarea value={mockBody} onChange={(e) => setMockBody(e.target.value)} rows={6} style={{ marginTop: 8 }} />
            </details>
          </div>
        )}
      </div>
    </div>
  );
}

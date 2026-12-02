import { useEffect, useState } from 'react';
import { api } from '../api';
import { Empty, fmtTime, fmtMs, Modal } from '../ui';
import { useToast } from '../toast';
import { useLang, Term } from '../i18n';

export default function Lab() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [scenarios, setScenarios] = useState<any[]>([]);
  const [runs, setRuns] = useState<any[]>([]);
  const [selected, setSelected] = useState<any | null>(null);
  const [runResult, setRunResult] = useState<any | null>(null);
  const [editing, setEditing] = useState<any | null>(null);
  const [caseDraft, setCaseDraft] = useState<any | null>(null);

  const load = async () => {
    try {
      const [s, r] = await Promise.all([
        api.get<any[]>('/api/v1/lab/scenarios'),
        api.get<any[]>('/api/v1/lab/runs'),
      ]);
      setScenarios(s);
      setRuns(r);
    } catch (e: any) {
      toast.error(e.message);
    }
  };
  useEffect(() => { load(); }, []);

  const open = async (id: string) => {
    try {
      setSelected(await api.get(`/api/v1/lab/scenarios/${id}`));
      setRunResult(null);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const createScenario = async () => {
    try {
      await api.post('/api/v1/lab/scenarios', { name: editing.name, description: editing.description });
      toast.success(zh ? '场景已创建' : 'Scenario created');
      setEditing(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const delScenario = async (s: any) => {
    if (!confirm(zh ? `确定删除场景"${s.name}"？` : `Delete scenario "${s.name}"?`)) return;
    try {
      await api.del(`/api/v1/lab/scenarios/${s.id}`);
      if (selected?.id === s.id) setSelected(null);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const addCase = async () => {
    if (!selected) return;
    try {
      let input: any = {};
      try {
        input = JSON.parse(caseDraft.inputText);
      } catch {
        toast.error(zh ? '输入 JSON 格式无效' : 'Input JSON invalid');
        return;
      }
      let expect: any = {};
      try {
        expect = JSON.parse(caseDraft.expectText);
      } catch {
        toast.error(zh ? '期望 JSON 格式无效' : 'Expect JSON invalid');
        return;
      }
      await api.post(`/api/v1/lab/scenarios/${selected.id}/cases`, {
        name: caseDraft.name,
        model: caseDraft.model,
        input,
        expect,
      });
      toast.success(zh ? '测试用例已添加' : 'Case added');
      setCaseDraft(null);
      open(selected.id);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const delCase = async (caseId: string) => {
    try {
      await api.del(`/api/v1/lab/cases/${caseId}`);
      open(selected.id);
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  const run = async () => {
    if (!selected) return;
    try {
      const r = await api.post<any>(`/api/v1/lab/scenarios/${selected.id}/run`, { useMock: true });
      setRunResult(r);
      toast.success(zh ? `${r.passed}/${r.total} 通过` : `${r.passed}/${r.total} passed`);
      load();
    } catch (e: any) {
      toast.error(e.message);
    }
  };

  return (
    <div>
      <div className="toolbar">
        <span className="dim small">{zh ? '定义请求/期望用例，并用模拟响应运行它们。' : 'Define request/expectation cases and run them against mock responses.'}</span>
        <div className="spacer" />
        <button className="btn primary" onClick={() => setEditing({ name: '', description: '' })}>+ {zh ? '新增场景' : 'Add Scenario'}</button>
      </div>

      <div style={{ display: 'grid', gridTemplateColumns: '300px 1fr', gap: 16 }}>
        <div>
          <div className="card" style={{ padding: 0, marginBottom: 16 }}>
            <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '场景' : 'Scenarios'}</div>
            {scenarios.length === 0 ? <Empty>{zh ? '暂无。' : 'None.'}</Empty> : (
              <div style={{ maxHeight: 300, overflow: 'auto' }}>
                {scenarios.map((s) => (
                  <div
                    key={s.id}
                    onClick={() => open(s.id)}
                    style={{
                      padding: '10px 16px', cursor: 'pointer', borderBottom: '1px solid var(--border-soft)',
                      background: selected?.id === s.id ? 'rgba(76,141,255,.1)' : undefined,
                    }}
                  >
                    <strong className="small">{s.name}</strong>
                    <div className="faint small">{s.description}</div>
                  </div>
                ))}
              </div>
            )}
          </div>

          <div className="card" style={{ padding: 0 }}>
            <div className="card-title" style={{ padding: '12px 16px', margin: 0 }}>{zh ? '最近运行' : 'Recent Runs'}</div>
            {runs.length === 0 ? <Empty>{zh ? '还没有运行记录。' : 'No runs yet.'}</Empty> : (
              <table>
                <tbody>
                  {runs.slice(0, 10).map((r) => (
                    <tr key={r.id} style={{ cursor: 'default' }}>
                      <td>
                        <span className={`badge ${r.failed === 0 ? 'green' : 'red'}`}>{r.passed}/{r.total}</span>
                        <div className="faint small">{fmtTime(r.startedAt)}</div>
                      </td>
                    </tr>
                  ))}
                </tbody>
              </table>
            )}
          </div>
        </div>

        <div>
          {!selected ? (
            <div className="card"><Empty>{zh ? '选择一个场景以查看其测试用例。' : 'Select a scenario to view its cases.'}</Empty></div>
          ) : (
            <>
              <div className="card" style={{ marginBottom: 16 }}>
                <div className="toolbar">
                  <strong>{selected.name}</strong>
                  <span className="dim small">{selected.description}</span>
                  <div className="spacer" />
                  <button className="btn sm" onClick={() => setCaseDraft({ name: '', model: '', inputText: '{"path":"/v1/chat/completions","body":{"model":"gpt-4o-mini","messages":[{"role":"user","content":"hi"}]}}', expectText: '{"statusCode":200}' })}>+ {zh ? '用例' : 'Case'}</button>
                  <button className="btn primary sm" onClick={run}>{zh ? '全部运行' : 'Run All'}</button>
                  <button className="btn sm danger" onClick={() => delScenario(selected)}>{zh ? '删除' : 'Delete'}</button>
                </div>
                {(selected.cases || []).length === 0 ? <Empty>{zh ? '没有测试用例。' : 'No cases.'}</Empty> : (
                  <table>
                    <thead>
                      <tr><th>{zh ? '用例' : 'Case'}</th><th>{zh ? '模型' : 'Model'}</th><th>{zh ? '期望' : 'Expect'}</th><th></th></tr>
                    </thead>
                    <tbody>
                      {selected.cases.map((c: any) => (
                        <tr key={c.id} style={{ cursor: 'default' }}>
                          <td><strong className="small">{c.name}</strong></td>
                          <td className="mono small">{c.model || '—'}</td>
                          <td className="mono small dim">{JSON.stringify(c.expect)}</td>
                          <td style={{ textAlign: 'right' }}><button className="btn sm danger" onClick={() => delCase(c.id)}>✕</button></td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                )}
              </div>

              {runResult && (
                <div className="card">
                  <h3 className="card-title">
                    {zh ? '运行结果' : 'Run Results'} — <span className="badge green">{runResult.passed} {zh ? '通过' : 'passed'}</span>{' '}
                    {runResult.failed > 0 && <span className="badge red">{runResult.failed} {zh ? '失败' : 'failed'}</span>}
                  </h3>
                  <table>
                    <thead>
                      <tr><th>{zh ? '用例' : 'Case'}</th><th>{zh ? '状态' : 'Status'}</th><th><Term term="latency">{zh ? '延迟' : 'Latency'}</Term></th><th>{zh ? '详情' : 'Detail'}</th></tr>
                    </thead>
                    <tbody>
                      {runResult.results.map((r: any, i: number) => (
                        <tr key={i} style={{ cursor: 'default' }}>
                          <td>{r.name}</td>
                          <td>{r.status === 'passed' ? <span className="badge green">{zh ? '通过' : 'passed'}</span> : <span className="badge red">{zh ? '失败' : 'failed'}</span>}</td>
                          <td>{fmtMs(r.latencyMs)}</td>
                          <td className="small dim">{r.reason || `${zh ? '状态' : 'status'} ${r.statusCode}`}</td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                </div>
              )}
            </>
          )}
        </div>
      </div>

      {editing && (
        <Modal title={zh ? '新增场景' : 'Add Scenario'} onClose={() => setEditing(null)} actions={<button className="btn primary" onClick={createScenario}>{zh ? '创建' : 'Create'}</button>}>
          <div className="form-group"><label>{zh ? '名称' : 'Name'}</label><input value={editing.name} onChange={(e) => setEditing({ ...editing, name: e.target.value })} /></div>
          <div className="form-group"><label>{zh ? '描述' : 'Description'}</label><input value={editing.description} onChange={(e) => setEditing({ ...editing, description: e.target.value })} /></div>
        </Modal>
      )}

      {caseDraft && (
        <Modal title={zh ? '新增测试用例' : 'Add Test Case'} onClose={() => setCaseDraft(null)} actions={<button className="btn primary" onClick={addCase}>{zh ? '添加' : 'Add'}</button>}>
          <div className="form-row">
            <div><label>{zh ? '名称' : 'Name'}</label><input value={caseDraft.name} onChange={(e) => setCaseDraft({ ...caseDraft, name: e.target.value })} /></div>
            <div><label>{zh ? '模型' : 'Model'}</label><input value={caseDraft.model} onChange={(e) => setCaseDraft({ ...caseDraft, model: e.target.value })} /></div>
          </div>
          <div className="form-group"><label>{zh ? '输入（JSON：path + body）' : 'Input (JSON: path + body)'}</label><textarea value={caseDraft.inputText} onChange={(e) => setCaseDraft({ ...caseDraft, inputText: e.target.value })} rows={6} /></div>
          <div className="form-group"><label>{zh ? '期望（JSON：statusCode / contains / notContains / maxLatencyMs / toolName）' : 'Expect (JSON: statusCode / contains / notContains / maxLatencyMs / toolName)'}</label><textarea value={caseDraft.expectText} onChange={(e) => setCaseDraft({ ...caseDraft, expectText: e.target.value })} rows={4} /></div>
        </Modal>
      )}
    </div>
  );
}

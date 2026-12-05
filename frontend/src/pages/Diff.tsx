import { useCallback, useEffect, useState } from 'react';
import { useSearchParams } from 'react-router-dom';
import { api } from '../api';
import { Empty, fmtTime, tryPretty, Select } from '../ui';
import { useLang } from '../i18n';
import { useToast } from '../toast';

type SideSpec = { requestId?: string; versionNo?: number; kind?: 'request' | 'response'; body?: string; label?: string };

interface DiffResult {
  text: {
    identical: boolean;
    added: number;
    removed: number;
    truncated: boolean;
    hunks: { lines: { kind: string; text: string; oldLine: number; newLine: number }[] }[];
  };
  structural: boolean;
  json: { path: string; kind: string; before: any; after: any }[];
  changeCount: number;
  usage: Record<string, { left: number; right: number; delta: number }>;
  left: any;
  right: any;
}

const KINDS = ['request', 'response'] as const;

export default function Diff() {
  const { lang } = useLang();
  const zh = lang === 'zh';
  const toast = useToast();
  const [searchParams] = useSearchParams();

  const [leftId, setLeftId] = useState(searchParams.get('left') || '');
  const [rightId, setRightId] = useState(searchParams.get('right') || '');
  const [leftKind, setLeftKind] = useState<'request' | 'response'>('request');
  const [rightKind, setRightKind] = useState<'request' | 'response'>('request');
  const [leftVersion, setLeftVersion] = useState('');
  const [rightVersion, setRightVersion] = useState('');
  const [leftBody, setLeftBody] = useState('');
  const [rightBody, setRightBody] = useState('');
  const [inline, setInline] = useState(false);
  const [ignorePaths, setIgnorePaths] = useState('');
  const [result, setResult] = useState<DiffResult | null>(null);
  const [busy, setBusy] = useState(false);

  const run = useCallback(async () => {
    setBusy(true);
    try {
      const side = (id: string, kind: string, version: string, body: string): SideSpec =>
        inline ? { body, label: kind } : { requestId: id, kind: kind as any, versionNo: Number(version) || 0 };
      const r = await api.post<DiffResult>('/api/v1/diff', {
        left: side(leftId, leftKind, leftVersion, leftBody),
        right: side(rightId, rightKind, rightVersion, rightBody),
        ignorePaths: ignorePaths.split(',').map((s) => s.trim()).filter(Boolean),
      });
      setResult(r);
    } catch (e: any) {
      toast.error(e.message);
    } finally {
      setBusy(false);
    }
  }, [inline, leftId, rightId, leftKind, rightKind, leftVersion, rightVersion, leftBody, rightBody, ignorePaths, toast]);

  useEffect(() => {
    if (searchParams.get('auto') === '1' && searchParams.get('left')) run();
  }, []); // eslint-disable-line react-hooks/exhaustive-deps

  return (
    <div>
      <div className="card" style={{ marginBottom: 16 }}>
        <div className="toolbar">
          <label style={{ margin: 0 }}>
            <input type="checkbox" checked={inline} onChange={(e) => setInline(e.target.checked)} style={{ width: 'auto' }} />
            {zh ? '直接粘贴内容' : 'Paste bodies'}
          </label>
          <div className="spacer" />
          <button className="btn primary sm" onClick={run} disabled={busy}>
            {busy ? <span className="spin" /> : zh ? '开始对比' : 'Compare'}
          </button>
        </div>
        <div className="split">
          {(['left', 'right'] as const).map((side) => (
            <div key={side}>
              <h3 style={{ margin: '0 0 8px' }}>{side === 'left' ? (zh ? '左侧 (A)' : 'Left (A)') : (zh ? '右侧 (B)' : 'Right (B)')}</h3>
              {!inline && (
                <>
                  <label>{zh ? '请求 ID' : 'Request ID'}</label>
                  <input value={side === 'left' ? leftId : rightId}
                         onChange={(e) => side === 'left' ? setLeftId(e.target.value) : setRightId(e.target.value)} />
                  <div className="form-row" style={{ marginTop: 10 }}>
                    <div>
                      <label>{zh ? '类型' : 'Kind'}</label>
                      <Select value={side === 'left' ? leftKind : rightKind}
                              onChange={(e) => side === 'left' ? setLeftKind(e.target.value as any) : setRightKind(e.target.value as any)}>
                        {KINDS.map((k) => <option key={k} value={k}>{zh ? (k === 'request' ? '请求' : '响应') : k}</option>)}
                      </Select>
                    </div>
                    <div>
                      <label>{zh ? '版本号 (可选)' : 'Version (optional)'}</label>
                      <input value={side === 'left' ? leftVersion : rightVersion}
                             onChange={(e) => side === 'left' ? setLeftVersion(e.target.value) : setRightVersion(e.target.value)} />
                    </div>
                  </div>
                </>
              )}
              {inline && (
                <textarea rows={8} value={side === 'left' ? leftBody : rightBody}
                          onChange={(e) => side === 'left' ? setLeftBody(e.target.value) : setRightBody(e.target.value)} />
              )}
            </div>
          ))}
        </div>
        <div style={{ marginTop: 12 }}>
          <label>{zh ? '忽略字段 (逗号分隔的 JSON 路径)' : 'Ignore paths (comma-separated JSON paths)'}</label>
          <input value={ignorePaths} onChange={(e) => setIgnorePaths(e.target.value)} placeholder="seed,temperature" />
        </div>
      </div>

      {result && (
        <>
          <div className="stat-grid" style={{ marginBottom: 16 }}>
            <div className="stat"><div className="stat-label">{zh ? '完全相同' : 'Identical'}</div>
              <div className="stat-value">{result.text.identical ? '✓' : '✗'}</div></div>
            <div className="stat"><div className="stat-label">{zh ? '新增行' : 'Added lines'}</div>
              <div className="stat-value" style={{ color: 'var(--green)' }}>{result.text.added}</div></div>
            <div className="stat"><div className="stat-label">{zh ? '删除行' : 'Removed lines'}</div>
              <div className="stat-value" style={{ color: 'var(--red)' }}>{result.text.removed}</div></div>
            <div className="stat"><div className="stat-label">{zh ? '字段变更' : 'JSON changes'}</div>
              <div className="stat-value">{result.changeCount}</div></div>
          </div>

          {Object.keys(result.usage || {}).length > 0 && (
            <div className="card" style={{ marginBottom: 16 }}>
              <h3 className="card-title">{zh ? '用量差异' : 'Usage delta'}</h3>
              <div className="scroll-x"><table>
                <thead><tr><th>{zh ? '指标' : 'Metric'}</th><th>A</th><th>B</th><th>{zh ? '差值' : 'Delta'}</th></tr></thead>
                <tbody>{Object.entries(result.usage).map(([k, v]) => (
                  <tr key={k}><td className="mono">{k}</td><td>{v.left}</td><td>{v.right}</td>
                    <td className={v.delta === 0 ? 'dim' : v.delta > 0 ? '' : ''}>{v.delta > 0 ? `+${v.delta}` : v.delta}</td></tr>
                ))}</tbody>
              </table></div>
            </div>
          )}

          <div className="card" style={{ marginBottom: 16 }}>
            <h3 className="card-title">{zh ? '逐行对比' : 'Line diff'}</h3>
            {result.text.truncated && <p className="dim small">{zh ? '内容过长，已截断。' : 'Input was truncated.'}</p>}
            {result.text.hunks.length === 0 ? <Empty>{zh ? '无差异' : 'No differences'}</Empty> : (
              <div className="diff-view">
                {result.text.hunks.map((h, hi) => (
                  <div key={hi} className="diff-hunk">
                    {h.lines.map((l, li) => (
                      <div key={li} className={`diff-line ${l.kind}`}>
                        <span className="diff-no">{l.oldLine || ''}</span>
                        <span className="diff-no">{l.newLine || ''}</span>
                        <span className="diff-sign">{l.kind === 'add' ? '+' : l.kind === 'remove' ? '−' : ' '}</span>
                        <code>{l.text}</code>
                      </div>
                    ))}
                  </div>
                ))}
              </div>
            )}
          </div>

          {result.structural && (
            <div className="card">
              <h3 className="card-title">{zh ? '结构化字段差异' : 'Structural diff'}</h3>
              {result.json.length === 0 ? <Empty>{zh ? '无字段差异' : 'No field differences'}</Empty> : (
                <div className="scroll-x"><table>
                  <thead><tr><th>{zh ? '路径' : 'Path'}</th><th>{zh ? '类型' : 'Kind'}</th><th>A</th><th>B</th></tr></thead>
                  <tbody>{result.json.map((e, i) => (
                    <tr key={i}><td className="mono">{e.path}</td>
                      <td><span className={`badge ${e.kind === 'added' ? 'green' : e.kind === 'removed' ? 'red' : 'orange'}`}>{e.kind}</span></td>
                      <td className="mono small">{tryPretty(typeof e.before === 'string' ? e.before : JSON.stringify(e.before))}</td>
                      <td className="mono small">{tryPretty(typeof e.after === 'string' ? e.after : JSON.stringify(e.after))}</td>
                    </tr>
                  ))}</tbody>
                </table></div>
              )}
            </div>
          )}
        </>
      )}
    </div>
  );
}

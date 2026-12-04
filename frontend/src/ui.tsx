import { ReactNode, useEffect, useId, useRef } from 'react';
import { useLang } from './i18n';

export function Badge({ kind, children }: { kind: string; children: ReactNode }) {
  return <span className={`badge ${kind}`}>{children}</span>;
}

const stateKind: Record<string, string> = {
  COMPLETED: 'green',
  MOCKED: 'purple',
  BLOCKED: 'red',
  FAILED: 'red',
  TIMEOUT: 'orange',
  REJECTED: 'red',
  STREAM_INTERRUPTED: 'orange',
  INTERCEPTED: 'blue',
  WAITING_FOR_USER: 'blue',
  FORWARDING: 'cyan',
  RELEASED: 'cyan',
  MODIFIED: 'orange',
  RECEIVED: 'gray',
  PARSING: 'gray',
  VALIDATING: 'gray',
  WAITING_FOR_RULES: 'gray',
  RECEIVING_RESPONSE: 'cyan',
  PROCESSING_RESPONSE: 'cyan',
  RETURNING_TO_AGENT: 'cyan',
  CANCELLED: 'gray',
};

// Chinese labels for request states (falls back to raw state).
export const STATE_ZH: Record<string, string> = {
  RECEIVED: '已接收',
  PARSING: '解析中',
  VALIDATING: '校验中',
  WAITING_FOR_RULES: '等待规则',
  BLOCKED: '已拦截',
  WAITING_FOR_USER: '等待人工',
  MODIFIED: '已修改',
  RELEASED: '已放行',
  FORWARDING: '转发中',
  RECEIVING_RESPONSE: '接收响应',
  PROCESSING_RESPONSE: '处理响应',
  WAITING_FOR_RESPONSE_REVIEW: '响应审查',
  RETURNING_TO_AGENT: '返回 Agent',
  COMPLETED: '已完成',
  FAILED: '失败',
  CANCELLED: '已取消',
  TIMEOUT: '超时',
  MOCKED: '已模拟',
  REJECTED: '已拒绝',
  STREAM_INTERRUPTED: '流中断',
  INTERCEPTED: '已拦截',
};

export function StateBadge({ state }: { state: string }) {
  const { lang } = useLang();
  const label = lang === 'zh' ? STATE_ZH[state] || state || '—' : state || '—';
  return <Badge kind={stateKind[state] || 'gray'}>{label}</Badge>;
}

export function FlagBadges({ r }: { r: any }) {
  const { lang } = useLang();
  const zh = lang === 'zh';
  return (
    <span style={{ display: 'inline-flex', gap: 4, flexWrap: 'wrap' }}>
      {r.stream && <Badge kind="cyan">{zh ? '流式' : 'stream'}</Badge>}
      {r.intercepted && <Badge kind="blue">{zh ? '已拦截' : 'intercepted'}</Badge>}
      {r.modified && <Badge kind="orange">{zh ? '已修改' : 'modified'}</Badge>}
      {r.mocked && <Badge kind="purple">{zh ? '模拟' : 'mock'}</Badge>}
      {r.replayed && <Badge kind="gray">{zh ? '回放' : 'replay'}</Badge>}
    </span>
  );
}

export function Empty({ children }: { children: ReactNode }) {
  return <div className="empty"><span className="empty-symbol" aria-hidden="true">○</span><div>{children}</div></div>;
}

export function Spinner() {
  return <span className="spin" role="status" aria-label="Loading" />;
}

export function fmtTime(iso: string) {
  if (!iso) return '—';
  const d = new Date(iso);
  if (isNaN(d.getTime())) return iso;
  return d.toLocaleString();
}

export function fmtRelative(iso: string) {
  if (!iso) return '—';
  const d = new Date(iso).getTime();
  if (isNaN(d)) return iso;
  const s = Math.floor((Date.now() - d) / 1000);
  const zh = typeof document !== 'undefined' && document.documentElement.lang.startsWith('zh');
  if (s < 60) return zh ? `${s} 秒前` : `${s}s ago`;
  if (s < 3600) return zh ? `${Math.floor(s / 60)} 分钟前` : `${Math.floor(s / 60)}m ago`;
  if (s < 86400) return zh ? `${Math.floor(s / 3600)} 小时前` : `${Math.floor(s / 3600)}h ago`;
  return zh ? `${Math.floor(s / 86400)} 天前` : `${Math.floor(s / 86400)}d ago`;
}

export function fmtMs(ms: number) {
  if (ms == null) return '—';
  if (ms < 1000) return `${ms}ms`;
  return `${(ms / 1000).toFixed(2)}s`;
}

export function tryPretty(s: string) {
  if (!s) return '';
  try {
    return JSON.stringify(JSON.parse(s), null, 2);
  } catch {
    return s;
  }
}

export function Modal({
  title,
  children,
  onClose,
  actions,
}: {
  title: string;
  children: ReactNode;
  onClose: () => void;
  actions?: ReactNode;
}) {
  const { lang } = useLang();
  const titleId = useId();
  const modalRef = useRef<HTMLDivElement>(null);
  const closeRef = useRef(onClose);
  closeRef.current = onClose;
  useEffect(() => {
    const previous = document.activeElement as HTMLElement | null;
    const modal = modalRef.current;
    const first = modal?.querySelector<HTMLElement>('input:not([disabled]), select:not([disabled]), textarea:not([disabled]), button:not([disabled])');
    (first || modal)?.focus();
    const onKey = (event: KeyboardEvent) => {
      if (event.key === 'Escape') closeRef.current();
      if (event.key !== 'Tab' || !modal) return;
      const controls = Array.from(modal.querySelectorAll<HTMLElement>('button:not([disabled]), input:not([disabled]), select:not([disabled]), textarea:not([disabled]), [tabindex="0"]'));
      if (!controls.length) return;
      const first = controls[0];
      const last = controls[controls.length - 1];
      if (event.shiftKey && document.activeElement === first) { event.preventDefault(); last.focus(); }
      if (!event.shiftKey && document.activeElement === last) { event.preventDefault(); first.focus(); }
    };
    addEventListener('keydown', onKey);
    return () => { removeEventListener('keydown', onKey); previous?.focus(); };
  }, []);
  return (
    <div className="modal-backdrop" onMouseDown={onClose}>
      <div className="modal" role="dialog" aria-modal="true" aria-labelledby={titleId} tabIndex={-1} ref={modalRef} onMouseDown={(e) => e.stopPropagation()}>
        <h2 id={titleId}>{title}</h2>
        {children}
        <div className="modal-actions">
          <button className="btn" onClick={onClose}>
            {lang === 'zh' ? '取消' : 'Cancel'}
          </button>
          {actions}
        </div>
      </div>
    </div>
  );
}

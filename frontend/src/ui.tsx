import { ReactNode, useEffect, useId, useRef, useState, isValidElement } from 'react';
import { createPortal } from 'react-dom';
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

interface SelectOption {
  value: string;
  label: ReactNode;
  text: string;
  disabled?: boolean;
}

function optionText(node: ReactNode): string {
  if (node == null || typeof node === 'boolean') return '';
  if (typeof node === 'string' || typeof node === 'number') return String(node);
  if (Array.isArray(node)) return node.map(optionText).join('');
  if (isValidElement<{ children?: ReactNode }>(node)) return optionText(node.props.children);
  return '';
}

function collectOptions(children: ReactNode): SelectOption[] {
  const out: SelectOption[] = [];
  const walk = (node: ReactNode) => {
    if (Array.isArray(node)) { node.forEach(walk); return; }
    if (!isValidElement<{ children?: ReactNode; value?: string | number; disabled?: boolean }>(node)) return;
    if (node.type === 'option') {
      const value = node.props.value;
      out.push({
        value: value == null ? optionText(node.props.children) : String(value),
        label: node.props.children,
        text: optionText(node.props.children),
        disabled: node.props.disabled,
      });
      return;
    }
    if (node.type === 'optgroup') walk(node.props.children);
  };
  walk(children);
  return out;
}

export function Select({
  value,
  onChange,
  children,
  className,
  style,
  placeholder,
  'aria-label': ariaLabel,
}: {
  value?: string;
  onChange: (event: { target: { value: string } }) => void;
  children: ReactNode;
  className?: string;
  style?: React.CSSProperties;
  placeholder?: ReactNode;
  'aria-label'?: string;
}) {
  const options = collectOptions(children);
  const current = value ?? '';
  const selectedIndex = options.findIndex((o) => o.value === current);
  const selected = selectedIndex >= 0 ? options[selectedIndex] : undefined;
  const [open, setOpen] = useState(false);
  const [active, setActive] = useState(Math.max(0, selectedIndex));
  const [menuStyle, setMenuStyle] = useState<React.CSSProperties>({});
  const rootRef = useRef<HTMLDivElement>(null);
  const listRef = useRef<HTMLDivElement>(null);
  const triggerRef = useRef<HTMLButtonElement>(null);
  const labelId = useId();

  const placeMenu = () => {
    const rect = triggerRef.current?.getBoundingClientRect();
    if (!rect) return;
    const spaceBelow = window.innerHeight - rect.bottom;
    const openUp = spaceBelow < 240 && rect.top > spaceBelow;
    const width = Math.min(Math.max(rect.width, 160), window.innerWidth - 24);
    const left = Math.min(rect.left, window.innerWidth - width - 12);
    setMenuStyle({
      position: 'fixed',
      left: Math.max(12, left),
      width,
      maxHeight: Math.min(260, openUp ? rect.top - 20 : spaceBelow - 20),
      ...(openUp ? { bottom: window.innerHeight - rect.top + 5 } : { top: rect.bottom + 5 }),
    });
  };

  useEffect(() => {
    if (!open) return;
    placeMenu();
    setActive(Math.max(0, options.findIndex((o) => o.value === current)));
    const onPointer = (event: MouseEvent) => {
      const target = event.target as Node;
      if (!rootRef.current?.contains(target) && !listRef.current?.contains(target)) setOpen(false);
    };
    const onReflow = () => placeMenu();
    addEventListener('mousedown', onPointer);
    addEventListener('resize', onReflow);
    addEventListener('scroll', onReflow, true);
    return () => {
      removeEventListener('mousedown', onPointer);
      removeEventListener('resize', onReflow);
      removeEventListener('scroll', onReflow, true);
    };
  }, [open]);

  useEffect(() => {
    if (!open) return;
    listRef.current?.querySelector<HTMLElement>(`[data-index="${active}"]`)?.scrollIntoView({ block: 'nearest' });
  }, [open, active]);

  const choose = (option: SelectOption) => {
    if (option.disabled) return;
    if (option.value !== current) onChange({ target: { value: option.value } });
    setOpen(false);
    triggerRef.current?.focus();
  };

  const move = (delta: number) => {
    if (!options.length) return;
    let next = active;
    for (let i = 0; i < options.length; i++) {
      next = (next + delta + options.length) % options.length;
      if (!options[next].disabled) break;
    }
    setActive(next);
  };

  const onKeyDown = (event: React.KeyboardEvent) => {
    if (!open) {
      if (['ArrowDown', 'ArrowUp', 'Enter', ' '].includes(event.key)) {
        event.preventDefault();
        setOpen(true);
      }
      return;
    }
    if (event.key === 'Escape') { event.preventDefault(); setOpen(false); triggerRef.current?.focus(); }
    else if (event.key === 'ArrowDown') { event.preventDefault(); move(1); }
    else if (event.key === 'ArrowUp') { event.preventDefault(); move(-1); }
    else if (event.key === 'Home') { event.preventDefault(); setActive(0); }
    else if (event.key === 'End') { event.preventDefault(); setActive(options.length - 1); }
    else if (event.key === 'Enter' || event.key === ' ') {
      event.preventDefault();
      if (options[active]) choose(options[active]);
    } else if (event.key === 'Tab') setOpen(false);
  };

  return (
    <div ref={rootRef} className={`select${open ? ' open' : ''}${className ? ` ${className}` : ''}`} style={style}>
      <button
        ref={triggerRef}
        type="button"
        className="select-trigger"
        role="combobox"
        aria-haspopup="listbox"
        aria-expanded={open}
        aria-controls={labelId}
        aria-label={ariaLabel}
        onClick={() => setOpen((v) => !v)}
        onKeyDown={onKeyDown}
      >
        <span className={`select-value${selected ? '' : ' placeholder'}`}>{selected ? selected.label : (placeholder ?? '—')}</span>
        <svg className="select-chevron" width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><path d="m6 9 6 6 6-6" /></svg>
      </button>
      {open && createPortal(
        <div ref={listRef} id={labelId} className="select-menu" role="listbox" aria-label={ariaLabel} style={menuStyle}>
          {options.map((option, index) => (
            <button
              key={`${option.value}-${index}`}
              type="button"
              data-index={index}
              role="option"
              aria-selected={option.value === current}
              disabled={option.disabled}
              className={`select-option${option.value === current ? ' selected' : ''}${index === active ? ' active' : ''}`}
              onMouseEnter={() => setActive(index)}
              onClick={() => choose(option)}
            >
              <span>{option.label}</span>
              {option.value === current && (
                <svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><path d="m5 12 5 5L20 7" /></svg>
              )}
            </button>
          ))}
          {options.length === 0 && <div className="select-empty">—</div>}
        </div>,
        document.body
      )}
    </div>
  );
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

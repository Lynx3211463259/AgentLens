import { useEffect, useMemo, useState } from 'react';
import { NavLink, Route, Routes, useLocation, useNavigate } from 'react-router-dom';
import { api } from './api';
import { ToastProvider } from './toast';
import { LangProvider, useLang } from './i18n';
import Icon from './Icon';
import Dashboard from './pages/Dashboard';
import Requests from './pages/Requests';
import ToolCalls from './pages/ToolCalls';
import Diff from './pages/Diff';
import Search from './pages/Search';
import Exports from './pages/Exports';
import Interceptions from './pages/Interceptions';
import Providers from './pages/Providers';
import Models from './pages/Models';
import Keys from './pages/Keys';
import Projects from './pages/Projects';
import Mock from './pages/Mock';
import Replay from './pages/Replay';
import Experiments from './pages/Experiments';
import Rules from './pages/Rules';
import Prompts from './pages/Prompts';
import Lab from './pages/Lab';
import Stress from './pages/Stress';
import Analytics from './pages/Analytics';
import Traces from './pages/Traces';
import Sessions from './pages/Sessions';
import Audit from './pages/Audit';
import Budgets from './pages/Budgets';
import Health from './pages/Health';
import Schedules from './pages/Schedules';
import Masking from './pages/Masking';
import Settings from './pages/Settings';
import Storage from './pages/Storage';

interface NavDef { to: string; label: string; icon: string; group: string; description: string }
const NAV: NavDef[] = [
  { to: '/', label: 'Dashboard', icon: 'dashboard', group: 'Overview', description: '运行概览与最近请求' },
  { to: '/requests', label: 'Requests', icon: 'requests', group: 'Overview', description: '检查、编辑与回放请求' },
  { to: '/tool-calls', label: 'Tool Calls', icon: 'tools', group: 'Overview', description: '查看模型工具调用与结果' },
  { to: '/diff', label: 'Diff', icon: 'diff', group: 'Overview', description: '对比请求、响应和版本' },
  { to: '/search', label: 'Search', icon: 'search', group: 'Overview', description: '全文或正则检索捕获内容' },
  { to: '/exports', label: 'Exports', icon: 'export', group: 'Overview', description: '导出 HAR、JSONL 与任务文件' },
  { to: '/interceptions', label: 'Interceptions', icon: 'interception', group: 'Overview', description: '审查并决定待处理流量' },
  { to: '/traces', label: 'Traces', icon: 'traces', group: 'Overview', description: '追踪调用链路与执行事件' },
  { to: '/sessions', label: 'Sessions', icon: 'sessions', group: 'Overview', description: '按会话查看完整交互时间线' },
  { to: '/providers', label: 'Providers', icon: 'providers', group: 'Configuration', description: '管理上游服务商与连接方式' },
  { to: '/models', label: 'Models', icon: 'models', group: 'Configuration', description: '配置模型映射、能力与定价' },
  { to: '/keys', label: 'Local Keys', icon: 'keys', group: 'Configuration', description: '创建本地代理访问密钥' },
  { to: '/projects', label: 'Projects', icon: 'projects', group: 'Configuration', description: '按项目组织流量和配置' },
  { to: '/rules', label: 'Rules', icon: 'rules', group: 'Configuration', description: '配置请求匹配与处理规则' },
  { to: '/masking', label: 'Masking Rules', icon: 'masking', group: 'Configuration', description: '保护存储、展示与导出中的敏感信息' },
  { to: '/mock', label: 'Mock Scenarios', icon: 'mock', group: 'Testing', description: '编排可重复使用的模拟响应' },
  { to: '/replay', label: 'Replay', icon: 'replay', group: 'Testing', description: '重放历史请求并检查结果' },
  { to: '/experiments', label: 'Experiments', icon: 'experiments', group: 'Testing', description: '比较不同模型的输出与性能' },
  { to: '/lab', label: 'Scenario Tests', icon: 'lab', group: 'Testing', description: '维护测试用例并验证预期结果' },
  { to: '/stress', label: 'Stress Test', icon: 'stress', group: 'Testing', description: '测量并发吞吐与延迟分布' },
  { to: '/schedules', label: 'Schedules', icon: 'schedules', group: 'Testing', description: '定时执行回放与压测任务' },
  { to: '/prompts', label: 'Prompts', icon: 'prompts', group: 'Content', description: '管理提示词与版本历史' },
  { to: '/analytics', label: 'Analytics', icon: 'analytics', group: 'System', description: '分析用量、成本与模型表现' },
  { to: '/audit', label: 'Audit', icon: 'audit', group: 'System', description: '检索管理操作与敏感行为' },
  { to: '/budgets', label: 'Budgets', icon: 'budgets', group: 'System', description: '配置用量预算和告警规则' },
  { to: '/health', label: 'Health', icon: 'health', group: 'System', description: '监控上游健康与故障转移' },
  { to: '/storage', label: 'Storage', icon: 'storage', group: 'System', description: '管理数据保留、备份与恢复' },
  { to: '/settings', label: 'Settings', icon: 'settings', group: 'System', description: '调整代理、安全与后台服务' },
];

const NAV_DICT: Record<string, string> = {
  Dashboard: '概览看板', Requests: '请求记录', 'Tool Calls': '工具调用', Diff: '对比', Search: '检索', Exports: '导出', Interceptions: '拦截队列', Traces: '调用追踪', Sessions: '会话视图', Providers: '服务商', Models: '模型', 'Local Keys': '本地密钥', Projects: '项目', Rules: '规则', 'Masking Rules': '脱敏规则', 'Mock Scenarios': '模拟场景', Replay: '回放', Experiments: '对比实验', 'Scenario Tests': '场景测试', 'Stress Test': '压力测试', Schedules: '定时任务', Prompts: '提示词库', Analytics: '数据分析', Audit: '审计日志', Budgets: '预算告警', Health: '健康监控', Storage: '存储管理', Settings: '设置', Overview: '工作空间', Configuration: '接入与配置', Testing: '测试与验证', Content: '内容资产', System: '系统与运维',
};

function CommandPalette({ onClose }: { onClose: () => void }) {
  const { lang } = useLang();
  const nav = useNavigate();
  const [query, setQuery] = useState('');
  const matches = NAV.filter(n => `${n.label} ${n.description}`.toLowerCase().includes(query.toLowerCase()));
  useEffect(() => {
    const key = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    addEventListener('keydown', key);
    return () => removeEventListener('keydown', key);
  }, [onClose]);
  return <div className="command-backdrop" onMouseDown={onClose}>
    <section className="command-palette" role="dialog" aria-modal="true" aria-label={lang === 'zh' ? '页面导航' : 'Navigate'} onMouseDown={e => e.stopPropagation()}>
      <div className="command-input"><Icon name="search" size={18}/><input autoFocus value={query} onChange={e => setQuery(e.target.value)} placeholder={lang === 'zh' ? '输入页面名称…' : 'Type a page name…'} /><kbd>esc</kbd></div>
      <div className="command-results">
        {matches.map(n => <button key={n.to} onClick={() => { nav(n.to); onClose(); }}><span className="command-icon"><Icon name={n.icon}/></span><span><strong>{lang === 'zh' ? NAV_DICT[n.label] : n.label}</strong><small>{n.description}</small></span><Icon name="arrow" size={14}/></button>)}
        {!matches.length && <div className="empty">{lang === 'zh' ? '没有匹配的页面' : 'No matching pages'}</div>}
      </div>
    </section>
  </div>;
}

function Shell() {
  const [pending, setPending] = useState(0);
  const [healthy, setHealthy] = useState<boolean | null>(null);
  const [navOpen, setNavOpen] = useState(false);
  const [paletteOpen, setPaletteOpen] = useState(false);
  const loc = useLocation();
  const { lang, setLang } = useLang();
  const zh = lang === 'zh';
  const tt = (key: string) => zh ? NAV_DICT[key] ?? key : key;
  useEffect(() => {
    let alive = true;
    const tick = async () => {
      try { const r = await api.get<{ count: number }>('/api/v1/interceptions'); if (alive) { setPending(r.count || 0); setHealthy(true); } }
      catch { if (alive) setHealthy(false); }
    };
    tick();
    const iv = setInterval(tick, 5000);
    return () => { alive = false; clearInterval(iv); };
  }, []);
  useEffect(() => { setNavOpen(false); document.querySelector('.content')?.scrollTo({ top: 0 }); }, [loc.pathname]);
  useEffect(() => {
    const handler = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') { e.preventDefault(); setPaletteOpen(v => !v); }
    };
    addEventListener('keydown', handler);
    return () => removeEventListener('keydown', handler);
  }, []);
  const groups = useMemo(() => NAV.reduce<Record<string, NavDef[]>>((acc, n) => { (acc[n.group] ||= []).push(n); return acc; }, {}), []);
  const current = NAV.find(n => n.to === loc.pathname) || NAV.find(n => n.to !== '/' && loc.pathname.startsWith(n.to));
  return <div className="app-shell">
    {navOpen && <button className="nav-scrim" aria-label={zh ? '关闭导航' : 'Close navigation'} onClick={() => setNavOpen(false)}/>}
    <aside className={`sidebar${navOpen ? ' open' : ''}`}>
      <div className="brand"><div className="brand-mark"><span/><span/><span/></div><div><div className="brand-name">AgentLens</div><div className="brand-sub">{zh ? '本地 AI 流量工作台' : 'LOCAL AI TRAFFIC WORKSPACE'}</div></div><button className="icon-btn sidebar-close" onClick={() => setNavOpen(false)} aria-label="Close"><Icon name="close"/></button></div>
      <nav className="nav" aria-label={zh ? '主导航' : 'Main navigation'}>
        {Object.entries(groups).map(([group, items]) => <div className="nav-group" key={group}><div className="nav-group-label">{tt(group)}</div>{items.map(n => <NavLink key={n.to} to={n.to} end={n.to === '/'} className={({ isActive }) => `nav-item${isActive ? ' active' : ''}`}><span className="nav-icon"><Icon name={n.icon}/></span><span>{tt(n.label)}</span>{n.to === '/interceptions' && pending > 0 && <span className="nav-badge">{pending}</span>}</NavLink>)}</div>)}
      </nav>
      <div className="sidebar-foot"><span className={`connection-dot${healthy === false ? ' offline' : ''}`}/><span>{healthy === false ? (zh ? '后端连接中断' : 'Backend offline') : (zh ? '本地代理运行中' : 'Local proxy online')}</span><span className="version">v1.0</span></div>
    </aside>
    <div className="main">
      <header className="topbar"><button className="icon-btn menu-button" onClick={() => setNavOpen(true)} aria-label={zh ? '打开导航' : 'Open navigation'}><Icon name="menu" size={19}/></button><div className="breadcrumb"><span>{zh ? '工作空间' : 'Workspace'}</span><Icon name="chevron" size={12}/><strong>{current ? tt(current.label) : 'AgentLens'}</strong></div><div className="spacer"/><button className="nav-search" onClick={() => setPaletteOpen(true)}><Icon name="search" size={15}/><span>{zh ? '搜索页面' : 'Navigate'}</span><kbd>Ctrl K</kbd></button><div className="topbar-divider"/><div className="lang-switch" aria-label="Language"><button className={zh ? 'active' : ''} onClick={() => setLang('zh')}>中</button><button className={!zh ? 'active' : ''} onClick={() => setLang('en')}>EN</button></div><span className={`connection-status ${healthy === false ? 'offline' : ''}`} title={healthy === false ? (zh ? '后端无法连接' : 'Backend unreachable') : (zh ? '后端已连接' : 'Backend connected')}><span className="connection-dot"/>{healthy === false ? (zh ? '离线' : 'Offline') : (zh ? '已连接' : 'Connected')}</span></header>
      <main className="content"><div className="page-heading"><div><div className="page-eyebrow">{current ? tt(current.group) : 'AgentLens'}</div><h1>{current ? tt(current.label) : 'AgentLens'}</h1>{current && <p>{current.description}</p>}</div></div><Routes><Route path="/" element={<Dashboard/>}/><Route path="/requests" element={<Requests/>}/><Route path="/requests/:id" element={<Requests/>}/><Route path="/tool-calls" element={<ToolCalls/>}/><Route path="/diff" element={<Diff/>}/><Route path="/search" element={<Search/>}/><Route path="/exports" element={<Exports/>}/><Route path="/interceptions" element={<Interceptions/>}/><Route path="/traces" element={<Traces/>}/><Route path="/sessions" element={<Sessions/>}/><Route path="/providers" element={<Providers/>}/><Route path="/models" element={<Models/>}/><Route path="/keys" element={<Keys/>}/><Route path="/projects" element={<Projects/>}/><Route path="/rules" element={<Rules/>}/><Route path="/masking" element={<Masking/>}/><Route path="/mock" element={<Mock/>}/><Route path="/replay" element={<Replay/>}/><Route path="/experiments" element={<Experiments/>}/><Route path="/lab" element={<Lab/>}/><Route path="/stress" element={<Stress/>}/><Route path="/schedules" element={<Schedules/>}/><Route path="/prompts" element={<Prompts/>}/><Route path="/analytics" element={<Analytics/>}/><Route path="/audit" element={<Audit/>}/><Route path="/budgets" element={<Budgets/>}/><Route path="/health" element={<Health/>}/><Route path="/storage" element={<Storage/>}/><Route path="/settings" element={<Settings/>}/></Routes></main>
    </div>
    {paletteOpen && <CommandPalette onClose={() => setPaletteOpen(false)}/>}
  </div>;
}
export default function App() { return <LangProvider><ToastProvider><Shell/></ToastProvider></LangProvider>; }

import { useEffect, useState } from 'react';
import { NavLink, Route, Routes, useLocation } from 'react-router-dom';
import { api } from './api';
import { ToastProvider } from './toast';
import { LangProvider, useLang } from './i18n';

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

interface NavDef {
  to: string;
  label: string;
  icon: string;
  group: string;
}

const NAV: NavDef[] = [
  { to: '/', label: 'Dashboard', icon: '◫', group: 'Overview' },
  { to: '/requests', label: 'Requests', icon: '≡', group: 'Overview' },
  { to: '/tool-calls', label: 'Tool Calls', icon: '⚒', group: 'Overview' },
  { to: '/diff', label: 'Diff', icon: '⇄', group: 'Overview' },
  { to: '/search', label: 'Search', icon: '⌕', group: 'Overview' },
  { to: '/exports', label: 'Exports', icon: '⇩', group: 'Overview' },
  { to: '/interceptions', label: 'Interceptions', icon: '⏸', group: 'Overview' },
  { to: '/traces', label: 'Traces', icon: '⋔', group: 'Overview' },
  { to: '/sessions', label: 'Sessions', icon: '⧉', group: 'Overview' },

  { to: '/providers', label: 'Providers', icon: '☁', group: 'Configuration' },
  { to: '/models', label: 'Models', icon: '◈', group: 'Configuration' },
  { to: '/keys', label: 'Local Keys', icon: '⚿', group: 'Configuration' },
  { to: '/projects', label: 'Projects', icon: '▤', group: 'Configuration' },
  { to: '/rules', label: 'Rules', icon: '⚖', group: 'Configuration' },
  { to: '/masking', label: 'Masking Rules', icon: '✱', group: 'Configuration' },

  { to: '/mock', label: 'Mock Scenarios', icon: '◐', group: 'Testing' },
  { to: '/replay', label: 'Replay', icon: '↻', group: 'Testing' },
  { to: '/experiments', label: 'Experiments', icon: '⚗', group: 'Testing' },
  { to: '/lab', label: 'Scenario Tests', icon: '✓', group: 'Testing' },
  { to: '/stress', label: 'Stress Test', icon: '⚡', group: 'Testing' },
  { to: '/schedules', label: 'Schedules', icon: '◷', group: 'Testing' },

  { to: '/prompts', label: 'Prompts', icon: '✎', group: 'Content' },

  { to: '/analytics', label: 'Analytics', icon: '▦', group: 'System' },
  { to: '/audit', label: 'Audit', icon: '✧', group: 'System' },
  { to: '/budgets', label: 'Budgets', icon: '⌁', group: 'System' },
  { to: '/health', label: 'Health', icon: '♡', group: 'System' },
  { to: '/storage', label: 'Storage', icon: '⛁', group: 'System' },
  { to: '/settings', label: 'Settings', icon: '⚙', group: 'System' },
];

// nav label -> dictionary key (label itself is the key in NAV_DICT)
const NAV_DICT: Record<string, string> = {
  Dashboard: '概览看板',
  Requests: '请求记录',
  'Tool Calls': '工具调用',
  Diff: '对比',
  Search: '检索',
  Exports: '导出',
  Interceptions: '拦截队列',
  Traces: '调用追踪',
  Sessions: '会话视图',
  Providers: '服务商',
  Models: '模型',
  'Local Keys': '本地密钥',
  Projects: '项目',
  Rules: '规则',
  'Masking Rules': '脱敏规则',
  'Mock Scenarios': '模拟场景',
  Replay: '回放',
  Experiments: '对比实验',
  'Scenario Tests': '场景测试',
  'Stress Test': '压力测试',
  Schedules: '定时任务',
  Prompts: '提示词库',
  Analytics: '数据分析',
  Audit: '审计日志',
  Budgets: '预算告警',
  Health: '健康监控',
  Storage: '存储管理',
  Settings: '设置',
  Overview: '总览',
  Configuration: '配置',
  Testing: '测试工具',
  Content: '内容',
  System: '系统',
};

const TITLES: Record<string, string> = {
  '/': 'Dashboard',
  '/requests': 'Requests',
  '/tool-calls': 'Tool Calls',
  '/diff': 'Diff',
  '/search': 'Search',
  '/exports': 'Exports',
  '/interceptions': 'Interceptions',
  '/traces': 'Traces',
  '/sessions': 'Sessions',
  '/providers': 'Providers',
  '/models': 'Models',
  '/keys': 'Local Keys',
  '/projects': 'Projects',
  '/rules': 'Rules',
  '/masking': 'Masking Rules',
  '/mock': 'Mock Scenarios',
  '/replay': 'Replay',
  '/experiments': 'Experiments',
  '/lab': 'Scenario Tests',
  '/stress': 'Stress Test',
  '/schedules': 'Schedules',
  '/prompts': 'Prompts',
  '/analytics': 'Analytics',
  '/audit': 'Audit',
  '/budgets': 'Budgets',
  '/health': 'Health',
  '/storage': 'Storage',
  '/settings': 'Settings',
};

function Shell() {
  const [pending, setPending] = useState(0);
  const [healthy, setHealthy] = useState<boolean | null>(null);
  const loc = useLocation();
  const { lang } = useLang();
  const tt = (key: string) => (lang === 'zh' ? NAV_DICT[key] ?? key : key);

  useEffect(() => {
    let alive = true;
    const tick = async () => {
      try {
        const r = await api.get<{ count: number }>('/api/v1/interceptions');
        if (alive) {
          setPending(r.count || 0);
          setHealthy(true);
        }
      } catch {
        if (alive) setHealthy(false);
      }
    };
    tick();
    const iv = setInterval(tick, 5000);
    return () => {
      alive = false;
      clearInterval(iv);
    };
  }, []);

  const groups: Record<string, NavDef[]> = {};
  for (const n of NAV) (groups[n.group] ||= []).push(n);

  const rawTitle = TITLES[loc.pathname] || 'AgentLens';
  const title = tt(rawTitle);

  return (
    <div className="app-shell">
      <aside className="sidebar">
        <div className="brand">
          <div className="brand-logo">A</div>
          <div>
            <div className="brand-name">AgentLens</div>
            <div className="brand-sub">{lang === 'zh' ? '接口观测台' : 'API Inspector'}</div>
          </div>
        </div>
        <nav className="nav">
          {Object.entries(groups).map(([group, items]) => (
            <div key={group}>
              <div className="nav-group-label">{tt(group)}</div>
              {items.map((n) => (
                <NavLink
                  key={n.to}
                  to={n.to}
                  end={n.to === '/'}
                  className={({ isActive }) => `nav-item${isActive ? ' active' : ''}`}
                >
                  <span className="nav-icon">{n.icon}</span>
                  {tt(n.label)}
                  {n.to === '/interceptions' && pending > 0 && (
                    <span className="nav-badge">{pending}</span>
                  )}
                </NavLink>
              ))}
            </div>
          ))}
        </nav>
      </aside>
      <div className="main">
        <header className="topbar">
          <h1>{title}</h1>
          <div className="spacer" />
          <span
            className={`badge ${healthy === false ? 'red' : 'green'}`}
            title={healthy === false ? (lang === 'zh' ? '后端无法连接' : 'Backend unreachable') : lang === 'zh' ? '后端已连接' : 'Backend connected'}
          >
            {healthy === false ? (lang === 'zh' ? '离线' : 'offline') : lang === 'zh' ? '已连接' : 'connected'}
          </span>
        </header>
        <main className="content">
          <Routes>
            <Route path="/" element={<Dashboard />} />
            <Route path="/requests" element={<Requests />} />
            <Route path="/requests/:id" element={<Requests />} />
            <Route path="/tool-calls" element={<ToolCalls />} />
            <Route path="/diff" element={<Diff />} />
            <Route path="/search" element={<Search />} />
            <Route path="/exports" element={<Exports />} />
            <Route path="/interceptions" element={<Interceptions />} />
            <Route path="/traces" element={<Traces />} />
            <Route path="/sessions" element={<Sessions />} />
            <Route path="/providers" element={<Providers />} />
            <Route path="/models" element={<Models />} />
            <Route path="/keys" element={<Keys />} />
            <Route path="/projects" element={<Projects />} />
            <Route path="/rules" element={<Rules />} />
            <Route path="/masking" element={<Masking />} />
            <Route path="/mock" element={<Mock />} />
            <Route path="/replay" element={<Replay />} />
            <Route path="/experiments" element={<Experiments />} />
            <Route path="/lab" element={<Lab />} />
            <Route path="/stress" element={<Stress />} />
            <Route path="/schedules" element={<Schedules />} />
            <Route path="/prompts" element={<Prompts />} />
            <Route path="/analytics" element={<Analytics />} />
            <Route path="/audit" element={<Audit />} />
            <Route path="/budgets" element={<Budgets />} />
            <Route path="/health" element={<Health />} />
            <Route path="/storage" element={<Storage />} />
            <Route path="/settings" element={<Settings />} />
          </Routes>
        </main>
      </div>
    </div>
  );
}

export default function App() {
  return (
    <LangProvider>
      <ToastProvider>
        <Shell />
      </ToastProvider>
    </LangProvider>
  );
}

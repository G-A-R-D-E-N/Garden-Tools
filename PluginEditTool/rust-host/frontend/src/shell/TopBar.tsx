import {
  useEffect,
  useMemo,
  useRef,
  useState,
  type CSSProperties,
  type KeyboardEvent as ReactKeyboardEvent,
  type RefObject,
} from 'react';
import {
  ArrowLeft,
  ArrowRight,
  ArrowUpCircle,
  ChevronDown,
  Database,
  ExternalLink,
  HelpCircle,
  LayoutGrid,
  MessageSquare,
  Moon,
  PanelRight,
  Plus,
  Search,
  Settings,
  Sun,
  X,
} from 'lucide-react';
import type { SearchHit } from '../core/backend';
import {
  filterToolItems,
  getCategoryMeta,
  getMenuItem,
  toolsByCategory,
  type TopMenuItem,
  type TopMenuItemId,
  type WorkbenchTabId,
} from './shellNav';
import { categoryAccentCss, renderToolIcon } from './toolIcons';
import ActiveFileChip from './ActiveFileChip';
import DirtyPluginsChip from './DirtyPluginsChip';
import './TopBar.css';

export type ShellTab = 'home' | WorkbenchTabId;

export interface TopBarProps {
  activeView: ShellTab;
  openTabs: readonly WorkbenchTabId[];
  settingsOpen: boolean;
  debugChecksOn: boolean;
  hasRecord: boolean;
  recordTitle: string;
  onSelectMenu: (id: TopMenuItemId) => void;
  onCloseTab: (id: WorkbenchTabId) => void;
  onCloseRecord: () => void;
  onOpenSettings: () => void;
  onOpenHelp: () => void;
  onToggleRail: () => void;
  railVisible: boolean;
  onToggleChat: () => void;
  chatVisible: boolean;
  isDark: boolean;
  onToggleTheme: () => void;
  onSearch: (query: string) => Promise<SearchHit[]>;
  onOpenHit: (hit: SearchHit) => void;
  updateAvailableVersion?: string;
  onOpenUpdates?: () => void;
  onDismissUpdate?: () => void;
  onNewWindow?: () => void;
  onNavBack?: () => void;
  onNavForward?: () => void;
  canNavBack?: boolean;
  canNavForward?: boolean;
}

type CommandChoice =
  | { kind: 'tool'; item: TopMenuItem }
  | { kind: 'record'; hit: SearchHit };

function useCommandSearch(
  { debugChecksOn, onSearch, onSelectMenu, onOpenHit }: TopBarProps,
  inputRef: RefObject<HTMLInputElement | null>,
) {
  const [query, setQuery] = useState('');
  const [results, setResults] = useState<SearchHit[] | null>(null);
  const [open, setOpen] = useState(false);
  const [active, setActive] = useState(0);

  const toolMatches = useMemo(() => {
    const q = query.trim();
    if (!q) return [];
    return filterToolItems(q, debugChecksOn).slice(0, 8);
  }, [query, debugChecksOn]);

  const choices = useMemo<CommandChoice[]>(() => [
    ...toolMatches.map((item): CommandChoice => ({ kind: 'tool', item })),
    ...(results ?? []).map((hit): CommandChoice => ({ kind: 'record', hit })),
  ], [toolMatches, results]);

  useEffect(() => {
    const q = query.trim();
    if (q.length < 2) return;
    let cancelled = false;
    const t = setTimeout(async () => {
      const hits = await onSearch(q);
      if (cancelled) return;
      setResults(hits);
      setActive(0);
    }, 300);
    return () => { cancelled = true; clearTimeout(t); };
  }, [query, onSearch]);

  const changeQuery = (v: string) => {
    setQuery(v);
    const trimmed = v.trim();
    if (!trimmed) {
      setResults(null);
      setOpen(false);
      setActive(0);
      return;
    }
    if (trimmed.length < 2) setResults(null);
    setOpen(true);
    setActive(0);
  };

  const chooseChoice = (choice: CommandChoice) => {
    if (choice.kind === 'tool') {
      onSelectMenu(choice.item.id);
    } else {
      onOpenHit(choice.hit);
    }
    changeQuery('');
    inputRef.current?.blur();
  };

  const onInputKey = (e: ReactKeyboardEvent<HTMLInputElement>) => {
    if (e.key === 'Escape') {
      setOpen(false);
      return;
    }
    if (!open || choices.length === 0) return;
    if (e.key === 'ArrowDown') {
      e.preventDefault();
      setActive(a => Math.min(a + 1, choices.length - 1));
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      setActive(a => Math.max(a - 1, 0));
    } else if (e.key === 'Enter') {
      e.preventDefault();
      chooseChoice(choices[Math.min(active, choices.length - 1)]);
    }
  };

  return { query, results, open, setOpen, active, setActive, toolMatches, changeQuery, chooseChoice, onInputKey };
}

type CommandSearchState = ReturnType<typeof useCommandSearch>;

interface LauncherProps {
  bar: TopBarProps;
  launcherRef: RefObject<HTMLDivElement | null>;
  open: boolean;
  setOpen: (next: boolean | ((open: boolean) => boolean)) => void;
}

function LauncherPopover({ bar, setOpen }: Pick<LauncherProps, 'bar' | 'setOpen'>) {
  const { activeView, openTabs, debugChecksOn, onSelectMenu, onOpenSettings } = bar;
  const categoryGroups = useMemo(() => toolsByCategory(debugChecksOn), [debugChecksOn]);
  const handleLaunchTool = (id: TopMenuItemId) => {
    setOpen(false);
    onSelectMenu(id);
  };

  return (
    <div
      className="tools-launcher-popover"
      role="dialog"
      aria-label="FO4IDE tools launcher"
    >
      <div className="tools-launcher-grid">
        {categoryGroups.map(({ category, items }) => (
          <section
            key={category.id}
            className="launcher-group"
            style={{ '--cat-accent': categoryAccentCss(category.id) } as CSSProperties}
          >
            <header className="launcher-group-head">
              <span className="launcher-group-dot" aria-hidden="true" />
              <span className="launcher-group-label">{category.label}</span>
            </header>
            <div className="launcher-group-items">
              {items.map(item => {
                const isActive = activeView === item.id;
                const isOpen = item.id !== 'home' && item.id !== 'settings' && openTabs.includes(item.id);
                return (
                  <button
                    key={item.id}
                    type="button"
                    className={`launcher-item ${isActive ? 'active' : ''}`}
                    title={item.title}
                    onClick={() => handleLaunchTool(item.id)}
                  >
                    <span className="launcher-item-icon" aria-hidden="true">
                      {renderToolIcon(item.id, 15)}
                    </span>
                    <span className="launcher-item-text">
                      <span className="launcher-item-name">
                        {item.label}
                        {isOpen && <span className="launcher-open-dot" title="Open in workbench" />}
                      </span>
                      <span className="launcher-item-desc">{item.shortDesc}</span>
                    </span>
                  </button>
                );
              })}
            </div>
          </section>
        ))}
      </div>

      <div className="tools-launcher-footer">
        <button
          type="button"
          className="launcher-footer-btn"
          onClick={() => handleLaunchTool('home')}
        >
          {renderToolIcon('home', 14)}
          <span>Open Tool Hub</span>
        </button>
        <button
          type="button"
          className="launcher-footer-btn"
          onClick={() => { setOpen(false); onOpenSettings(); }}
        >
          {renderToolIcon('settings', 14)}
          <span>Settings</span>
        </button>
      </div>
    </div>
  );
}

function TopBarLeft({ bar, launcherRef, open, setOpen }: LauncherProps) {
  return (
    <div className="topbar-left" ref={launcherRef}>
      <button
        type="button"
        className="topbar-brand-btn"
        onClick={() => { setOpen(false); bar.onSelectMenu('home'); }}
        title="FO4IDE Home Hub"
      >
        <span className="brand-mark" aria-hidden="true" />
        <span className="brand-x">FO4IDE</span>
      </button>

      <button
        type="button"
        className={`tools-launcher-btn ${open ? 'open' : ''}`}
        data-tour="tools-launcher"
        aria-expanded={open}
        aria-haspopup="dialog"
        onClick={() => setOpen(o => !o)}
      >
        <LayoutGrid size={14} strokeWidth={1.8} />
        <span>Tools</span>
        <ChevronDown size={13} className="tools-launcher-caret" />
      </button>

      {open && <LauncherPopover bar={bar} setOpen={setOpen} />}
    </div>
  );
}

function CommandResults({ search }: { search: CommandSearchState }) {
  const { query, results, active, setActive, toolMatches, chooseChoice } = search;
  return (
    <div className="command-results">
      {toolMatches.length > 0 && (
        <div className="command-section">
          <div className="command-section-label">Tools &amp; Workspaces</div>
          {toolMatches.map((item, idx) => {
            const cat = item.category === 'core' ? undefined : getCategoryMeta(item.category);
            return (
              <div
                key={`tool:${item.id}`}
                className={`command-result ${idx === active ? 'active' : ''}`}
                onMouseEnter={() => setActive(idx)}
                onMouseDown={e => { e.preventDefault(); chooseChoice({ kind: 'tool', item }); }}
                title={item.title}
              >
                <span
                  className="cr-tool-icon"
                  style={{ color: categoryAccentCss(item.category) }}
                >
                  {renderToolIcon(item.id, 14)}
                </span>
                <span className="cr-id">{item.label}</span>
                {cat && <span className="cr-type">{cat.label}</span>}
                <span className="cr-plugin">{item.shortDesc}</span>
              </div>
            );
          })}
        </div>
      )}

      {results !== null && (
        <div className="command-section">
          <div className="command-section-label">Records</div>
          {results.length === 0 ? (
            <div className="command-empty">No matching records.</div>
          ) : (
            results.map((h, i) => {
              const idx = toolMatches.length + i;
              return (
                <div
                  key={`${h.Plugin}:${h.FormKey}:${i}`}
                  className={`command-result ${idx === active ? 'active' : ''}`}
                  onMouseEnter={() => setActive(idx)}
                  onMouseDown={e => { e.preventDefault(); chooseChoice({ kind: 'record', hit: h }); }}
                  title={`${h.FormKey} - ${h.Plugin}`}
                >
                  <span className="cr-id">{h.EditorID || h.FormKey}</span>
                  <span className="cr-formkey">{h.FormKey}</span>
                  <span className="cr-type">{h.Type}</span>
                  <span className="cr-plugin">{h.Plugin}</span>
                </div>
              );
            })
          )}
        </div>
      )}

      {toolMatches.length === 0 && results === null && (
        <div className="command-empty">{query.trim().length >= 2 ? 'Searching records...' : 'Type at least 2 characters to search records...'}</div>
      )}
    </div>
  );
}

function CommandSearch({ search, inputRef, wrapRef }: {
  search: CommandSearchState;
  inputRef: RefObject<HTMLInputElement | null>;
  wrapRef: RefObject<HTMLDivElement | null>;
}) {
  const { query, open, setOpen, changeQuery, onInputKey } = search;
  const dropdownVisible = open && query.trim().length > 0;

  return (
    <div className="topbar-command" ref={wrapRef} data-tour="command-search">
      <div className="command-field">
        <Search size={14} className="command-icon" />
        <input
          ref={inputRef}
          value={query}
          placeholder="Search tools, records, fields, or formIDs..."
          onChange={e => changeQuery(e.target.value)}
          onKeyDown={onInputKey}
          onFocus={() => { if (query.trim().length > 0) setOpen(true); }}
        />
        <span className="command-kbd">Ctrl K</span>
      </div>
      {dropdownVisible && <CommandResults search={search} />}
    </div>
  );
}

function UpdatePill({ updateAvailableVersion, onOpenUpdates, onDismissUpdate }: TopBarProps) {
  return (
    <div className="topbar-update-pill" role="status">
      <button
        type="button"
        className="topbar-update-btn"
        onClick={onOpenUpdates}
        title={`Open Settings to review FO4IDE v${updateAvailableVersion}`}
      >
        <ArrowUpCircle size={13} />
        <span>Update available: {updateAvailableVersion}</span>
      </button>
      <button
        type="button"
        className="topbar-update-dismiss"
        onClick={onDismissUpdate}
        title="Dismiss update notification"
        aria-label="Dismiss update notification"
      >
        <X size={12} />
      </button>
    </div>
  );
}

function TopBarTools(props: TopBarProps) {
  const {
    settingsOpen, onOpenSettings, onOpenHelp, onToggleRail, railVisible, onToggleChat, chatVisible,
    isDark, onToggleTheme, updateAvailableVersion, onNewWindow,
  } = props;
  return (
    <div className="topbar-tools">
      <DirtyPluginsChip />
      <ActiveFileChip />
      {updateAvailableVersion && <UpdatePill {...props} />}
      {onNewWindow && (
        <button
          type="button"
          className="tool-btn"
          onClick={onNewWindow}
          title="Open a new FO4IDE window (for another monitor)"
          aria-label="New Window"
        >
          <ExternalLink size={16} strokeWidth={1.65} />
        </button>
      )}
      <button
        type="button"
        className="tool-btn"
        onClick={onToggleTheme}
        title={isDark ? 'Switch to light mode' : 'Switch to dark mode'}
        aria-label={isDark ? 'Switch to light mode' : 'Switch to dark mode'}
      >
        {isDark ? <Sun size={16} strokeWidth={1.65} /> : <Moon size={16} strokeWidth={1.65} />}
      </button>
      <button
        type="button"
        className={`tool-btn ${settingsOpen ? 'on' : ''}`}
        data-tour="settings-btn"
        onClick={onOpenSettings}
        title="Settings"
        aria-label="Open Settings"
      >
        <Settings size={16} strokeWidth={1.65} />
      </button>
      <button
        type="button"
        className={`tool-btn ${railVisible ? 'on' : ''}`}
        onClick={onToggleRail}
        title="Toggle detail rail"
        aria-label="Toggle detail rail"
      >
        <PanelRight size={16} strokeWidth={1.65} />
      </button>
      <button
        type="button"
        className="tool-btn"
        onClick={onOpenHelp}
        title="Help & shortcuts"
        aria-label="Help"
      >
        <HelpCircle size={16} strokeWidth={1.65} />
      </button>
      <button
        type="button"
        className={`tool-btn ${chatVisible ? 'on' : ''}`}
        onClick={onToggleChat}
        title="Toggle assistant"
        aria-label="Toggle assistant"
      >
        <MessageSquare size={16} strokeWidth={1.65} />
      </button>
    </div>
  );
}

function WorkbenchTabs({ bar, onToggleLauncher }: { bar: TopBarProps; onToggleLauncher: () => void }) {
  const { activeView, openTabs, onSelectMenu, onCloseTab } = bar;
  const tabRefs = useRef<Array<HTMLButtonElement | null>>([]);

  const tabCount = 1 + openTabs.length;
  const onTabKeyDown = (e: ReactKeyboardEvent<HTMLButtonElement>, index: number) => {
    if (tabCount <= 0) return;
    let next = -1;
    if (e.key === 'ArrowRight') next = (index + 1) % tabCount;
    else if (e.key === 'ArrowLeft') next = (index - 1 + tabCount) % tabCount;
    else if (e.key === 'Home') next = 0;
    else if (e.key === 'End') next = tabCount - 1;
    if (next >= 0) {
      e.preventDefault();
      tabRefs.current[next]?.focus();
    }
  };

  return (
    <nav className="workbench-tabs" aria-label="FO4IDE workspaces">
      <button
        ref={el => { tabRefs.current[0] = el; }}
        type="button"
        className={`workbench-tab workbench-tab-home ${activeView === 'home' ? 'active' : ''}`}
        aria-pressed={activeView === 'home'}
        title="FO4IDE Home dashboard and workspace launcher"
        onClick={() => onSelectMenu('home')}
        onKeyDown={e => onTabKeyDown(e, 0)}
      >
        <span className="workbench-tab-icon" aria-hidden="true">
          {renderToolIcon('home', 13)}
        </span>
        <span className="workbench-tab-label">Home</span>
      </button>

      {openTabs.map((tabId, idx) => {
        const item = getMenuItem(tabId);
        if (!item) return null;
        const isActive = activeView === tabId;
        return (
          <div
            key={tabId}
            className={`workbench-tab-wrap ${isActive ? 'active' : ''}`}
            style={{ '--cat-accent': categoryAccentCss(item.category) } as CSSProperties}
          >
            <button
              ref={el => { tabRefs.current[idx + 1] = el; }}
              type="button"
              className={`workbench-tab ${isActive ? 'active' : ''}`}
              data-tour={`tab-${tabId}`}
              aria-pressed={isActive}
              title={item.title}
              onClick={() => onSelectMenu(tabId)}
              onKeyDown={e => onTabKeyDown(e, idx + 1)}
            >
              <span className="workbench-tab-icon" aria-hidden="true">
                {renderToolIcon(tabId, 13)}
              </span>
              <span className="workbench-tab-label">{item.label}</span>
            </button>
            <button
              type="button"
              className="workbench-tab-close"
              aria-label={`Close ${item.label}`}
              title={`Close ${item.label}`}
              onClick={() => onCloseTab(tabId)}
            >
              <X size={11} />
            </button>
          </div>
        );
      })}

      <button
        type="button"
        className="workbench-add-btn"
        aria-label="Open tool launcher"
        title="Open tool in a new tab"
        onClick={onToggleLauncher}
      >
        <Plus size={14} />
      </button>
    </nav>
  );
}

function HistoryNav({ onNavBack, onNavForward, canNavBack, canNavForward }: TopBarProps) {
  if (!onNavBack || !onNavForward) return null;
  return (
    <div className="topbar-nav">
      <button type="button" className="workbench-add-btn" aria-label="Back to the previous record"
        title="Back (Alt+Left)" disabled={!canNavBack} onClick={onNavBack}>
        <ArrowLeft size={14} />
      </button>
      <button type="button" className="workbench-add-btn" aria-label="Forward to the next record"
        title="Forward (Alt+Right)" disabled={!canNavForward} onClick={onNavForward}>
        <ArrowRight size={14} />
      </button>
    </div>
  );
}

function ActiveRecordTab({ activeView, recordTitle, onSelectMenu, onCloseRecord }: TopBarProps) {
  return (
    <div className="topbar-active-record">
      <button
        type="button"
        className={`top-tab ${activeView === 'records' ? 'active' : ''}`}
        onClick={() => onSelectMenu('records')}
        title={`Active record: ${recordTitle || 'Record Viewer'}`}
      >
        <Database size={13} color="var(--accent-info)" />
        <span className="top-tab-label">{recordTitle || 'Record Viewer'}</span>
        <span
          className="top-tab-close"
          role="button"
          title="Close active record"
          aria-label="Close active record"
          onClick={e => { e.stopPropagation(); onCloseRecord(); }}
        >
          <X size={12} />
        </span>
      </button>
    </div>
  );
}

export default function TopBar(props: TopBarProps) {
  const [launcherOpen, setLauncherOpen] = useState(false);
  const inputRef = useRef<HTMLInputElement>(null);
  const wrapRef = useRef<HTMLDivElement>(null);
  const launcherRef = useRef<HTMLDivElement>(null);
  const search = useCommandSearch(props, inputRef);
  const { setOpen } = search;

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 'k') {
        e.preventDefault();
        setLauncherOpen(false);
        inputRef.current?.focus();
        inputRef.current?.select();
      } else if (e.key === 'Escape') {
        setLauncherOpen(false);
      }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, []);

  useEffect(() => {
    const onClick = (e: MouseEvent) => {
      const target = e.target as Node;
      if (wrapRef.current && !wrapRef.current.contains(target)) setOpen(false);
      if (launcherRef.current && !launcherRef.current.contains(target)) setLauncherOpen(false);
    };
    window.addEventListener('mousedown', onClick);
    return () => window.removeEventListener('mousedown', onClick);
  }, [setOpen]);

  return (
    <header className="topbar-shell">
      <div className="topbar">
        <TopBarLeft bar={props} launcherRef={launcherRef} open={launcherOpen} setOpen={setLauncherOpen} />
        <CommandSearch search={search} inputRef={inputRef} wrapRef={wrapRef} />
        <TopBarTools {...props} />
      </div>

      <div className="workbench-tabs-bar">
        <WorkbenchTabs bar={props} onToggleLauncher={() => setLauncherOpen(o => !o)} />
        <HistoryNav {...props} />
        {props.hasRecord && <ActiveRecordTab {...props} />}
      </div>
    </header>
  );
}

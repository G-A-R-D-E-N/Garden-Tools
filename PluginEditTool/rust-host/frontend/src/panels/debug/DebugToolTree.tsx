import { Play, X, ChevronDown, ChevronRight, Search } from 'lucide-react';
import { filterGroups, runVerdict, type RunRecord, type ToolGroup, type ToolInfo } from './debugTools';
import { RunDot } from './DebugToolsComponents';
import { ToolBadges } from './DebugToolViews';
import type { SuiteRunner } from './useDebugRuns';
import type { useToolTree } from './useToolTree';

interface Props {
  view: ReturnType<typeof useToolTree>;
  groups: ToolGroup[];
  tools: ToolInfo[];
  history: RunRecord[];
  suite: SuiteRunner;
  hostOk: boolean;
  listed: boolean;
  onOpen: (toolId: string) => void;
}

interface GroupProps extends Pick<Props, 'view' | 'groups' | 'history' | 'suite' | 'onOpen'> {
  group: ToolGroup;
}

function TreeGroup({ group, view, groups, history, suite, onOpen }: GroupProps) {
  const open = view.query.trim() !== '' || view.closed[group.id] !== true;
  return (
    <div className="dbg-group">
      <div className="dt-group-head">
        <button className="dt-group-toggle" aria-expanded={open} aria-label={`Group ${group.title}`}
                onClick={() => view.setClosed(prev => ({ ...prev, [group.id]: open }))}>
          {open ? <ChevronDown size={14} /> : <ChevronRight size={14} />}
          <span className="dbg-group-title">{group.title}</span>
        </button>
        <button className="sidebar-action-btn" aria-label={`Run suite ${group.title}`} disabled={suite.busy}
                title="Run the read-only tools of this group one after another"
                onClick={() => void suite.runSuite(group.title, groups.find(entry => entry.id === group.id)?.tools ?? [])}>
          Suite
        </button>
      </div>
      {open && group.tools.map(tool => {
        const last = history.find(run => run.toolId === tool.id) ?? null;
        return (
          <button key={tool.id} className={`dt-tree-item${tool.id === view.selectedId ? ' selected' : ''}`}
                  aria-current={tool.id === view.selectedId} onClick={() => onOpen(tool.id)}>
            <RunDot verdict={last ? runVerdict(last) : null} />
            <span className="dt-tree-title">{tool.title}</span>
            <ToolBadges tool={tool} />
          </button>
        );
      })}
    </div>
  );
}

export function DebugToolTree({ view, groups, tools, history, suite, hostOk, listed, onOpen }: Props) {
  const { query, setQuery } = view;
  const shown = filterGroups(groups, query);
  const filtering = query.trim() !== '';
  return (
    <div className="dt-left" role="navigation" aria-label="Tool tree">
      <div className="dt-search">
        <Search size={13} />
        <input aria-label="Filter tools" placeholder="Filter tools" value={query} onChange={e => setQuery(e.target.value)} />
        {filtering && <button className="dbg-close" aria-label="Clear filter" onClick={() => setQuery('')}><X size={12} /></button>}
      </div>
      <div className="dt-suite-bar">
        <div className="dt-suite-controls">
          <button className="sidebar-action-btn" aria-label="Run suite all" disabled={suite.busy || !hostOk || tools.length === 0}
                  title="Run every read-only tool one after another" onClick={() => void suite.runSuite('all read-only tools', tools)}>
            <Play size={12} /> Run all read-only tools
          </button>
          <label className="dt-expensive-toggle">
            <input type="checkbox" checked={suite.includeExpensive} onChange={e => suite.setIncludeExpensive(e.target.checked)} />
            Include expensive tools
          </label>
        </div>
        <div className="dt-suite-note dbg-meta">
          Write round-trip tools run separately because each needs a chosen scratch output folder.
        </div>
      </div>
      {shown.map(group => (
        <TreeGroup key={group.id} group={group} view={view} groups={groups} history={history} suite={suite} onOpen={onOpen} />
      ))}
      {hostOk && listed && tools.length === 0 && <div className="dbg-hint">The host lists no tools.</div>}
      {tools.length > 0 && shown.length === 0 && <div className="dbg-hint">No tools match the filter.</div>}
    </div>
  );
}

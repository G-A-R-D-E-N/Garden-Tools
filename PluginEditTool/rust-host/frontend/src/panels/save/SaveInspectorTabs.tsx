import { useMemo, useState } from 'react';
import { Search } from 'lucide-react';
import type { SaveAnalysis } from '../../core/hosts/save';
import { compileSearchMatcher } from './saveClient';
import type { InspectorTab } from './saveClient';
import { ChangeFormsTable, GlobalsTable, PluginsTable, ScriptsTable, ThreadsTable } from './SaveInspectorTables';

interface SaveInspectorTabsProps {
  analysis: SaveAnalysis;
  activeTab: InspectorTab;
  onTabChange: (tab: InspectorTab) => void;
  terminatedThreadIds: Set<number>;
  onToggleTerminateThread: (threadId: number) => void;
  onTerminateThreadNow: (threadId: number) => void;
  editedGlobals: Record<number, string>;
  onEditGlobal: (formId: number, rawValue: string) => void;
  onResetGlobal: (formId: number) => void;
  busy: boolean;
}

function listCount(analysis: SaveAnalysis, section: string, total: number, listed: number) {
  return analysis.unavailableSections?.includes(section) ? total : listed;
}

export default function SaveInspectorTabs({
  analysis,
  activeTab,
  onTabChange,
  terminatedThreadIds,
  onToggleTerminateThread,
  onTerminateThreadNow,
  editedGlobals,
  onEditGlobal,
  onResetGlobal,
  busy,
}: SaveInspectorTabsProps) {
  const [searchQuery, setSearchQuery] = useState('');
  const [useRegex, setUseRegex] = useState(false);
  const [issuesOnly, setIssuesOnly] = useState(false);

  const matcher = useMemo(
    () => compileSearchMatcher(searchQuery, useRegex),
    [searchQuery, useRegex],
  );

  const scripts = Array.isArray(analysis.scripts) ? analysis.scripts : [];
  const activeThreads = Array.isArray(analysis.activeThreads) ? analysis.activeThreads : [];
  const globals = Array.isArray(analysis.globals) ? analysis.globals : [];
  const plugins = Array.isArray(analysis.plugins) ? analysis.plugins : [];
  const changeForms = Array.isArray(analysis.changeForms) ? analysis.changeForms : [];

  const filter = { matcher, issuesOnly };
  const unlisted = analysis.unavailableSections?.includes(activeTab === 'threads' ? 'activeThreads' : activeTab);
  const shownTab = unlisted ? null : activeTab;

  const tabs: Array<{ id: InspectorTab; label: string; count: number }> = [
    { id: 'scripts', label: 'Scripts', count: listCount(analysis, 'scripts', analysis.health.scriptDefCount, scripts.length) },
    { id: 'threads', label: 'Active Threads', count: listCount(analysis, 'activeThreads', analysis.health.activeThreadCount, activeThreads.length) },
    { id: 'globals', label: 'Globals', count: listCount(analysis, 'globals', analysis.health.globalVariableCount, globals.length) },
    { id: 'plugins', label: 'Plugins', count: plugins.length },
    { id: 'changeForms', label: 'ChangeForms', count: analysis.health.changeFormCount ?? 0 },
  ];

  return (
    <section className="save-inspector" aria-label="Save inspector">
      <div className="save-inspector-header">
        <div className="save-tab-strip" role="tablist">
          {tabs.map((tab) => (
            <button
              key={tab.id}
              type="button"
              role="tab"
              aria-selected={activeTab === tab.id}
              className={`save-tab-btn ${activeTab === tab.id ? 'save-tab-active' : ''}`}
              onClick={() => onTabChange(tab.id)}
            >
              <span>{tab.label}</span>
              <span className="save-tab-count">{tab.count.toLocaleString()}</span>
            </button>
          ))}
        </div>

        <div className="save-search-bar">
          <div className="save-search-input-wrap">
            <Search size={14} className="save-search-icon" />
            <input
              type="text"
              className="save-search-input"
              placeholder={useRegex ? 'Filter by regex...' : 'Search current tab...'}
              aria-label="Search save inspector"
              value={searchQuery}
              onChange={(event) => setSearchQuery(event.target.value)}
            />
          </div>
          <label className="save-inline-toggle" title="Use regular expression search">
            <input
              type="checkbox"
              checked={useRegex}
              onChange={(event) => setUseRegex(event.target.checked)}
            />
            <span>Regex</span>
          </label>
          <label className="save-inline-toggle" title="Show only flagged or modified entries">
            <input
              type="checkbox"
              checked={issuesOnly}
              onChange={(event) => setIssuesOnly(event.target.checked)}
            />
            <span>Flagged only</span>
          </label>
        </div>
      </div>

      {matcher.error && (
        <div className="save-inline-error" role="alert">
          Invalid regex: {matcher.error}
        </div>
      )}

      <div className="save-table-wrap">
        {unlisted && <div className="save-empty-cell">This list is not available from the save reader on this host.</div>}

        {shownTab === 'scripts' && <ScriptsTable scripts={scripts} filter={filter} />}

        {shownTab === 'threads' && (
          <ThreadsTable activeThreads={activeThreads} matcher={matcher}
            controls={{ terminatedThreadIds, onToggleTerminateThread, onTerminateThreadNow, busy }} />
        )}

        {shownTab === 'globals' && (
          <GlobalsTable globals={globals} filter={filter} controls={{ editedGlobals, onEditGlobal, onResetGlobal, busy }} />
        )}

        {shownTab === 'plugins' && <PluginsTable analysis={analysis} plugins={plugins} filter={filter} />}

        {shownTab === 'changeForms' && <ChangeFormsTable analysis={analysis} changeForms={changeForms} filter={filter} />}
      </div>
    </section>
  );
}

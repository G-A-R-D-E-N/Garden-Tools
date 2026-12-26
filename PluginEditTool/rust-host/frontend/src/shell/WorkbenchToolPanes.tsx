import CrashLogPanel from '../panels/diagnostics/CrashLogPanel';
import PapyrusLogPanel from '../panels/diagnostics/PapyrusLogPanel';
import BlueprintPanel from '../Blueprint/BlueprintPanel';
import SaveCleanerPanel from '../panels/save/SaveCleanerPanel';
import DebugChecksPanel from '../panels/debug/DebugChecksPanel';
import DebugToolsPanel from '../panels/debug/DebugToolsPanel';
import EditorsHome from '../Editors/EditorsHome';
import TutorialPanel from '../tutorial/TutorialPanel';
import CreationsPanel from '../panels/creations/CreationsPanel';
import type { PaneRenderer } from './WorkbenchPaneTypes';

export const TOOL_PANE_RENDERERS = {
  'save-cleaner': () => <SaveCleanerPanel />,
  'debug-tools': p => (
    <DebugToolsPanel
      onClose={() => p.onCloseTab('debug-tools')}
      onOpenChecks={p.debugChecksOn ? () => p.onSelectMenu('debug-checks') : undefined}
      openTabs={p.openTabs}
      mcpFeed={p.mcpFeed}
      mcpActive={p.mcpActive}
    />
  ),
  'crash-log': p => (
    <CrashLogPanel
      onClose={() => p.onCloseTab('crash-log')}
      onOpenRecord={(formKey, plugin) => { void p.onOpenByFormKey(formKey, plugin); }}
      onOpenMesh={nifPath => { localStorage.setItem('nif.nifPath', nifPath); p.setNifRequest({ path: nifPath }); p.onSelectMenu('nif'); }}
    />
  ),
  blueprint: p => <BlueprintPanel onClose={() => p.onCloseTab('blueprint')} />,
  creations: p => <CreationsPanel onClose={() => p.onCloseTab('creations')} />,
  'papyrus-log': p => <PapyrusLogPanel onClose={() => p.onCloseTab('papyrus-log')} />,
  'debug-checks': p => <DebugChecksPanel onClose={() => p.onCloseTab('debug-checks')} />,
  editors: p => <EditorsHome envLoads={p.envLoads} onClose={() => p.onCloseTab('editors')} />,
  tutorial: p => <TutorialPanel key={p.lessonRequest?.n ?? 0} initialLessonId={p.lessonRequest?.id} onShowMe={p.onStartShowMe} />,
} satisfies Record<string, PaneRenderer>;

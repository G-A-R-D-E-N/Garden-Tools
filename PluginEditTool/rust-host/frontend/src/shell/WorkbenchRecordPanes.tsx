import PapyrusPanel from '../panels/papyrus/PapyrusPanel';
import ModExportPanel from '../panels/export/ModExportPanel';
import LocalizationPanel from '../panels/record/LocalizationPanel';
import InnrPanel from '../panels/innr/InnrPanel';
import ItemSorterPanel from '../panels/itemsorter/ItemSorterPanel';
import FomodPanel from '../panels/fomod/FomodPanel';
import ModManagerPanel from '../panels/mods/ModManagerPanel';
import ModProjectPanel from '../panels/modproject/ModProjectPanel';
import LoadOrderHealthPanel from '../panels/loadorder/LoadOrderHealthPanel';
import ApplyScriptPanel from '../panels/applyscript/ApplyScriptPanel';
import LoadOrderReportPanel from '../panels/loadorder/LoadOrderReportPanel';
import PatchRulesPanel from '../panels/patchrules/PatchRulesPanel';
import ModGroupsPanel from '../panels/plugin/ModGroupsPanel';
import PatchToolsPanel from '../panels/plugin/PatchToolsPanel';
import PatcherIniPanel from '../panels/patcherini/PatcherIniPanel';
import RecordsWorkspace from './RecordsWorkspace';
import type { PaneRenderer } from './WorkbenchPaneTypes';

export const RECORD_PANE_RENDERERS = {
  records: p => <RecordsWorkspace {...p.recordsProps} />,
  papyrus: p => <PapyrusPanel onClose={() => p.onCloseTab('papyrus')} />,
  'mod-export': p => <ModExportPanel onClose={() => p.onCloseTab('mod-export')} />,
  localization: p => <LocalizationPanel onClose={() => p.onCloseTab('localization')} />,
  innr: p => <InnrPanel onClose={() => p.onCloseTab('innr')} />,
  'item-sorter': p => <ItemSorterPanel onClose={() => p.onCloseTab('item-sorter')} />,
  fomod: p => <FomodPanel onClose={() => p.onCloseTab('fomod')} />,
  'mod-manager': p => <ModManagerPanel onClose={() => p.onCloseTab('mod-manager')} />,
  'mod-project': p => <ModProjectPanel onClose={() => p.onCloseTab('mod-project')} />,
  'load-order-report': p => <LoadOrderReportPanel onClose={() => p.onCloseTab('load-order-report')} />,
  'load-order-health': p => <LoadOrderHealthPanel onClose={() => p.onCloseTab('load-order-health')} />,
  'mod-groups': p => <ModGroupsPanel onClose={() => p.onCloseTab('mod-groups')} />,
  'patch-tools': p => <PatchToolsPanel onClose={() => p.onCloseTab('patch-tools')} />,
  'apply-script': p => <ApplyScriptPanel onClose={() => p.onCloseTab('apply-script')} />,
  'patch-rules': p => <PatchRulesPanel onClose={() => p.onCloseTab('patch-rules')} />,
  'patcher-ini': p => <PatcherIniPanel onClose={() => p.onCloseTab('patcher-ini')} />,
} satisfies Record<string, PaneRenderer>;

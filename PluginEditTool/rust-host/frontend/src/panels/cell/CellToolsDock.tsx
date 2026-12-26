import type { ReactNode } from 'react';
import { AlertTriangle, Info, Layers, List, ScrollText } from 'lucide-react';
import type {
  CellHost, CellPlacedReference, CellPropertiesResult, CellPropertyChanges, CellReferencesResult,
} from '../../core/backend';
import type { CellPlacementApi, CellTextureStats } from './viewport/CellViewport';
import CellLogPane from './status/CellLogPane';
import type { LogSeverity } from './status/cellLog';
import CellPropertiesPanel, { CellLayersPanel } from './edit/CellPropertiesPanel';
import CellRecordLayers from './edit/CellRecordLayers';
import { unsupportedPlacedEdit } from '../../core/unportedMethods';
import CellReferenceList from './edit/CellReferenceList';
import type { CellLayerState } from './edit/useCellLayers';
import CellDetailTabs from './CellDetailTabs';
import CellToolsPanel from './tools/CellToolsPanel';
import type { DetailTab } from './cellDetailTab';
import type { LightingSettings } from './viewport/cellLighting';
import type { CellSkyData } from './viewport/cellSky';
import CellSkyPanel from './edit/CellSkyPanel';
import { SelectedSummary } from './references/ReferenceInspector';
import { CELL_VIEW_HOTKEYS } from '../../util/cellViewKeys';

export interface CellToolsDockProps {
  sidebarTab: 'info' | 'layers' | 'refs' | 'log';
  setSidebarTab: (tab: 'info' | 'layers' | 'refs' | 'log') => void;
  log: string[];
  onClearLog: () => void;
  unseen: LogSeverity | null;
  clearUnseen: () => void;
  result: CellReferencesResult | null;
  loadedWorldspace: string | null;
  references: CellPlacedReference[];
  failedModelCount: number;
  detailTab: DetailTab;
  selectDetailTab: (tab: DetailTab) => void;
  cellProps: CellPropertiesResult | null;
  editCellProperties: (changes: CellPropertyChanges) => Promise<string | null>;
  moveCellGrid: (gridX: number, gridY: number) => Promise<string | null>;
  landElement: ReactNode;
  landLoadError: string | null;
  landLoaded: boolean;
  landscapeElement: ReactNode;
  worldElement: ReactNode;
  worldSettled: boolean;
  cell: CellHost | undefined;
  patchPlugin: string;
  selected: CellPlacedReference | null;
  editSelected: (label: string, from: string | null, act: (c: CellHost, patch: string, sessionId?: number | null) => Promise<string | null>) => Promise<boolean>;
  appendLog: (line: string) => void;
  placementApiRef: React.MutableRefObject<CellPlacementApi | null>;
  texStats: CellTextureStats | null;
  hiddenRefsSize: number;
  canUndoVis: boolean;
  canRedoVis: boolean;
  onUndoVis: () => void;
  onRedoVis: () => void;
  onUnhideAll: () => void;
  typeGroups: [string, number][];
  hiddenTypes: ReadonlySet<string>;
  onToggleType: (type: string) => void;
  onShowAllTypes: () => void;
  lightSettings: LightingSettings;
  onLightSettingsChange: (next: LightingSettings) => void;
  skyData: CellSkyData | null;
  layers: CellLayerState;
  onCreateLayer: (editorId: string) => Promise<string | null>;
  onAssignLayer: (layer: string | null) => Promise<void>;
  onPickReference: (ref: CellPlacedReference | null) => void;
  inspectorOpen: boolean;
  onShowInspector: () => void;
  relationsElement: ReactNode;
}

function CellToolsTabs({ p }: { p: CellToolsDockProps }) {
  return (
    <div className="cell-sidebar-tabs">
      <button className={`cell-sidebar-tab${p.sidebarTab === 'info' ? ' active' : ''}`} onClick={() => p.setSidebarTab('info')}>
        <Info size={13} /> Info
      </button>
      <button className={`cell-sidebar-tab${p.sidebarTab === 'layers' ? ' active' : ''}`} onClick={() => p.setSidebarTab('layers')}>
        <Layers size={13} /> Layers
      </button>
      <button className={`cell-sidebar-tab${p.sidebarTab === 'refs' ? ' active' : ''}`} onClick={() => p.setSidebarTab('refs')}>
        <List size={13} /> Refs
      </button>
      <button
        className={`cell-sidebar-tab${p.sidebarTab === 'log' ? ' active' : ''}`}
        onClick={() => { p.setSidebarTab('log'); p.clearUnseen(); }}
      >
        <ScrollText size={13} /> Log ({p.log.length})
        {p.unseen && <span className={`cell-sidebar-tab-dot ${p.unseen}`} title={p.unseen === 'error' ? 'Something failed' : 'Something needs attention'} />}
      </button>
    </div>
  );
}

function CellInfoSummary({ p }: { p: CellToolsDockProps }) {
  return (
    <>
      {p.result ? (
        <div className="cell-stats">
          <div className="cell-stat"><span>Cell</span><strong>{p.result.cellEditorId || p.result.cellFormKey}</strong></div>
          {p.result.cellName && <div className="cell-stat"><span>Name</span><strong>{p.result.cellName}</strong></div>}
          {p.loadedWorldspace && <div className="cell-stat"><span>Worldspace</span><strong>{p.loadedWorldspace}</strong></div>}
          <div className="cell-stat"><span>Interior</span><strong>{p.result.interior ? 'Yes' : 'No'}</strong></div>
          <div className="cell-stat"><span>References</span><strong>{p.result.referenceCount ?? p.references.length}</strong></div>
          <div className="cell-stat"><span>With model</span><strong>{p.result.withModelCount ?? 0}</strong></div>
          {p.failedModelCount > 0 && (
            <div className="cell-stat cell-stat-warn"><span>Meshes unavailable</span><strong>{p.failedModelCount}</strong></div>
          )}
        </div>
      ) : (
        <div className="cell-suggest-empty">Load a cell to inspect its properties, terrain, worldspace, and layers.</div>
      )}
    </>
  );
}

function CellTerrainContent({ p }: { p: CellToolsDockProps }) {
  return (
    <>
      {p.landElement
        ?? <div className="cell-suggest-empty">{p.landLoadError ?? (p.landLoaded ? 'This cell has no terrain.' : 'Loading terrain…')}</div>}
      {p.landElement && p.landLoadError && <div className="papyrus-warn">{p.landLoadError}</div>}
      {p.landElement && p.landscapeElement}
    </>
  );
}

function CellWorldContent({ p }: { p: CellToolsDockProps }) {
  return (
    <>
      {p.worldElement ?? <div className="cell-suggest-empty">{p.worldSettled ? 'This cell is not in a worldspace.' : 'Loading worldspace…'}</div>}
    </>
  );
}

function CellTextureWarning({ p }: { p: CellToolsDockProps }) {
  if (!(p.texStats && (p.texStats.resolveFail > 0 || p.texStats.decodeFail > 0))) return null;
  return (
    <div className="cell-hidden-bar" title={p.texStats.firstFailure ?? undefined}>
      <span>
        <AlertTriangle size={12} /> {p.texStats.resolveFail + p.texStats.decodeFail} texture
        {p.texStats.resolveFail + p.texStats.decodeFail === 1 ? '' : 's'} missing
        {p.texStats.ok > 0 ? ` (${p.texStats.ok} loaded)` : ''}
      </span>
      <div className="cell-hidden-actions">
        <button className="papyrus-copy" onClick={() => p.setSidebarTab('log')}>Details</button>
      </div>
    </div>
  );
}

function CellHiddenBar({ p }: { p: CellToolsDockProps }) {
  if (!(p.hiddenRefsSize > 0 || p.canUndoVis || p.canRedoVis)) return null;
  return (
    <div className="cell-hidden-bar">
      <span>{p.hiddenRefsSize > 0 ? `${p.hiddenRefsSize} mesh${p.hiddenRefsSize === 1 ? '' : 'es'} hidden` : ''}</span>
      <div className="cell-hidden-actions">
        <button className="papyrus-copy" onClick={p.onUndoVis} disabled={!p.canUndoVis} title="Undo last hide/show">
          Undo
        </button>
        <button className="papyrus-copy" onClick={p.onRedoVis} disabled={!p.canRedoVis} title="Redo last hide/show">
          Redo
        </button>
        {p.hiddenRefsSize > 0 && <button className="papyrus-copy" onClick={p.onUnhideAll}>Unhide all <kbd>Alt+Shift+1</kbd></button>}
      </div>
    </div>
  );
}

function CellViewLegend() {
  return (
    <>
      <div className="cell-legend">
        <div><span className="cell-swatch cell-swatch-mesh" /> resolved mesh</div>
        <div><span className="cell-swatch cell-swatch-nomodel" /> no model (actor/trap)</div>
        <div><span className="cell-swatch cell-swatch-failed" /> mesh unavailable</div>
      </div>
      <div className="cell-hotkeys">
        {CELL_VIEW_HOTKEYS.map(h => <div key={h.keys}><kbd>{h.keys}</kbd> {h.action}</div>)}
      </div>
      <div className="nif-view-hint">Drag to orbit · scroll to zoom · right-drag to pan · Shift+drag to box select</div>
    </>
  );
}

function CellInfoPane({ p }: { p: CellToolsDockProps }) {
  return (
    <div className="cell-sidebar-pane">
      <CellInfoSummary p={p} />

      {p.result && <CellDetailTabs active={p.detailTab} onSelect={p.selectDetailTab} />}
      {p.detailTab === 'cell' && p.cellProps && (
        <CellPropertiesPanel properties={p.cellProps} onEdit={p.editCellProperties} onMoveGrid={p.moveCellGrid} />
      )}
      {p.result && p.detailTab === 'terrain' && <CellTerrainContent p={p} />}
      {p.result && p.detailTab === 'world' && <CellWorldContent p={p} />}
      {p.result && p.detailTab === 'tools' && (
        <CellToolsPanel host={p.cell} cellKey={p.result.cellFormKey} plugin={p.patchPlugin || undefined} selected={p.selected} patchPlugin={p.patchPlugin} edit={p.editSelected} appendLog={p.appendLog} placement={p.placementApiRef} />
      )}
      <CellTextureWarning p={p} />
      <CellHiddenBar p={p} />
      {p.detailTab === 'view' && <CellViewLegend />}
    </div>
  );
}

function CellLayersPane({ p }: { p: CellToolsDockProps }) {
  return (
    <div className="cell-sidebar-pane">
      <CellLayersPanel typeGroups={p.typeGroups} hiddenTypes={p.hiddenTypes} onToggleType={p.onToggleType} onShowAllTypes={p.onShowAllTypes} settings={p.lightSettings} onSettingsChange={p.onLightSettingsChange} />
      <CellSkyPanel data={p.skyData} interior={p.result?.interior === true} settings={p.lightSettings} onSettingsChange={p.onLightSettingsChange} />
      {!unsupportedPlacedEdit({ layer: null }) && (
        <CellRecordLayers state={p.layers} selected={p.selected} onCreate={p.onCreateLayer} onAssign={p.onAssignLayer} />
      )}
    </div>
  );
}

function CellRefsPane({ p }: { p: CellToolsDockProps }) {
  return (
    <div className="cell-sidebar-pane">
      <CellReferenceList references={p.references} selectedKey={p.selected?.formKey ?? null} onSelect={p.onPickReference} />
    </div>
  );
}

export function CellToolsDock(p: CellToolsDockProps) {
  return (
    <div className="papyrus-form cell-sidebar cell-tools-dock">
      <CellToolsTabs p={p} />
      {p.sidebarTab === 'info' && <CellInfoPane p={p} />}
      {p.sidebarTab === 'layers' && <CellLayersPane p={p} />}
      {p.sidebarTab === 'refs' && <CellRefsPane p={p} />}
      {p.sidebarTab === 'log' && <CellLogPane log={p.log} onClear={p.onClearLog} />}
      {p.selected && <SelectedSummary reference={p.selected} open={p.inspectorOpen} onShow={p.onShowInspector} />}
      {p.relationsElement}
    </div>
  );
}

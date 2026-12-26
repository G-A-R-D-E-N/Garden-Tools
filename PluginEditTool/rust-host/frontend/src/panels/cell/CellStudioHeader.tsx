import { AppWindow, Boxes, ExternalLink, Package, PanelLeft, PanelRight, PanelTopClose, Route, X } from 'lucide-react';
import type { CellReferencesResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import CellPatchPicker from './patch/CellPatchPicker';
import { buildCellWindowUrl } from '../../popout/cellPopoutProtocol';
import { nextWindowNumber, openPopoutWindow } from '../../popout/popoutWindow';

type Toggle = { open: boolean; toggle: () => void };

function ActiveCellPill({ result, worldspace, referenceCount }: {
  result: CellReferencesResult; worldspace: string | null; referenceCount: number;
}) {
  return (
    <span className="cell-active-pill" title={result.cellFormKey}>
      <strong>{`Active: ${result.cellEditorId || result.cellFormKey}`}</strong>
      {result.cellName && <span className="cell-active-name">"{result.cellName}"</span>}
      <span className="cell-active-meta">
        {result.interior ? 'Interior' : (worldspace || 'Exterior')} · {result.referenceCount ?? referenceCount} refs
      </span>
    </span>
  );
}

function CellWindowButtons({ popped, onPopOut, onDockBack, onError }: {
  popped: boolean; onPopOut: () => void; onDockBack: () => void; onError: (message: string) => void;
}) {
  const openViewportPopout = () => {
    try {
      onPopOut();
    } catch (e) {
      onError('Could not open viewport window: ' + errorText(e));
    }
  };

  const openSecondaryWindow = () => {
    try {
      const n = nextWindowNumber('fo4ide.cellWindowCounter');
      openPopoutWindow(buildCellWindowUrl(window.location, n), `fo4ide-cell-window-${n}`);
    } catch (e) {
      onError('Could not open secondary cell window: ' + errorText(e));
    }
  };

  return (
    <>
      {popped ? (
        <button
          type="button"
          className="cell-header-btn active"
          onClick={onDockBack}
          title="Return the 3D viewport to this window"
        >
          <PanelTopClose size={13} /> Dock viewport
        </button>
      ) : (
        <button
          type="button"
          className="cell-header-btn"
          onClick={openViewportPopout}
          title="Pop out the 3D viewport into its own secondary window"
        >
          <ExternalLink size={13} /> Pop out viewport
        </button>
      )}
      <button
        type="button"
        className="cell-header-btn"
        onClick={openSecondaryWindow}
        title="Open a second independent Cell Viewer window"
      >
        <AppWindow size={13} /> New window
      </button>
    </>
  );
}

export default function CellStudioHeader({
  result, worldspace, referenceCount, patch, patchError, patchWarning, onChoosePatch, browser, tools, drawer, navmesh, popped, onPopOut, onDockBack,
  onError, onClose,
}: {
  result: CellReferencesResult | null;
  worldspace: string | null;
  referenceCount: number;
  patch: string;
  patchError: string | null;
  patchWarning?: string | null;
  onChoosePatch: () => void;
  browser: Toggle;
  tools: Toggle;
  drawer: Toggle;
  navmesh?: Toggle;
  popped: boolean;
  onPopOut: () => void;
  onDockBack: () => void;
  onError: (message: string) => void;
  onClose: () => void;
}) {
  return (
    <div className="papyrus-header cell-studio-header">
      <div className="cell-studio-header-left">
        <span className="papyrus-title"><Boxes size={16} /> Cell Viewer</span>
        {result && <ActiveCellPill result={result} worldspace={worldspace} referenceCount={referenceCount} />}
      </div>

      <div className="cell-studio-header-actions">
        <div className="cell-header-patch">
          <CellPatchPicker patch={patch} error={patchError} warning={patchWarning} onChoose={onChoosePatch} />
        </div>
        <button
          type="button"
          className={`cell-header-btn${browser.open ? ' active' : ''}`}
          onClick={browser.toggle}
          title="Show or hide the Cell Browser sidebar"
        >
          <PanelLeft size={13} /> Browser
        </button>
        <button
          type="button"
          className={`cell-header-btn${tools.open ? ' active' : ''}`}
          onClick={tools.toggle}
          title="Show or hide the Cell Tools & Properties dock"
        >
          <PanelRight size={13} /> Tools
        </button>
        <button
          type="button"
          className={`cell-header-btn${drawer.open ? ' active' : ''}`}
          onClick={drawer.toggle}
          title="Show or hide the Placeable Objects drawer"
        >
          <Package size={13} /> Objects
        </button>
        {navmesh && (
          <button
            type="button"
            className={`cell-header-btn${navmesh.open ? ' active' : ''}`}
            onClick={navmesh.toggle}
            disabled={!result}
            title="Open or close the built-in Navmesh editor & seam/island audit (Ctrl+E)"
          >
            <Route size={13} /> Navmesh
          </button>
        )}
        <CellWindowButtons popped={popped} onPopOut={onPopOut} onDockBack={onDockBack} onError={onError} />
        <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
      </div>
    </div>
  );
}

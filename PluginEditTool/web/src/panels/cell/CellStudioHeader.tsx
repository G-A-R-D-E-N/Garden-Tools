import { useRef } from 'react';
import { AppWindow, Boxes, ExternalLink, Package, PanelLeft, PanelRight, PanelTopClose, X } from 'lucide-react';
import type { CellReferencesResult } from '../../core/backend';
import { errorText } from '../../core/errors';
import CellPatchPicker from './patch/CellPatchPicker';
import { buildCellPopoutUrl, buildCellWindowUrl, CELL_POPOUT_WINDOW_NAME } from '../../popout/cellPopoutProtocol';
import { currentHostToken } from '../../popout/popoutHostToken';

type Toggle = { open: boolean; toggle: () => void };

export default function CellStudioHeader({
  result, worldspace, referenceCount, patch, patchError, patchWarning, onChoosePatch, browser, tools, drawer, popped, onDockBack,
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
  popped: boolean;
  onDockBack: () => void;
  onError: (message: string) => void;
  onClose: () => void;
}) {
  const secondaryWindowCount = useRef(1);

  const openViewportPopout = () => {
    try {
      window.open(buildCellPopoutUrl(window.location, currentHostToken()), CELL_POPOUT_WINDOW_NAME);
    } catch (e) {
      onError('Could not open viewport window: ' + errorText(e));
    }
  };

  const openSecondaryWindow = () => {
    try {
      secondaryWindowCount.current += 1;
      const n = secondaryWindowCount.current;
      window.open(buildCellWindowUrl(window.location, n), `fo4ide-cell-window-${n}`);
    } catch (e) {
      onError('Could not open secondary cell window: ' + errorText(e));
    }
  };

  return (
    <div className="papyrus-header cell-studio-header">
      <div className="cell-studio-header-left">
        <span className="papyrus-title"><Boxes size={16} /> Cell Viewer</span>
        {result && (
          <span className="cell-active-pill" title={result.cellFormKey}>
            <strong>{`Active: ${result.cellEditorId || result.cellFormKey}`}</strong>
            {result.cellName && <span className="cell-active-name">"{result.cellName}"</span>}
            <span className="cell-active-meta">
              {result.interior ? 'Interior' : (worldspace || 'Exterior')} · {result.referenceCount ?? referenceCount} refs
            </span>
          </span>
        )}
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
        <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
      </div>
    </div>
  );
}

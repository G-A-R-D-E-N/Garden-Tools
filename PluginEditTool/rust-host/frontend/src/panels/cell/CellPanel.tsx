import { CellListMenu } from './CellPanelViews';
import { useCellStudio } from './useCellStudio';
import { CellBrowserColumn, CellHeaderPane, CellInspectorColumn, CellStagePane, CellToolsColumn } from './CellStudioPanes';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './CellPanel.css';

export default function CellPanel({ onClose, standalone = false }: { onClose: () => void; standalone?: boolean }) {
  const studio = useCellStudio();
  const { layout, picker, scene, selection, ui, creation } = studio;
  const unavailable = !scene.cell;

  const gridColumns = [
    layout.browserOpen ? `${layout.sidebarWidth}px 6px` : null, 'minmax(0, 1fr)',
    layout.toolsOpen ? 'clamp(300px, 24vw, 380px)' : null,
    selection.selected && selection.inspector.open ? `${selection.inspector.width}px` : null,
  ].filter(Boolean).join(' ');

  const content = (
    <>
      <div className={`papyrus-modal glass-panel cell-studio-modal${standalone ? ' cell-studio-standalone' : ''}`}>
        <CellHeaderPane studio={studio} onClose={onClose} />

        {unavailable && <div className="papyrus-warn">Cell bridge not available -- run the desktop app (not the browser dev server).</div>}
        {!unavailable && picker.noEnv && (
          <div className="papyrus-warn">
            No modlist loaded yet -- click <strong>Load Game / Mods</strong> first, then come back here.
          </div>
        )}

        <div className="papyrus-body cell-body cell-studio-body" style={{ gridTemplateColumns: gridColumns }}>
          {layout.browserOpen && <CellBrowserColumn studio={studio} />}
          <CellStagePane studio={studio} />
          {layout.toolsOpen && <CellToolsColumn studio={studio} />}
          <CellInspectorColumn studio={studio} />
        </div>
      </div>
      {picker.cellMenu && <CellListMenu menu={picker.cellMenu} actions={creation.cellListActions} busy={ui.busy} onClose={() => picker.setCellMenu(null)} />}
    </>
  );

  if (standalone) return content;
  return <div className="papyrus-overlay cell-studio-overlay">{content}</div>;
}

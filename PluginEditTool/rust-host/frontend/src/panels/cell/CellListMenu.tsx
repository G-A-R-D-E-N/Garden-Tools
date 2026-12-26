import { useEffect } from 'react';
import { Copy, FilePlus2, Globe, PencilLine, Trash2 } from 'lucide-react';
import type { CellListItem } from '../../core/backend';
import type { CellListActions } from './patch/cellListActions';
import { keepInViewport } from '../../core/overlay';
import '../record/RecordView.css';

export interface CellListMenuTarget { item: CellListItem | null; x: number; y: number }

export default function CellListMenu({ menu, actions, busy, onClose }: {
  menu: CellListMenuTarget;
  actions: CellListActions;
  busy: boolean;
  onClose: () => void;
}) {
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose(); };
    window.addEventListener('click', onClose);
    window.addEventListener('contextmenu', onClose, true);
    window.addEventListener('keydown', onKey);
    return () => {
      window.removeEventListener('click', onClose);
      window.removeEventListener('contextmenu', onClose, true);
      window.removeEventListener('keydown', onKey);
    };
  }, [onClose]);

  const { item } = menu;
  const run = (action: () => Promise<void>) => () => { onClose(); void action(); };
  const duplicateTitle = !item ? '' : item.interior
    ? 'Copy this cell and its references under new FormIDs'
    : 'Only interior cells can be duplicated';
  const deleteTitle = !item ? '' : item.persistent
    ? "A worldspace's persistent cell goes with the worldspace"
    : 'Remove a cell your plugin created, with everything in it';

  return (
    <div className="rv-context cell-list-menu" role="menu" ref={keepInViewport} style={{ left: menu.x, top: menu.y }}>
      <div className="rv-context-label">{item ? `Cell: ${item.editorId || item.formKey}` : 'Cells'}</div>
      <button type="button" role="menuitem" disabled={busy || !actions.canCreate}
        onClick={run(actions.newInteriorCell)}>
        <FilePlus2 size={13} /> New interior cell…
      </button>
      <button type="button" role="menuitem" disabled={busy || !actions.canCreateWorldspace}
        onClick={run(actions.newWorldspace)}>
        <Globe size={13} /> New worldspace…
      </button>
      {item && (
        <>
          <div className="rv-context-sep" />
          <button type="button" role="menuitem" title={duplicateTitle}
            disabled={busy || !item.interior || !actions.canDuplicate}
            onClick={run(() => actions.duplicateCell(item))}>
            <Copy size={13} /> Duplicate cell…
          </button>
          <button type="button" role="menuitem" disabled={busy || !actions.canRename}
            title={actions.canRename ? undefined : 'Renaming a cell is not available in this host yet.'}
            onClick={run(() => actions.renameCell(item))}>
            <PencilLine size={13} /> Rename cell…
          </button>
          <div className="rv-context-sep" />
          <button type="button" role="menuitem" className="rv-danger" title={deleteTitle}
            disabled={busy || item.persistent === true || !actions.canDelete}
            onClick={run(() => actions.deleteCell(item))}>
            <Trash2 size={13} /> Delete cell…
          </button>
        </>
      )}
    </div>
  );
}

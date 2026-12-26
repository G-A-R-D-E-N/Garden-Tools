import { useEffect, useLayoutEffect, useRef } from 'react';
import { useIsPaneActive } from '../../../shell/workbenchContext';
import type { CellPlacedReference } from '../../../core/hosts/cell';
import type { Point3 } from '../../../assetBrowser/placement/placement';
import type { EditSelected } from './usePlaceObjects';
import { isEditableTarget } from './useCellUndoShortcuts';
import { clipboardKey, copiedReferences, copyReferences, parsePasteReply, pasteItems } from './referenceClipboard';
import { callCellMethod } from './cellPatchTarget';

export interface ReferenceClipboardOptions {
  references: readonly CellPlacedReference[];
  selectionKeys: readonly string[];
  cellKey: string | null | undefined;
  pastePoint: () => Point3 | null | undefined;
  editSelected: EditSelected;
  log: (line: string) => void;
  onPasted: (keys: string[]) => void;
}

function plural(count: number): string {
  return `${count} reference${count === 1 ? '' : 's'}`;
}

export function useReferenceClipboard(options: ReferenceClipboardOptions) {
  const paneActive = useIsPaneActive();
  const latest = useRef(options);
  useLayoutEffect(() => { latest.current = options; });

  useEffect(() => {
    if (!paneActive) return;
    const copy = () => {
      const { references, selectionKeys, log } = latest.current;
      const copied = copyReferences(references, selectionKeys);
      if (copied.length === 0) return false;
      log(`• copied ${copied.length === 1 ? copied[0].label : plural(copied.length)}`);
      return true;
    };
    const paste = (inPlace: boolean) => {
      const { cellKey, pastePoint, editSelected, log, onPasted } = latest.current;
      const copied = copiedReferences();
      if (copied.length === 0) return false;
      if (!cellKey) { log('x paste not saved -- load a cell first.'); return true; }
      const where = inPlace ? null : pastePoint() ?? null;
      if (!inPlace && !where) { log('x paste not saved -- the cell view is not ready yet.'); return true; }
      const items = pasteItems(copied, where);
      const label = `paste ${plural(items.length)}${inPlace ? ' in place' : ''}`;
      void editSelected(label, null, async (c, patch, sessionId) => {
        const keys = parsePasteReply(await callCellMethod(c, 'PastePlacedReferences', [patch, cellKey, items], sessionId));
        if (keys.length > 1) onPasted(keys);
        return keys[keys.length - 1] ?? null;
      });
      return true;
    };
    const onKeyDown = (e: KeyboardEvent) => {
      if (isEditableTarget(e.target)) return;
      const kind = clipboardKey(e);
      if (!kind) return;
      if (kind === 'copy' && window.getSelection()?.toString()) return;
      const handled = kind === 'copy' ? copy() : paste(kind === 'paste-in-place');
      if (handled) e.preventDefault();
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [paneActive]);
}

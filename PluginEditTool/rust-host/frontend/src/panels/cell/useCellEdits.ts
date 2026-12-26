import { useCallback } from 'react';
import {
  getBackend, getCell,
  type CellEditChanges, type CellPairedEdit, type CellPlacedReference, type CellPropertyChanges,
} from '../../core/backend';
import { useCellTransformCommit, useCellUndoShortcuts, useReferenceClipboard } from './cellPanelHooks';
import type { CellSceneState } from './useCellSceneState';
import type { CellSelection } from './useCellSelection';
import type { CellPatch } from './useCellPatch';
import type { CellSections } from './useCellSections';

export interface CellEditArgs {
  scene: CellSceneState;
  selection: CellSelection;
  patch: CellPatch;
  sections: CellSections;
  appendLog: (line: string) => void;
}

function callCell(
  cell: object, method: string, args: unknown[], sessionId: number | null | undefined,
): Promise<string> {
  const call = (cell as unknown as Record<string, unknown>)[method] as (...values: unknown[]) => Promise<string>;
  return call.apply(cell, sessionId === null || sessionId === undefined ? args : [...args, sessionId]);
}

// Constraint: a grid move that changed nothing made no history entry, so its stamp would undo an earlier edit.
function gridMoveStamp(reply: string): string | undefined {
  try {
    const parsed = JSON.parse(reply) as { relocated?: boolean; editStamp?: string } | null;
    return parsed?.relocated ? parsed.editStamp : undefined;
  } catch {
    return undefined;
  }
}

function selectionLabel(keys: string[], reference: CellPlacedReference | null): string {
  return keys.length === 1 ? reference?.editorId || keys[0] : `${keys.length} references`;
}

export function useCellSelectionEdits({ scene, selection, sections }: CellEditArgs) {
  const { activeResultRef } = scene;
  const { selected, selectionKeys, setMultiKeys, pendingCopiesRef, selectPendingCopies } = selection;
  const { editSelected } = sections;

  const deleteSelected = async (target?: CellPlacedReference | null) => {
    const keys = target ? [target.formKey] : selectionKeys;
    if (keys.length === 0) return;
    const label = selectionLabel(keys, target ?? selected);
    await editSelected(`delete ${label}`, keys.length === 1 ? keys[0] : null, async (c, patch, sessionId) => {
      if (keys.length === 1) await callCell(c, 'DeletePlacedReference', [keys[0], patch], sessionId);
      else await callCell(c, 'DeletePlacedReferences', [patch, keys], sessionId);
      return null;
    });
    setMultiKeys([]);
  };

  const duplicateSelected = async (target?: CellPlacedReference | null) => {
    const keys = target ? [target.formKey] : selectionKeys;
    if (keys.length === 0) return;
    const label = selectionLabel(keys, target ?? selected);
    let copies: string[] = [];
    const done = await editSelected(`duplicate ${label}`, keys.length === 1 ? keys[0] : null, async (c, patch, sessionId) => {
      if (keys.length === 1) {
        const copy = JSON.parse(await callCell(c, 'DuplicatePlacedReference', [keys[0], patch, null], sessionId)) as { newFormKey?: string };
        return copy.newFormKey ?? null;
      }
      const reply = JSON.parse(await callCell(c, 'DuplicatePlacedReferences', [patch, keys], sessionId)) as { newFormKeys?: string[] };
      copies = reply.newFormKeys ?? [];
      return null;
    });
    if (done && copies.length > 0) pendingCopiesRef.current = copies;
    selectPendingCopies(activeResultRef.current);
  };

  return { deleteSelected, duplicateSelected };
}

export function useCellReferenceEdits({ scene, selection, patch, sections, appendLog }: CellEditArgs) {
  const { result, placementApiRef } = scene;
  const { selected, selectionKeys, references, pendingCopiesRef } = selection;
  const { gizmoPatchRef, editCounts, exclusive } = patch;
  const { editSelected, mutate } = sections;

  const editReference = async (changes: CellEditChanges, also: CellPairedEdit[] = []): Promise<boolean> => {
    if (!selected) return false;
    const key = selected.formKey;
    let moveStamp: string | undefined;
    return editSelected(`edit ${selected.editorId || key}`, key, async (c, target, sessionId) => {
      if (also.length === 0) {
        const reply = JSON.parse(await callCell(c, 'EditPlacedReference', [key, target, changes], sessionId)) as { relocated?: boolean; editStamp?: string };
        if (changes.transform) moveStamp = reply.editStamp;
        if (reply.relocated) appendLog(`• ${key} moved into another cell`);
        return key;
      }
      // Constraint: a pair is one transaction, so neither reference is written without the other.
      const edits = [{ formKey: key, changes }, ...also];
      const reply = JSON.parse(await callCell(c, 'EditPlacedReferences', [target, edits], sessionId)) as { relocated?: string[] };
      for (const moved of reply.relocated ?? []) appendLog(`• ${moved} moved into another cell`);
      for (const other of also) appendLog(`• updated paired reference ${other.formKey}`);
      return key;
    }, () => moveStamp);
  };

  const stepEdit = async (undo: boolean) => {
    const target = gizmoPatchRef.current;
    if (!target || (undo ? editCounts.undo : editCounts.redo) === 0) return;
    const key = selected?.formKey ?? null;
    await exclusive(async () => (await mutate(undo ? 'undo edit' : 'redo edit', target, key, async (c, sessionId) => {
      await callCell(c, undo ? 'UndoCellEdit' : 'RedoCellEdit', [target], sessionId);
      return key;
    })) === null);
  };
  useCellUndoShortcuts(() => void stepEdit(true), () => void stepEdit(false));
  useReferenceClipboard({
    references, selectionKeys, cellKey: result?.cellFormKey,
    pastePoint: () => placementApiRef.current?.cursorPoint() ?? placementApiRef.current?.viewCentre(),
    editSelected, log: appendLog, onPasted: keys => { pendingCopiesRef.current = keys; },
  });

  return { editReference, stepEdit };
}

async function createLayerRecord(patch: string, editorId: string): Promise<string> {
  const raw = await getBackend()?.CreateRecord(patch, 'LAYR', { schema: true, editorId });
  let created: { formKey?: string } | undefined;
  try { created = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { formKey?: string } | undefined; } catch { created = undefined; }
  if (!created?.formKey) throw new Error(typeof raw === 'string' ? raw : 'Layer was not created.');
  return created.formKey;
}

export interface CellPropertyEditArgs extends CellEditArgs {
  editReference: (changes: CellEditChanges, also?: CellPairedEdit[]) => Promise<boolean>;
}

export function useCellPropertyEdits({ scene, selection, patch, sections, appendLog, editReference }: CellPropertyEditArgs) {
  const { result, activeCellKeyRef, loadSeqRef, activeResultRef, setResult } = scene;
  const { selected, layers, setSelected, setRefRevision } = selection;
  const { busyRef, exclusive, ensurePatch, refreshEditCounts } = patch;
  const { mutate, reloadReferences } = sections;

  const withPatch = async (run: (target: string) => Promise<string | null>, onNoPatch?: () => void) => {
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const target = await ensurePatch();
      if (!target) {
        onNoPatch?.();
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await run(target);
      return failure === null;
    });
    return failure;
  };

  const editCellProperties = async (changes: CellPropertyChanges): Promise<string | null> => {
    const cellKey = result?.cellFormKey;
    if (!cellKey) return 'Load a cell first.';
    return withPatch(target => mutate(`set ${Object.keys(changes).join(', ')}`, target, null, async (c, sessionId) => {
      await callCell(c, 'SetCellProperties', [cellKey, target, changes], sessionId);
      return null;
    }, false), () => appendLog('x set cell properties not saved -- no patch plugin chosen.'));
  };

  const moveCellGrid = async (gridX: number, gridY: number): Promise<string | null> => {
    const cellKey = result?.cellFormKey;
    if (!cellKey) return 'Load a cell first.';
    let moveStamp: string | undefined;
    return withPatch(target => mutate(`move cell to grid ${gridX}, ${gridY}`, target, null, async (c, sessionId) => {
      moveStamp = gridMoveStamp(await callCell(c, 'MoveCellToGrid', [cellKey, target, gridX, gridY], sessionId));
      return null;
    }, true, () => moveStamp));
  };

  const createLayer = (editorId: string): Promise<string | null> => withPatch(target => {
    const keep = selected?.formKey ?? null;
    return mutate(`create layer ${editorId}`, target, keep, async () => {
      layers.remember(await createLayerRecord(target, editorId), editorId);
      return keep;
    });
  });

  const assignLayer = async (layer: string | null): Promise<void> => { await editReference({ layer }); };

  const commitTransforms = useCellTransformCommit({
    getCell, getBackend, activeCellKey: activeCellKeyRef, loadSeq: loadSeqRef, activeResult: activeResultRef, busyRef,
    appendLog, exclusive, ensurePatch, refreshEditCounts, setResult, setSelected, setRefRevision,
    reloadReferences: () => reloadReferences(null, null),
  });
  const moveEnd = useCallback((ref: CellPlacedReference) => commitTransforms([ref]), [commitTransforms]);

  return { editCellProperties, moveCellGrid, createLayer, assignLayer, commitTransforms, moveEnd };
}

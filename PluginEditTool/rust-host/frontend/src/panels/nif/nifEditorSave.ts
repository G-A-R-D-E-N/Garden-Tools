import type { RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import type { MeshToolsHandle } from './MeshTools';
import type { NifTree } from './nifTree';
import type { useNifFieldEdits } from './useNifFieldEdits';

export interface NifSaveContext {
  nif: NifHost;
  nifPath: string;
  tree: NifTree;
  stagedCopy: boolean;
  dirty: boolean;
  saving: boolean;
  setSaving: (saving: boolean) => void;
  setSaveError: (error: string) => void;
  fields: ReturnType<typeof useNifFieldEdits>;
  meshToolsRef: RefObject<MeshToolsHandle | null>;
  onSaved: (result: string) => void;
  appendLog: (line: string) => void;
}

function failSave(ctx: NifSaveContext, e: unknown) {
  const message = e instanceof Error ? e.message : String(e);
  ctx.appendLog('✗ save failed -- ' + message);
  ctx.setSaveError(message);
}

async function saveStagedAsWithMeshOps(ctx: NifSaveContext, outNif: string) {
  const { nif, nifPath, tree, fields, meshToolsRef, onSaved, appendLog, setSaving, setSaveError } = ctx;
  const { dirtyCount, buildEdits } = fields;
  const mesh = meshToolsRef.current;
  if (!mesh || mesh.busy()) {
    appendLog('✗ a mesh op is still running -- wait for it to finish');
    return;
  }
  const clearSubmitted = fields.snapshotEdits();
  setSaving(true);
  try {
    let source = nifPath;
    if (dirtyCount > 0) {
      const res = await nif.ApplyEdits(nifPath, JSON.stringify(buildEdits()), outNif, tree.source ?? '', true);
      if (!/set OK/.test(res)) {
        appendLog(`✗ save failed -- ${res}`);
        setSaveError(res);
        return;
      }
      source = outNif;
    }
    const committed = await mesh.commit(source, outNif);
    if (!committed.ok) {
      setSaveError(committed.text);
      return;
    }
    setSaveError('');
    if (dirtyCount > 0) appendLog(`• ${dirtyCount} field change(s) written (as new file)`);
    clearSubmitted();
    onSaved(committed.text);
  } catch (e) {
    failSave(ctx, e);
  } finally { setSaving(false); }
}

async function commitMeshInPlace(ctx: NifSaveContext, mesh: MeshToolsHandle) {
  const { fields, onSaved, appendLog, setSaving, setSaveError } = ctx;
  const { dirtyCount } = fields;
  setSaving(true);
  try {
    const committed = await mesh.commit();
    if (!committed.ok) {
      setSaveError(committed.text);
      return;
    }
    setSaveError('');
    onSaved(committed.text);
    if (dirtyCount > 0) appendLog(`${dirtyCount} field change(s) are still unsaved`);
  } catch (e) {
    failSave(ctx, e);
  } finally { setSaving(false); }
}

async function applyFieldEdits(ctx: NifSaveContext, outNif: string, saveAs: boolean) {
  const { nif, nifPath, tree, fields, onSaved, appendLog, setSaving, setSaveError } = ctx;
  const { dirtyCount, buildEdits } = fields;
  const clearSubmitted = fields.snapshotEdits();
  setSaving(true);
  try {
    const payload = JSON.stringify(buildEdits());
    const res = await nif.ApplyEdits(nifPath, payload, outNif, tree.source ?? '', saveAs);
    const ok = /set OK/.test(res);
    appendLog(ok ? `✓ saved ${dirtyCount} change(s)${saveAs ? ' (as new file)' : ''}` : `✗ save failed -- ${res}`);
    setSaveError(ok ? '' : res);
    if (ok) {
      clearSubmitted();
      onSaved(res);
    }
  } catch (e) {
    failSave(ctx, e);
  } finally { setSaving(false); }
}

export async function saveNifEditor(ctx: NifSaveContext, saveAs: boolean) {
  const { nif, stagedCopy, dirty, saving, meshToolsRef, appendLog } = ctx;
  if (!dirty || saving) return;
  if (stagedCopy && !saveAs) {
    appendLog('✗ this is a temporary copy of a dropped NIF -- use Save As to keep the changes');
    return;
  }
  if (meshToolsRef.current?.busy()) {
    appendLog('✗ a mesh op is still running -- wait for it to finish');
    return;
  }
  const mesh = meshToolsRef.current;
  const meshPending = mesh?.hasPending() ?? false;
  if (mesh && meshPending && saveAs && !stagedCopy) {
    appendLog('✗ save as is not available while mesh ops are pending -- use Save');
    return;
  }
  if (mesh && meshPending && !saveAs) {
    await commitMeshInPlace(ctx, mesh);
    return;
  }
  let outNif = '';
  if (saveAs) {
    outNif = await nif.BrowseForSave('Save NIF as', 'NIF mesh (*.nif)|*.nif');
    if (!outNif) return;
  }
  if (meshPending) {
    await saveStagedAsWithMeshOps(ctx, outNif);
    return;
  }
  await applyFieldEdits(ctx, outNif, saveAs);
}

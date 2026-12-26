import { useEffect, useState } from 'react';
import type { ConflictEntry, ConflictMatrix } from '../core/backend';
import { errorText } from '../core/errors';
import { useDialogs } from '../core/useDialogs';
import { pruneSelection, selectRow, type ConflictSelection, type SelectMode } from './conflictSelection';
import {
  PATCH_KINDS, copyAsOverrides, hostBackend, mergeOrderRequest, previewAndBuild, type CopyPick, type PatchKind,
} from './conflictActions';

export type { CopyPick, PatchKind };

export function useConflictBatch({ activeTab, treeMode, setStatus, setErrorStr }: {
  activeTab: string;
  treeMode: 'files' | 'conflicts';
  setStatus: (message: string) => void;
  setErrorStr: (message: string) => void;
}) {
  const { pickPlugin: askForTarget, confirm: askConfirm, pickMergeOrder: askMergeOrder } = useDialogs();
  const [conflicts, setConflicts] = useState<ConflictEntry[] | null>(null);
  const [conflictSel, setConflictSel] = useState<ConflictSelection>({});
  const [conflictAnchor, setConflictAnchor] = useState<string | null>(null);
  const [conflictBusy, setConflictBusy] = useState(false);

  const loadConflicts = () => window.chrome?.webview?.hostObjects?.backend?.GetConflicts()
    .then(raw => {
      const list: ConflictEntry[] = JSON.parse(raw);
      setConflicts(list);
      setConflictSel(sel => pruneSelection(sel, list.map(c => c.FormKey)));
    })
    .catch(e => { setErrorStr(errorText(e)); setConflicts([]); });

  const selectConflict = (formKey: string, mode: SelectMode) => {
    const next = selectRow((conflicts ?? []).map(c => c.FormKey), conflictSel, conflictAnchor, formKey, mode);
    setConflictSel(next.sel);
    setConflictAnchor(next.anchor);
  };

  const clearConflictSelection = () => { setConflictSel({}); setConflictAnchor(null); };

  useEffect(() => {
    if (activeTab === 'explorer' && treeMode === 'conflicts' && conflicts === null) loadConflicts();
  }, [activeTab, treeMode, conflicts]);

  const actionUi = { askConfirm, setStatus, setErrorStr };

  const copyMany = async (picked: CopyPick[]): Promise<boolean> => {
    const b = hostBackend();
    if (!b) return false;
    const chosen = await askForTarget({
      title: `Copy ${picked.length} record(s) as override`,
      description: 'Every selected record is copied into this plugin as an override. It still has to be saved and enabled last in the load order.',
      confirmLabel: 'Copy',
      defaultTarget: 'ConflictPatch.esp',
      defaultNewName: 'ConflictPatch',
    });
    if (!chosen) return false;
    setConflictBusy(true);
    setErrorStr('');
    try {
      return await copyAsOverrides(b, picked, chosen.target, actionUi);
    } catch (e) {
      setStatus('Batch copy failed: ' + errorText(e));
      return false;
    } finally { setConflictBusy(false); }
  };

  const batchCopyAsOverride = async () => {
    if (!conflicts) return;
    const picked = conflicts.filter(c => conflictSel[c.FormKey]);
    if (picked.length === 0) { setStatus('Select at least one conflict first.'); return; }
    if (await copyMany(picked.map(c => ({ formKey: c.FormKey, source: c.Winner, editorId: c.EditorID })))) setConflictSel({});
  };

  const buildPatch = async (kind: PatchKind): Promise<boolean> => {
    const b = hostBackend();
    if (!b) return false;
    const spec = PATCH_KINDS[kind];
    const chosen = await askForTarget({
      title: `Build ${spec.label}`,
      description: `${spec.description} Nothing is written until you confirm the preview.`,
      confirmLabel: 'Preview',
      defaultTarget: spec.defaultTarget,
    });
    if (!chosen) return false;
    const patch = chosen.target;
    let order = '';
    if (spec.ordered) {
      const picked = await askMergeOrder(mergeOrderRequest(b, patch));
      if (!picked) return false;
      order = picked.join(',');
    }
    setConflictBusy(true);
    setErrorStr('');
    try {
      return await previewAndBuild(b, kind, patch, order, actionUi);
    } catch (e) {
      setStatus(`Build ${spec.label} failed: ` + errorText(e));
      return false;
    } finally { setConflictBusy(false); }
  };

  return {
    conflicts, setConflicts, conflictSel, conflictBusy, loadConflicts, batchCopyAsOverride, buildPatch,
    selectConflict, clearConflictSelection, copyMany,
  };
}

export function useOpenSelectedInTabs() {
  const [comparing, setComparing] = useState(false);
  const compare = async (picked: { formKey: string; plugin: string }[], open: (formKey: string, plugin: string) => Promise<void>) => {
    setComparing(true);
    try {
      for (const p of picked) await open(p.formKey, p.plugin);
    } finally { setComparing(false); }
  };
  return { comparing, compare };
}

export interface CompareColumn { formKey: string; plugin: string }
export interface CompareCell { value: string; differs: boolean }
export interface CompareRow { field: string; label: string; cells: CompareCell[]; differs: boolean }
export interface CompareView { columns: CompareColumn[]; rows: CompareRow[] }

function buildCompareView(picked: { formKey: string; plugin: string; matrix: ConflictMatrix }[]): CompareView {
  const shown = picked.filter(p => p.matrix.Plugins.includes(p.plugin));
  const labels = new Map<string, string>();
  const valuesByColumn = shown.map(p => {
    const col = p.matrix.Plugins.indexOf(p.plugin);
    const values = new Map<string, string>();
    for (const row of p.matrix.Rows) {
      if (!labels.has(row.Field)) labels.set(row.Field, row.DisplayLabel || row.Field);
      values.set(row.Field, row.Values[col] ?? '');
    }
    return values;
  });
  const rows = [...labels.keys()].map(field => {
    const values = valuesByColumn.map(v => v.get(field) ?? '');
    const differs = values.some(v => v !== values[0]);
    return { field, label: labels.get(field) ?? field, cells: values.map(value => ({ value, differs })), differs };
  });
  return { columns: shown.map(p => ({ formKey: p.formKey, plugin: p.plugin })), rows };
}

export function useCompareSelected() {
  const [comparing, setComparing] = useState(false);
  const [view, setView] = useState<CompareView | null>(null);
  const compare = async (picked: { formKey: string; plugin: string }[]) => {
    const b = window.chrome?.webview?.hostObjects?.backend;
    if (!b) return;
    setComparing(true);
    try {
      const loaded: { formKey: string; plugin: string; matrix: ConflictMatrix }[] = await Promise.all(
        picked.map(async p => ({ ...p, matrix: JSON.parse(await b.GetConflictMatrix(p.formKey)) })),
      );
      setView(buildCompareView(loaded));
    } finally { setComparing(false); }
  };
  return { comparing, view, compare, closeView: () => setView(null) };
}

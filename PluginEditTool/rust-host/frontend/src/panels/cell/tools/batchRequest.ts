import type { BatchAction, BatchRequest, BatchScope, BatchTargetsRequest } from '../../../core/backend';

export type FieldChange = 'keep' | 'set' | 'clear';
export type PersistenceChange = 'keep' | 'persistent' | 'temporary';

export interface BatchForm {
  scope: BatchScope;
  matchBase: string;
  replaceBase: string;
  parentChange: FieldChange;
  parent: string;
  parentFlags: number;
  layerChange: FieldChange;
  layer: string;
  persistence: PersistenceChange;
}

export interface BatchContext {
  selectedKey: string | null;
  cellKey: string | undefined;
}

export const emptyBatchForm = (matchBase = ''): BatchForm => ({
  scope: 'cell', matchBase, replaceBase: '', parentChange: 'keep', parent: '', parentFlags: 0,
  layerChange: 'keep', layer: '', persistence: 'keep',
});

type Built<T> = { value: T } | { error: string };

export function buildTargets(form: BatchForm, ctx: BatchContext): Built<BatchTargetsRequest> {
  const matchBase = form.matchBase.trim();
  if (form.scope === 'references') {
    if (!ctx.selectedKey) return { error: 'Select a reference first.' };
    return { value: { scope: 'references', references: [ctx.selectedKey] } };
  }
  if (form.scope === 'cell') {
    if (!ctx.cellKey) return { error: 'Load a cell first.' };
    return { value: { scope: 'cell', cell: ctx.cellKey, ...(matchBase ? { matchBase } : {}) } };
  }
  if (!matchBase) return { error: 'Searching every loaded cell needs a base object to match.' };
  return { value: { scope: 'loaded', matchBase } };
}

export function buildAction(form: BatchForm): Built<BatchAction> {
  const action: BatchAction = {};
  if (form.replaceBase.trim()) action.replaceBase = form.replaceBase.trim();
  if (form.parentChange === 'clear') action.enableParent = null;
  if (form.parentChange === 'set') {
    if (!form.parent.trim()) return { error: 'Choose the enable parent reference.' };
    action.enableParent = { parent: form.parent.trim(), flags: form.parentFlags };
  }
  if (form.layerChange === 'clear') action.layer = null;
  if (form.layerChange === 'set') {
    if (!form.layer.trim()) return { error: 'Choose the layer.' };
    action.layer = form.layer.trim();
  }
  if (form.persistence !== 'keep') action.persistent = form.persistence === 'persistent';
  if (Object.keys(action).length === 0) return { error: 'Choose at least one change to make.' };
  return { value: action };
}

export function buildRequest(form: BatchForm, ctx: BatchContext): Built<BatchRequest> {
  const targets = buildTargets(form, ctx);
  if ('error' in targets) return targets;
  const action = buildAction(form);
  if ('error' in action) return action;
  return { value: { ...targets.value, action: action.value } };
}

export function previewText(matched: number, cells: number, limit: number, overLimit: boolean): string {
  if (overLimit) return `More than ${limit} references match. Narrow the search before applying.`;
  if (matched === 0) return 'No placed reference matches.';
  const refs = `${matched} reference${matched === 1 ? '' : 's'}`;
  return `${refs} in ${cells} cell${cells === 1 ? '' : 's'} will change.`;
}

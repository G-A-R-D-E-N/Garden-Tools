import type { CollectionKind, CollectionRequest, CollectionPlanResult } from '../../../core/backend';

export interface CollectionForm {
  kind: CollectionKind;
  basket: string[];
  gatherBase: string;
  editorId: string;
  replaceMembers: boolean;
  pivotAtSelected: boolean;
}

export interface CollectionContext {
  cellKey: string | undefined;
  selectedPosition: { x: number; y: number; z: number } | null;
}

export const emptyCollectionForm = (): CollectionForm => ({
  kind: 'scol', basket: [], gatherBase: '', editorId: '', replaceMembers: false, pivotAtSelected: false,
});

export const addToBasket = (basket: string[], key: string): string[] => (basket.includes(key) ? basket : [...basket, key]);

const EDITOR_ID = /^[A-Za-z0-9_]+$/;

export function buildCollectionRequest(form: CollectionForm, ctx: CollectionContext, forCreate: boolean):
  { value: CollectionRequest } | { error: string } {
  const gatherBase = form.gatherBase.trim();
  if (form.basket.length === 0 && !gatherBase) return { error: 'Add references to the list or choose a base to gather.' };
  if (gatherBase && !ctx.cellKey) return { error: 'Load a cell first.' };
  const request: CollectionRequest = { kind: form.kind, references: form.basket };
  if (gatherBase && ctx.cellKey) { request.cell = ctx.cellKey; request.matchBase = gatherBase; }
  if (form.pivotAtSelected) {
    if (!ctx.selectedPosition) return { error: 'Select a reference to use as the pivot.' };
    request.pivot = { ...ctx.selectedPosition };
  }
  if (forCreate) {
    const id = form.editorId.trim();
    if (!id) return { error: 'Give the new record an editor ID.' };
    if (!EDITOR_ID.test(id)) return { error: 'The editor ID may only use letters, digits and underscores.' };
    request.editorId = id;
    request.replaceMembers = form.replaceMembers;
  }
  return { value: request };
}

export function planText(plan: CollectionPlanResult, kind: CollectionKind): string {
  if (plan.refused.length > 0) return `Refused: ${plan.refused[0]}${plan.refused.length > 1 ? ` (+${plan.refused.length - 1} more)` : ''}`;
  if (plan.members.length === 0) return 'No usable reference was found.';
  const noun = kind === 'scol' ? 'static collection' : 'pack-in';
  const skipped = plan.skipped.length ? `, ${plan.skipped.length} skipped` : '';
  return `${plan.members.length} reference${plan.members.length === 1 ? '' : 's'} will make one ${noun}${skipped}.`;
}

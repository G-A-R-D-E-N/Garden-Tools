import type { CellEnableParentChange, CellLinkedReferenceChange, CellTeleportChange } from '../core/backend';
import { parseFiniteNumber } from './referenceEdits';

export interface NamedBit {
  bit: number;
  name: string;
}

export const ENABLE_PARENT_BITS: NamedBit[] = [
  { bit: 0, name: 'Set enable state to opposite of parent' },
  { bit: 1, name: 'Pop in' },
];

export const TELEPORT_BITS: NamedBit[] = [
  { bit: 0, name: 'No alarm' },
  { bit: 1, name: 'No load screen' },
  { bit: 2, name: 'Relative position' },
];

export interface EnableParentDraft {
  parent: string | null;
  flags: number;
}

export function enableParentChange(
  current: EnableParentDraft,
  draft: EnableParentDraft,
): CellEnableParentChange | null | undefined {
  if (draft.parent === null) return current.parent === null ? undefined : null;
  if (current.parent === draft.parent && current.flags === draft.flags) return undefined;
  return { parent: draft.parent, flags: draft.flags };
}

export interface LinkDraft {
  keyword: string | null;
  reference: string | null;
}

export function linkedRefsComplete(draft: LinkDraft[]): draft is { keyword: string | null; reference: string }[] {
  return draft.every(link => link.reference !== null);
}

export function linkedRefsChange(current: LinkDraft[], draft: LinkDraft[]): CellLinkedReferenceChange[] | undefined {
  if (!linkedRefsComplete(draft)) return undefined;
  const same = current.length === draft.length
    && current.every((link, index) => link.keyword === draft[index].keyword && link.reference === draft[index].reference);
  return same ? undefined : draft.map(link => ({ keyword: link.keyword, reference: link.reference }));
}

export interface TeleportState {
  door: string;
  position: number[];
  rotation: number[];
  flags: number;
  interior: string | null;
}

export function parseVector(texts: string[]): number[] | null {
  const values = texts.map(parseFiniteNumber);
  return values.every((value): value is number => value !== null) ? values : null;
}

export function teleportChange(current: TeleportState, draft: TeleportState): CellTeleportChange | undefined {
  const moved = (a: number[], b: number[]) => a.some((value, index) => value !== b[index]);
  const changed = current.door !== draft.door || moved(current.position, draft.position)
    || moved(current.rotation, draft.rotation) || current.flags !== draft.flags || current.interior !== draft.interior;
  if (!changed) return undefined;
  const [x, y, z] = draft.position;
  const [rx, ry, rz] = draft.rotation;
  const change: CellTeleportChange = { door: draft.door, position: { x, y, z }, rotation: { x: rx, y: ry, z: rz } };
  if (current.flags !== draft.flags) change.flags = draft.flags;
  if (current.interior !== draft.interior) change.transitionInterior = draft.interior;
  return change;
}

export interface PairedTeleport {
  position: number[];
  rotation: number[];
  door: string | null;
}

export interface TeleportLanding {
  position: number[];
  rotation: number[];
}

export function pairedDoorChange(reference: string, paired: PairedTeleport | null, landing?: TeleportLanding): CellTeleportChange | undefined {
  if (paired?.door === reference) return undefined;
  const target = paired ?? landing;
  if (!target) return undefined;
  const [x, y, z] = target.position;
  const [rx, ry, rz] = target.rotation;
  return { door: reference, position: { x, y, z }, rotation: { x: rx, y: ry, z: rz } };
}

import type { CellLightingData, CellPlacedReference } from '../core/backend';
import type { BaseObjectDragPayload } from '../assetBrowser/placement/dragPayload';
import type { Point3 } from '../assetBrowser/placement/placement';

export const CELL_POPOUT_CHANNEL = 'fo4ide.cellViewport';
export const CELL_POPOUT_ROUTE = 'cell-viewport';
export const CELL_POPOUT_HASH = `#/popout/${CELL_POPOUT_ROUTE}`;
export const CELL_POPOUT_WINDOW_NAME = 'fo4ide-cell-viewport';

export type CellPopoutIntent =
  | { kind: 'hello' }
  | { kind: 'bye' }
  | { kind: 'select'; formKey: string | null }
  | { kind: 'hide'; formKey: string }
  | { kind: 'unhideAll' }
  | { kind: 'toggleMarkers' }
  | { kind: 'delete'; formKey: string }
  | { kind: 'duplicate'; formKey: string }
  | { kind: 'details'; formKey: string }
  | { kind: 'move'; reference: CellPlacedReference }
  | { kind: 'drop'; cellKey: string; loadVersion: number; payload: BaseObjectDragPayload; point: Point3 }
  | { kind: 'log'; line: string };

export type CellMainMessage =
  | { kind: 'references'; cellKey: string | null; loadVersion: number; references: CellPlacedReference[]; lighting: CellLightingData | null }
  | { kind: 'sync'; hiddenTypes: string[]; hiddenRefs: string[]; selectedKey: string | null }
  | { kind: 'close' };

export type PopoutWindowEvent = { Type: 'PopoutWindow'; Route: string; Open: boolean };

const INTENT_KINDS = new Set<string>([
  'hello', 'bye', 'select', 'hide', 'unhideAll', 'toggleMarkers', 'delete', 'duplicate', 'details', 'move', 'drop', 'log',
]);

const isRecord = (value: unknown): value is Record<string, unknown> =>
  typeof value === 'object' && value !== null && !Array.isArray(value);

const isPoint = (value: unknown): value is Point3 =>
  isRecord(value) && typeof value.x === 'number' && typeof value.y === 'number' && typeof value.z === 'number';

const isReference = (value: unknown): value is CellPlacedReference =>
  isRecord(value) && typeof value.formKey === 'string' && isPoint(value.position) && isRecord(value.rotation);

const isStringArray = (value: unknown): value is string[] =>
  Array.isArray(value) && value.every(item => typeof item === 'string');

const isDrop = (value: Record<string, unknown>): boolean =>
  typeof value.cellKey === 'string' && Number.isInteger(value.loadVersion)
  && isRecord(value.payload) && Array.isArray(value.payload.items) && isPoint(value.point);

export function isCellPopoutIntent(value: unknown): value is CellPopoutIntent {
  if (!isRecord(value) || typeof value.kind !== 'string' || !INTENT_KINDS.has(value.kind)) return false;
  switch (value.kind) {
    case 'hello':
    case 'bye':
    case 'unhideAll':
    case 'toggleMarkers':
      return true;
    case 'select':
      return value.formKey === null || typeof value.formKey === 'string';
    case 'hide':
    case 'delete':
    case 'duplicate':
    case 'details':
      return typeof value.formKey === 'string';
    case 'move':
      return isReference(value.reference);
    case 'drop':
      return isDrop(value);
    case 'log':
      return typeof value.line === 'string';
    default:
      return false;
  }
}

export function isCellMainMessage(value: unknown): value is CellMainMessage {
  if (!isRecord(value)) return false;
  switch (value.kind) {
    case 'references':
      return (value.cellKey === null || typeof value.cellKey === 'string') && Number.isInteger(value.loadVersion)
        && Array.isArray(value.references) && value.references.every(isReference);
    case 'sync':
      return isStringArray(value.hiddenTypes) && isStringArray(value.hiddenRefs)
        && (value.selectedKey === null || typeof value.selectedKey === 'string');
    case 'close':
      return true;
    default:
      return false;
  }
}

export function parsePopoutWindowEvent(value: unknown): PopoutWindowEvent | null {
  if (!isRecord(value) || value.Type !== 'PopoutWindow') return null;
  if (typeof value.Route !== 'string' || typeof value.Open !== 'boolean') return null;
  return { Type: 'PopoutWindow', Route: value.Route, Open: value.Open };
}

export function cellPopoutChannelName(channelId: string | null): string {
  return channelId ? `${CELL_POPOUT_CHANNEL}-${channelId}` : CELL_POPOUT_CHANNEL;
}

export function buildCellPopoutUrl(location: { origin: string; pathname: string }, token: string, channelId: string): string {
  const params = new URLSearchParams();
  if (token) params.set('t', token);
  params.set('ch', channelId);
  return `${location.origin}${location.pathname}${CELL_POPOUT_HASH}?${params.toString()}`;
}

export function buildCellWindowUrl(location: { origin: string; pathname: string }, windowNumber: number): string {
  const id = Math.max(1, Math.floor(windowNumber));
  return `${location.origin}${location.pathname}#/popout/cell-window-${id}`;
}

export function isCellPopoutRoute(hash: string): boolean {
  const route = hash.replace(/^#/, '').split('?')[0];
  return route === `/popout/${CELL_POPOUT_ROUTE}`;
}

type PopoutWindowListener = (event: PopoutWindowEvent) => void;

const popoutWindowListeners = new Set<PopoutWindowListener>();

export function subscribePopoutWindow(listener: PopoutWindowListener): () => void {
  popoutWindowListeners.add(listener);
  return () => {
    popoutWindowListeners.delete(listener);
  };
}

export function emitPopoutWindow(event: PopoutWindowEvent): void {
  for (const listener of [...popoutWindowListeners]) listener(event);
}

import type { HkxBone } from '../core/backend';
import type { RagdollScene } from '../panels/hkx/skeleton/hkxRagdollScene';
import type { MotionState } from '../util/rootMotionView';
import { currentHostToken } from './popoutHostToken';

export const HKX_POPOUT_ROUTE = 'hkx-viewport';
export const HKX_POPOUT_HASH = `#/popout/${HKX_POPOUT_ROUTE}`;
export const HKX_POPOUT_WINDOW_NAME = 'fo4ide-hkx-viewport';
export const HKX_POPOUT_CHANNEL = 'fo4ide-hkx-viewport-popout';

export interface HkxBodySpec {
  nifPath: string;
  textureRoot: string;
}

export interface HkxPopoutScenePayload {
  kind: 'scene';
  bones: HkxBone[] | null;
  ragdoll: RagdollScene | null;
  reference: HkxBone[] | null;
  motion: MotionState | null;
  bodySpec: HkxBodySpec | null;
  frameKey: string;
  clipLabel: string;
  playing: boolean;
  time: number;
  duration: number;
  frameIndex: number;
  frameCount: number;
}

export type HkxMainMessage =
  | HkxPopoutScenePayload
  | { kind: 'close' };

export type HkxPopoutIntent =
  | { kind: 'hello' }
  | { kind: 'bye' }
  | { kind: 'togglePlay' }
  | { kind: 'stepFrame'; delta: number };

export function buildHkxPopoutUrl(
  location: Pick<Location, 'origin' | 'pathname'>,
  token: string | null,
  channelId?: string,
): string {
  const params = new URLSearchParams();
  if (token) params.set('t', token);
  if (channelId) params.set('ch', channelId);
  const query = params.toString() ? `?${params.toString()}` : '';
  return `${location.origin}${location.pathname}${HKX_POPOUT_HASH}${query}`;
}

export function hkxPopoutChannelName(channelId?: string | null): string {
  return channelId ? `${HKX_POPOUT_CHANNEL}-${channelId}` : HKX_POPOUT_CHANNEL;
}

export function readHkxChannelIdFromHash(hash: string): string | null {
  const qIndex = hash.indexOf('?');
  if (qIndex < 0) return null;
  const params = new URLSearchParams(hash.slice(qIndex + 1));
  const value = params.get('ch')?.trim() ?? '';
  return value || null;
}

export function buildWorkspaceWindowUrl(
  location: Pick<Location, 'origin' | 'pathname'>,
  token: string | null,
  windowNumber: number,
): string {
  const safeNum = Math.max(2, Math.floor(windowNumber));
  const query = token ? `?t=${encodeURIComponent(token)}` : '';
  return `${location.origin}${location.pathname}#/popout/workspace-${safeNum}${query}`;
}

const WORKSPACE_COUNTER_KEY = 'fo4ide.workspaceWindowCounter';
let fallbackWorkspaceCounter = 1;

function nextWorkspaceWindowNumber(): number {
  try {
    const raw = Number(localStorage.getItem(WORKSPACE_COUNTER_KEY) || '1');
    const next = Number.isFinite(raw) && raw >= 1 ? Math.floor(raw) + 1 : 2;
    localStorage.setItem(WORKSPACE_COUNTER_KEY, String(next));
    return next;
  } catch {
    fallbackWorkspaceCounter += 1;
    return fallbackWorkspaceCounter;
  }
}

export function openNewWorkspaceWindow(
  location: Pick<Location, 'origin' | 'pathname'> = window.location,
  token: string | null = currentHostToken(),
): string {
  const num = nextWorkspaceWindowNumber();
  const route = `workspace-${num}`;
  const url = buildWorkspaceWindowUrl(location, token, num);
  window.open(url, `fo4ide-${route}`);
  return url;
}

export function isHkxMainMessage(value: unknown): value is HkxMainMessage {
  if (!value || typeof value !== 'object') return false;
  const kind = (value as { kind?: unknown }).kind;
  return kind === 'scene' || kind === 'close';
}

export function isHkxPopoutIntent(value: unknown): value is HkxPopoutIntent {
  if (!value || typeof value !== 'object') return false;
  const kind = (value as { kind?: unknown }).kind;
  if (kind === 'hello' || kind === 'bye' || kind === 'togglePlay') return true;
  if (kind === 'stepFrame') return typeof (value as { delta?: unknown }).delta === 'number';
  return false;
}

import type { HkxBone } from '../../core/backend';

export type WeaponTab = 'scope' | 'fit';

export interface WeaponPaths {
  weapon: string;
  attachment: string;
  skeleton: string;
  animation: string;
  body: string;
  baseClip: string;
}

export interface ClipSourceFields {
  dataFolder: string;
  mo2Instance: string;
  profile: string;
  plugin: string;
  editorId: string;
}

export interface ClipRef {
  name: string;
  path: string;
  base?: string;
}

export interface ClipSet {
  race: string;
  graph: string;
  actor_keywords: string[];
  target_keywords: string[];
  clips: ClipRef[];
}

export interface ClipSearch {
  keywords: string[];
  sets: ClipSet[];
  aim?: string;
  ready?: string;
  notes: string[];
}

export interface ClipCheck {
  clip: ClipRef;
  frames: number;
  bodyChecked: boolean;
  framesWithBody: number;
  worstBody: ClipFrame | null;
  framesWithParts: number;
  worstParts: ClipFrame | null;
  warnings: string[];
  error: string;
}

export interface Offset {
  translation: [number, number, number];
  rotation: [number, number, number];
  scale: number;
}

export const ZERO_OFFSET: Offset = { translation: [0, 0, 0], rotation: [0, 0, 0], scale: 1 };

export interface WeaponOptions {
  offset: Offset;
  time: number;
  connectPoint: string | null;
  target: string;
  attachBone: string;
  cameraBone: string;
  parts: Record<number, string>;
  matchLength: boolean;
  copyPoints: boolean;
  frames: number;
  tolerance: number;
}

export const DEFAULT_OPTIONS: WeaponOptions = {
  offset: ZERO_OFFSET,
  time: 0,
  connectPoint: null,
  target: '',
  attachBone: 'Weapon',
  cameraBone: 'Camera',
  parts: {},
  matchLength: false,
  copyPoints: true,
  frames: 30,
  tolerance: 0,
};

export type RequestMode = 'scope' | 'fit' | 'propose' | 'clipping';

export interface PlacedShape {
  block: number;
  matrix: number[];
  positions?: number[];
}

export interface WeaponRig {
  loaded: boolean;
  animated: boolean;
  duration: number;
  frames: number;
  bones: string[];
  pose: HkxBone[];
}

export interface PartChoice {
  block: number;
  name: string;
  node: string;
  method: string;
  skinned: boolean;
}

export interface ClipFrame {
  time: number;
  body_vertices: number;
  body_depth: number;
  body_part: string;
  base_body_vertices: number;
  base_body_depth: number;
  part_vertices: number;
  part_depth: number;
  part_pair: string;
}

export interface WeaponReport {
  mode: RequestMode;
  warnings: string[];
  offset?: Offset;
  source?: string;
  weapon_shapes?: PlacedShape[];
  attachment_shapes?: PlacedShape[];
  rig?: WeaponRig & { camera?: number[] };
  connect_points?: string[];
  connect_point?: string;
  targets?: string[];
  nodes?: string[];
  parts?: PartChoice[];
  proposal?: { translation: string; rotation: string; scale: string; anchors: string[] };
  frames?: ClipFrame[];
  body_checked?: boolean;
}

export function buildRequest(mode: RequestMode, options: WeaponOptions): string {
  const request: Record<string, unknown> = {
    mode,
    time: options.time,
    attach_bone: options.attachBone,
    camera_bone: options.cameraBone,
  };
  if (mode !== 'propose') request.offset = options.offset;
  if (mode === 'scope') {
    request.target = options.target;
    if (options.connectPoint !== null) request.connect_point = options.connectPoint;
  } else {
    request.parts = Object.entries(options.parts).map(([block, node]) => ({ block: Number(block), node }));
    request.match_length = options.matchLength;
    request.copy_points = options.copyPoints;
  }
  if (mode === 'clipping') {
    request.frames = options.frames;
    request.tolerance = options.tolerance;
  }
  return JSON.stringify(request);
}

export function parseReport(raw: string): WeaponReport {
  const parsed = JSON.parse(raw) as WeaponReport & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  return parsed;
}

export interface ClipSummary {
  framesWithBody: number;
  worstBody: ClipFrame | null;
  framesWithParts: number;
  worstParts: ClipFrame | null;
}

export function summariseClipping(frames: ClipFrame[]): ClipSummary {
  const worst = (rows: ClipFrame[], depth: (row: ClipFrame) => number) =>
    rows.reduce<ClipFrame | null>((best, row) => (best === null || depth(row) > depth(best) ? row : best), null);
  const body = frames.filter(f => f.body_vertices > f.base_body_vertices);
  const parts = frames.filter(f => f.part_vertices > 0);
  return {
    framesWithBody: body.length,
    worstBody: worst(body, f => f.body_depth),
    framesWithParts: parts.length,
    worstParts: worst(parts, f => f.part_depth),
  };
}

export interface SheetReply {
  png: string;
  saved: string | null;
  warnings: string[];
}

export function parseSheet(raw: string): SheetReply {
  const parsed = JSON.parse(raw) as SheetReply & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  return parsed;
}

export function defaultSheet(attachment: string): string {
  const trimmed = attachment.trim();
  return trimmed ? `${trimmed.replace(/\.nif$/i, '')}_sheet.png` : '';
}

export const assetClip = (path: string) => `asset:${path}`;

export function parseClipSearch(raw: string): ClipSearch {
  const parsed = JSON.parse(raw) as ClipSearch & { error?: string };
  if (parsed.error) throw new Error(parsed.error);
  return parsed;
}

export function matchingSets(sets: ClipSet[], filter: string): ClipSet[] {
  const needle = filter.trim().toLowerCase();
  return sets
    .map(set => ({ ...set, clips: set.clips.filter(clip => clip.path.toLowerCase().includes(needle)) }))
    .filter(set => set.clips.length > 0);
}

export function uniqueClips(sets: ClipSet[]): ClipRef[] {
  return [...new Map(sets.flatMap(set => set.clips).map(clip => [clip.path, clip])).values()];
}

export function pairedBase(search: ClipSearch | null, animation: string): string {
  const clip = search?.sets.flatMap(set => set.clips).find(row => assetClip(row.path) === animation);
  return clip?.base ? assetClip(clip.base) : '';
}

export function sourcesJson(fields: ClipSourceFields): string {
  const sources = {
    data_dir: fields.dataFolder.trim(),
    mo2_instance: fields.mo2Instance.trim(),
    profile: fields.profile.trim(),
  };
  return Object.values(sources).some(Boolean) ? JSON.stringify(sources) : '';
}

export function clipCheck(clip: ClipRef, reply: WeaponReport): ClipCheck {
  const frames = reply.frames ?? [];
  return {
    clip,
    ...summariseClipping(frames),
    frames: frames.length,
    bodyChecked: !!reply.body_checked,
    warnings: reply.warnings ?? [],
    error: '',
  };
}

export const failedClipCheck = (clip: ClipRef, error: string): ClipCheck => ({
  clip, frames: 0, bodyChecked: false, framesWithBody: 0, worstBody: null, framesWithParts: 0, worstParts: null,
  warnings: [], error,
});

export function defaultOutput(attachment: string, tab: WeaponTab): string {
  const trimmed = attachment.trim();
  if (!trimmed) return '';
  const suffix = tab === 'scope' ? '_aligned' : '_fitted';
  return /\.nif$/i.test(trimmed) ? trimmed.replace(/\.nif$/i, `${suffix}.nif`) : `${trimmed}${suffix}.nif`;
}

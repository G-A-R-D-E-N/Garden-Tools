import { fo4SchemaTables } from '../../../core/fo4Schema';
import type { Point } from './regionGeometry';

export interface RegionArea {
  edgeFalloff: number;
  points: Point[];
  anam: number | null;
}

export interface RegionObject {
  object: string;
  parentIndex: number;
  density: number;
  clustering: number;
  minSlope: number;
  maxSlope: number;
  flags: number;
  radiusWithParent: number;
  radius: number;
  minHeight: number;
  maxHeight: number;
  sink: number;
  sinkVariance: number;
  sizeVariance: number;
  angleVariance: [number, number, number];
}

export interface RegionWeather {
  weather: string;
  chance: number;
  global: string | null;
}

export interface RegionSound {
  sound: string | null;
  flags: number;
  chance: number;
}

export type RegionMapName = { text: string } | { stringId: number } | null;

export interface RegionEntry {
  source: number | null;
  type: number;
  override: number;
  priority: number;
  music: string | null;
  mapName: RegionMapName;
  objects: RegionObject[];
  grasses: string[];
  weathers: RegionWeather[];
  sounds: RegionSound[];
  lodMultiplier: number | null;
  occlusion: number | null;
}

export interface Region {
  formKey: string;
  editorId: string;
  mapColor: [number, number, number] | null;
  worldspace: string | null;
  areas: RegionArea[];
  entries: RegionEntry[];
}

export interface RegionList {
  worldspace: string;
  regions: Region[];
  unreadable: { formKey: string; error: string }[];
}

export const REGION_ENTRY_TYPES: { type: number; label: string }[] = fo4SchemaTables.regionEntryTypes;

export const entryTypeLabel = (type: number) => REGION_ENTRY_TYPES.find(t => t.type === type)?.label ?? `Type ${type}`;

export const SOUND_FLAGS: { bit: number; label: string }[] = fo4SchemaTables.regionSoundFlags;

export const OBJECT_FLAGS: { bit: number; label: string }[] = fo4SchemaTables.regionObjectFlags;

export const newEntry = (type: number): RegionEntry => ({
  source: null, type, override: 0, priority: 0, music: null, mapName: null,
  objects: [], grasses: [], weathers: [], sounds: [], lodMultiplier: null, occlusion: null,
});

export const newObject = (): RegionObject => ({
  object: '', parentIndex: 0xffff, density: 1, clustering: 1, minSlope: 0, maxSlope: 75, flags: 0,
  radiusWithParent: 0, radius: 0, minHeight: 0, maxHeight: 0, sink: 0, sinkVariance: 0, sizeVariance: 0,
  angleVariance: [0, 0, 0],
});

export const withoutObject = (objects: RegionObject[], index: number): RegionObject[] => objects
  .filter((_, i) => i !== index)
  .map(o => {
    if (o.parentIndex === 0xffff || o.parentIndex < index) return o;
    return { ...o, parentIndex: o.parentIndex === index ? 0xffff : o.parentIndex - 1 };
  });

const isObject = (value: unknown): value is Record<string, unknown> => typeof value === 'object' && value !== null;

export const parseRegionList = (raw: string): RegionList => {
  const parsed: unknown = JSON.parse(raw);
  if (!isObject(parsed) || !Array.isArray(parsed.regions)) throw new Error('unexpected regions reply');
  for (const region of parsed.regions as unknown[]) {
    if (!isObject(region) || typeof region.formKey !== 'string' || !Array.isArray(region.areas) || !Array.isArray(region.entries)) {
      throw new Error('unexpected region in regions reply');
    }
  }
  return {
    worldspace: String(parsed.worldspace ?? ''),
    regions: parsed.regions as Region[],
    unreadable: Array.isArray(parsed.unreadable) ? parsed.unreadable as RegionList['unreadable'] : [],
  };
};

export const entryProblem = (entry: RegionEntry): string | null => {
  if (entry.type === 3 && entry.weathers.some(w => !w.weather.trim())) return 'Every weather row needs a weather FormKey.';
  if (entry.type === 2 && entry.objects.some(o => !o.object.trim())) return 'Every object row needs an object FormKey.';
  if (entry.type === 6 && entry.grasses.some(g => !g.trim())) return 'Every grass row needs a grass FormKey.';
  return null;
};

export const entryForSave = (entry: RegionEntry): RegionEntry => ({
  ...entry,
  music: entry.music?.trim() || null,
  grasses: entry.grasses.map(g => g.trim()),
  weathers: entry.weathers.map(w => ({ ...w, weather: w.weather.trim(), global: w.global?.trim() || null })),
  sounds: entry.sounds.map(s => ({ ...s, sound: s.sound?.trim() || null })),
  objects: entry.objects.map(o => ({ ...o, object: o.object.trim() })),
});

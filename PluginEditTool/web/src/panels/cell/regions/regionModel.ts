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

export const REGION_ENTRY_TYPES: { type: number; label: string }[] = [
  { type: 3, label: 'Weather' },
  { type: 7, label: 'Sound' },
  { type: 4, label: 'Map' },
  { type: 2, label: 'Objects' },
  { type: 6, label: 'Grass' },
  { type: 5, label: 'Land' },
];

export const entryTypeLabel = (type: number) => REGION_ENTRY_TYPES.find(t => t.type === type)?.label ?? `Type ${type}`;

export const SOUND_FLAGS = [
  { bit: 0x1, label: 'Pleasant' },
  { bit: 0x2, label: 'Cloudy' },
  { bit: 0x4, label: 'Rainy' },
  { bit: 0x8, label: 'Snowy' },
];

export const OBJECT_FLAGS = [
  { bit: 0x01, label: 'Conform to slope' },
  { bit: 0x02, label: 'Paint vertices' },
  { bit: 0x04, label: 'Size variance +/-' },
  { bit: 0x08, label: 'X +/-' },
  { bit: 0x10, label: 'Y +/-' },
  { bit: 0x20, label: 'Z +/-' },
  { bit: 0x40, label: 'Tree' },
  { bit: 0x80, label: 'Huge rock' },
];

export const newEntry = (type: number): RegionEntry => ({
  source: null, type, override: 0, priority: 0, music: null, mapName: type === 4 ? { text: '' } : null,
  objects: [], grasses: [], weathers: [], sounds: [], lodMultiplier: null, occlusion: null,
});

export const newObject = (): RegionObject => ({
  object: '', parentIndex: 0xffff, density: 1, clustering: 1, minSlope: 0, maxSlope: 75, flags: 0,
  radiusWithParent: 0, radius: 0, minHeight: 0, maxHeight: 0, sink: 0, sinkVariance: 0, sizeVariance: 0,
  angleVariance: [0, 0, 0],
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

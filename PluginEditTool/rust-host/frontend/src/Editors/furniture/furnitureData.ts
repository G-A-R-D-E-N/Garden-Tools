import type { HelpTopic } from '../help/helpTopic';
import { fieldOf, oneOf, startsWith, type Hints, type Section, type Snapshot } from '../record/recordModel';

export const MAX_MARKERS = 22;
export const ENTRY_TYPE_FLAGS = ['Front', 'Rear', 'Right', 'Left', 'Other'].map((name, bit) => ({ bit, name }));
export const ENTRY_POINT_FLAGS = ['Front', 'Behind', 'Right', 'Left', 'Up'].map((name, bit) => ({ bit, name }));

export interface FurnitureMarker {
  enabled: boolean;
  offsetX: number;
  offsetY: number;
  offsetZ: number;
  rotationZ: number;
  entryTypes: number;
  keyword: string;
}

export interface MarkerSet { markers: FurnitureMarker[]; suffix: '' | 'Below125'; entryTypes: boolean }

const MARKER_BASES = /^Marker(OffsetX|OffsetY|OffsetZ|RotationZ|EntryTypes|Keyword)(Below125)?$/;

export const FURNITURE_SECTIONS: Section[] = [
  { id: 'general', title: 'General',
    match: base => base.startsWith('ModelInfo') || oneOf('EDID', 'Full', 'Name', 'ActivateText', 'ColorRemappingIndex', 'MarkerColor', 'Model', 'MarkerModel', 'Keywords', 'Flags', 'PreviewTransform', 'MaterialSwap', 'NativeTerminal', 'ForcedLocRefType', 'AttachParentSlots')(base) },
  { id: 'use', title: 'Use', hint: 'What the furniture is for: a workbench type, the item it gives, the water it offers and its interaction flags.',
    match: oneOf('BenchType', 'AssociatedForm', 'DrinkingWaterType', 'ActiveMarkers') },
  { id: 'markers', title: 'Markers', custom: true,
    hint: 'Where an actor sits, lies or leans, relative to the furniture, and which sides they can get on from. Adding, removing or moving a marker rewrites the whole list, and the entry point rows keep their marker numbers, so check them after a move.',
    match: base => MARKER_BASES.test(base) },
  { id: 'entry', title: 'Entry points', custom: true,
    hint: 'Per-marker entry data the animation system reads: which marker each row is for and which entry points it turns off or allows.',
    match: oneOf('Markers', 'MarkerIndex', 'MarkerDisabledPoints', 'MarkerEntryPointList', 'MarkerEntryType', 'MarkerEntryPoints') },
  { id: 'items', title: 'Items', custom: true, hint: 'Items the furniture holds, such as the parts a workbench starts with.',
    match: oneOf('Items', 'ItemTotal', 'ItemObject', 'ItemCount') },
  { id: 'properties', title: 'Properties', match: startsWith('Propert') },
  { id: 'templates', title: 'Object templates', match: startsWith('ObjectTemplate') },
  { id: 'bounds', title: 'Bounds', match: startsWith('Bound') },
  { id: 'damage', title: 'Destruction', match: startsWith('Destruction') },
];

export const FURNITURE_HINTS: Hints = {
  Full: { label: 'Name' },
  MarkerModel: { label: 'Marker model' },
  Keywords: { label: 'Keywords', list: true, always: true },
  AttachParentSlots: { label: 'Attach parent slots', list: true },
  ActiveMarkers: { label: 'Interaction points and flags', note: 'The first 22 bits turn markers on and off. The Markers tab changes them for you.' },
  BenchType: { label: 'Workbench type' },
  AssociatedForm: { label: 'Associated item' },
  DrinkingWaterType: { label: 'Drinking water' },
};

export function markersOf(snap: Snapshot): MarkerSet {
  const legacy = (snap.counts.get('MarkerOffsetXBelow125') ?? 0) > 0 && (snap.counts.get('MarkerOffsetX') ?? 0) === 0;
  const suffix = legacy ? 'Below125' : '';
  const count = snap.counts.get(`MarkerOffsetX${suffix}`) ?? 0;
  const active = Number(fieldOf(snap, 'ActiveMarkers')?.value ?? '0') >>> 0;
  const number = (base: string, index: number) => {
    const value = Number(fieldOf(snap, `${base}${suffix}`, index)?.value ?? '0');
    return Number.isFinite(value) ? value : 0;
  };
  const markers: FurnitureMarker[] = [];
  for (let index = 0; index < count; index++) {
    markers.push({
      enabled: index < MAX_MARKERS && (active & (1 << index)) !== 0,
      offsetX: number('MarkerOffsetX', index),
      offsetY: number('MarkerOffsetY', index),
      offsetZ: number('MarkerOffsetZ', index),
      rotationZ: number('MarkerRotationZ', index),
      entryTypes: legacy ? 0 : Number(fieldOf(snap, 'MarkerEntryTypes', index)?.value ?? '0'),
      keyword: fieldOf(snap, `MarkerKeyword${suffix}`, index)?.value ?? '',
    });
  }
  return { markers, suffix, entryTypes: !legacy };
}

export function markersPayload(set: MarkerSet, markers: FurnitureMarker[]): string {
  return JSON.stringify(markers.map(m => ({
    enabled: m.enabled, offsetX: m.offsetX, offsetY: m.offsetY, offsetZ: m.offsetZ, rotationZ: m.rotationZ,
    ...(set.entryTypes ? { entryTypes: m.entryTypes & 0xff } : {}),
  })));
}

export const toggledBit = (active: number, index: number) => ((active >>> 0) ^ (1 << index)) >>> 0;

export interface PlanPoint { index: number; x: number; y: number; tipX: number; tipY: number; enabled: boolean }

// Invariant: the plan looks down the furniture's Z axis with +Y up the page, and a marker faces along (sin r, cos r) for rotation r in radians.
export function planOf(markers: FurnitureMarker[], size: number): { points: PlanPoint[]; reach: number } {
  const reach = Math.max(64, ...markers.map(m => Math.max(Math.abs(m.offsetX), Math.abs(m.offsetY)))) * 1.2;
  const scale = (size / 2) / reach;
  const centre = size / 2;
  const tip = Math.min(18, size / 10);
  const points = markers.map((m, index) => {
    const x = centre + m.offsetX * scale;
    const y = centre - m.offsetY * scale;
    return { index, x, y, tipX: x + Math.sin(m.rotationZ) * tip, tipY: y - Math.cos(m.rotationZ) * tip, enabled: m.enabled };
  });
  return { points, reach };
}

export const FURNITURE_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'furniture-marker',
    title: 'Furniture markers',
    body: 'A furniture marker is one place an actor can use the furniture: a seat, a bed side or a lean spot. Its offset is measured from the furniture\'s origin in game units, and its rotation turns it about the up axis in radians. Only markers whose interaction point is turned on can be used. A record holds at most 22 markers.',
    related: ['furniture-entry'],
  },
  {
    id: 'furniture-entry',
    title: 'Furniture entry points',
    body: 'Entry types say from which sides an actor may get onto a marker: front, rear, right, left or other. The entry point rows below the markers carry the same idea for the animation system, with a marker index and the entry points that are turned off.',
    related: ['furniture-marker'],
  },
];

import { fo4SchemaTables } from '../../../core/fo4Schema';

export interface WorldFlag {
  bit: number;
  label: string;
}

export const WORLD_FLAGS: WorldFlag[] = fo4SchemaTables.worldspaceFlags;

export const PARENT_FLAGS: WorldFlag[] = fo4SchemaTables.worldspaceParentFlags;

export const toggleWorldFlag = (value: number | null, bit: number, on: boolean): number =>
  on ? (value ?? 0) | bit : (value ?? 0) & ~bit;

export interface WorldSection {
  title: string;
  names: string[];
  flags?: { name: string; label: string; bits: WorldFlag[] };
}

export const WORLD_SECTIONS: WorldSection[] = [
  { title: 'Parent worldspace', names: ['Parent'], flags: { name: 'ParentFlags', label: 'Inherit from parent', bits: PARENT_FLAGS } },
  { title: 'Environment', names: ['Climate', 'Water', 'LightingTemplate', 'Music', 'EncounterZone', 'Location'] },
  { title: 'Default heights', names: ['DefaultLandHeight', 'DefaultWaterHeight', 'LodWater', 'LodWaterHeight', 'LodMultiplier'] },
  { title: 'Map data', names: ['MapUsable', 'MapNW', 'MapSE', 'MapOffset', 'MapImage', 'FixedCenter'] },
  { title: 'Bounds', names: ['BoundsMin', 'BoundsMax'] },
  { title: 'Flags', names: [], flags: { name: 'Flags', label: 'Worldspace flags', bits: WORLD_FLAGS } },
];

export function splitWorldSections<T extends { name: string }>(descriptors: T[]): { section: WorldSection; descriptors: T[] }[] {
  const known = new Set(WORLD_SECTIONS.flatMap(section => [...section.names, ...(section.flags ? [section.flags.name] : [])]));
  const out = WORLD_SECTIONS.map(section => ({
    section,
    descriptors: descriptors.filter(d => section.names.includes(d.name)),
  }));
  const other = descriptors.filter(d => !known.has(d.name));
  if (other.length > 0) out.push({ section: { title: 'Other properties', names: other.map(d => d.name) }, descriptors: other });
  return out;
}

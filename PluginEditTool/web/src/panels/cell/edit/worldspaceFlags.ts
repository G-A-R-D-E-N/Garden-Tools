export interface WorldFlag {
  bit: number;
  label: string;
}

export const WORLD_FLAGS: WorldFlag[] = [
  { bit: 0x01, label: 'Small world' },
  { bit: 0x02, label: "Can't fast travel" },
  { bit: 0x08, label: 'No LOD water' },
  { bit: 0x10, label: 'No landscape' },
  { bit: 0x20, label: 'No sky' },
  { bit: 0x40, label: 'Fixed dimensions' },
  { bit: 0x80, label: 'No grass' },
];

export const PARENT_FLAGS: WorldFlag[] = [
  { bit: 0x01, label: 'Use land data' },
  { bit: 0x02, label: 'Use LOD data' },
  { bit: 0x04, label: 'Use map data' },
  { bit: 0x08, label: 'Use water data' },
  { bit: 0x10, label: 'Use climate data' },
  { bit: 0x40, label: 'Use sky cell' },
];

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

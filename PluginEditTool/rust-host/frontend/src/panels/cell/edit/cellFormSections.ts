import type { CellPropertiesResult, CellPropertyDescriptor } from '../../../core/backend';
import {
  CELL_FLAGS, FLAGS32_MAX, FLAGS_MAX, LIGHTING_INHERIT_FLAGS, RECORD_FLAGS, type CellFlag,
} from '../../../util/cellPropertyValues';

export type CellFormId = 'common' | 'lighting' | 'ownership' | 'exterior' | 'other';

export interface CellFormSection {
  id: CellFormId;
  title: string;
  names: readonly string[];
}

export const CELL_FORM_SECTIONS: readonly CellFormSection[] = [
  {
    id: 'common',
    title: 'Common data',
    names: [
      'Flags', 'RecordFlags', 'Water', 'WaterHeight', 'Location', 'EncounterZone', 'MusicType', 'AcousticSpace',
      'SkyWeatherRegion', 'GodRays', 'LockList',
    ],
  },
  {
    id: 'lighting',
    title: 'Lighting',
    names: [
      'LightingTemplate', 'LightingInherits', 'LightingAmbient', 'LightingDirectional', 'LightingFogNearColor',
      'LightingFogFarColor', 'LightingFogNear', 'LightingFogFar', 'LightingFogMax', 'LightingFogPower',
      'LightingFogClipDistance', 'LightingDirectionalRotationXY', 'LightingDirectionalRotationZ',
      'LightingDirectionalFade', 'LightingLightFadeBegin', 'LightingLightFadeEnd', 'ImageSpace',
    ],
  },
  { id: 'ownership', title: 'Ownership', names: ['Owner', 'OwnerRank'] },
  {
    id: 'exterior',
    title: 'Exterior',
    names: [
      'Regions', 'ExteriorLodWorldspace', 'ExteriorLodOffsetX', 'ExteriorLodOffsetY', 'ExteriorLodOffsetZ',
    ],
  },
];

export interface FlagTable {
  flags: CellFlag[];
  max: number;
  unknownBits: boolean;
}

export const FLAG_TABLES: Record<string, FlagTable> = {
  Flags: { flags: CELL_FLAGS, max: FLAGS_MAX, unknownBits: true },
  RecordFlags: { flags: RECORD_FLAGS, max: FLAGS32_MAX, unknownBits: false },
  LightingInherits: { flags: LIGHTING_INHERIT_FLAGS, max: FLAGS32_MAX, unknownBits: false },
};

const hasValue = (properties: CellPropertiesResult, name: string): boolean => {
  const value = properties.values[name];
  return value !== null && value !== undefined;
};

export const showsExterior = (properties: CellPropertiesResult): boolean => properties.gridX !== null;

const isXcllField = (name: string): boolean => name.startsWith('Lighting') && name !== 'LightingTemplate';

export const hidesXcll = (properties: CellPropertiesResult): boolean =>
  typeof properties.gridX === 'number'
  && !properties.descriptors.some(d => isXcllField(d.name) && hasValue(properties, d.name));

export interface ResolvedSection {
  id: CellFormId;
  title: string;
  descriptors: CellPropertyDescriptor[];
}

export function resolveSections(properties: CellPropertiesResult): ResolvedSection[] {
  const byName = new Map(properties.descriptors.map(d => [d.name, d]));
  const claimed = new Set<string>();
  const sections: ResolvedSection[] = [];
  const hideXcll = hidesXcll(properties);
  for (const section of CELL_FORM_SECTIONS) {
    const descriptors = section.names.flatMap(n => { const d = byName.get(n); return d ? [d] : []; });
    descriptors.forEach(d => claimed.add(d.name));
    const shown = descriptors.filter(d => !(hideXcll && isXcllField(d.name)));
    const visible = section.id !== 'exterior' || showsExterior(properties);
    if (visible && shown.length > 0) sections.push({ id: section.id, title: section.title, descriptors: shown });
  }
  const other = properties.descriptors.filter(d => !claimed.has(d.name));
  if (other.length > 0) sections.push({ id: 'other', title: 'Other properties', descriptors: other });
  return sections;
}

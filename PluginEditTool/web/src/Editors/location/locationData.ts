import type { HelpTopic } from '../help/helpTopic';
import { matching, oneOf, type Hints, type Section } from '../record/recordModel';

export interface RefColumn { base: string; label: string }
export interface RefTable { title: string; columns: RefColumn[] }

const placed = (prefix: string, kind: 'Persist' | 'Special'): RefColumn[] => [
  ...(kind === 'Special' ? [{ base: `${prefix}SpecialReferenceType`, label: 'Type' }] : []),
  { base: `${prefix}${kind}Reference`, label: 'Reference' },
  { base: `${prefix}${kind}ReferenceWorldOrCell`, label: 'World or cell' },
  { base: `${prefix}${kind}ReferenceGridX`, label: 'Grid X' },
  { base: `${prefix}${kind}ReferenceGridY`, label: 'Grid Y' },
];

const unique = (prefix: string): RefColumn[] => [
  { base: `${prefix}UniqueNpc`, label: 'Actor base' },
  { base: `${prefix}UniqueActor`, label: 'Placed actor' },
  { base: `${prefix}UniqueLocation`, label: 'Editor location' },
];

const enableParents = (prefix: string): RefColumn[] => [
  { base: `${prefix}EnableParentReference`, label: 'Reference' },
  { base: `${prefix}EnableParent`, label: 'Enable parent' },
  { base: `${prefix}EnableParentFlags`, label: 'Flags' },
];

export const LOCATION_TABLES: Record<string, RefTable[]> = {
  persistent: [
    { title: 'Added by this plugin', columns: placed('Added', 'Persist') },
    { title: 'From the masters', columns: placed('Master', 'Persist') },
    { title: 'Removed by this plugin', columns: [{ base: 'RemovedPersistReference', label: 'Reference' }] },
  ],
  unique: [
    { title: 'Added by this plugin', columns: unique('Added') },
    { title: 'From the masters', columns: unique('Master') },
    { title: 'Removed by this plugin', columns: [{ base: 'RemovedUniqueNpc', label: 'Actor base' }] },
  ],
  special: [
    { title: 'Added by this plugin', columns: placed('Added', 'Special') },
    { title: 'From the masters', columns: placed('Master', 'Special') },
    { title: 'Removed by this plugin', columns: [{ base: 'RemovedSpecialReference', label: 'Reference' }] },
  ],
  enable: [
    { title: 'Initially disabled, added by this plugin', columns: [{ base: 'AddedInitiallyDisabledReference', label: 'Reference' }] },
    { title: 'Initially disabled, from the masters', columns: [{ base: 'MasterInitiallyDisabledReference', label: 'Reference' }] },
    { title: 'Enable parents, added by this plugin', columns: enableParents('Added') },
    { title: 'Enable parents, from the masters', columns: enableParents('Master') },
  ],
};

const REBUILT = 'The game builds this from the references placed in the world. Use Rebuild from references after you move, add or remove references.';

export const LOCATION_SECTIONS: Section[] = [
  { id: 'general', title: 'General',
    match: oneOf('EDID', 'Full', 'Name', 'Keywords', 'ParentLocation', 'Music', 'UnreportedCrimeFaction', 'WorldLocationMarkerRef', 'WorldLocationRadius', 'ActorFadeMult', 'ColorRed', 'ColorGreen', 'ColorBlue', 'ColorAlpha') },
  { id: 'persistent', title: 'Persistent references', hint: `References that stay loaded and belong to this location. ${REBUILT}`, match: matching(/PersistReference/), custom: true },
  { id: 'unique', title: 'Unique actors', hint: `Unique actors whose editor location is here, so the game knows where they live. ${REBUILT}`, match: matching(/Unique/), custom: true },
  { id: 'special', title: 'Special references', hint: `References marked with a location ref type, such as a boss or a map marker, that quests can find by type. ${REBUILT}`, match: matching(/SpecialReference/), custom: true },
  { id: 'enable', title: 'Enable parents', hint: `References that start disabled, and the enable parents of references here. ${REBUILT}`, match: matching(/InitiallyDisabled|EnableParent/), custom: true },
  { id: 'cells', title: 'World cells', hint: `The worldspaces whose exterior cells belong to this location. ${REBUILT}`, match: matching(/WorldspaceCell/) },
];

export const LOCATION_HINTS: Hints = {
  Full: { label: 'Name' },
  ParentLocation: { label: 'Parent location' },
  UnreportedCrimeFaction: { label: 'Unreported crime faction' },
  WorldLocationMarkerRef: { label: 'Map marker reference' },
  WorldLocationRadius: { label: 'Map marker radius' },
  ActorFadeMult: { label: 'Actor fade multiplier' },
  AddedWorldspaceCellWorld: { label: 'Added world', readonly: true },
  MasterWorldspaceCellWorld: { label: 'World from the masters', readonly: true },
  RemovedWorldspaceCellWorld: { label: 'Removed world', readonly: true },
};

export interface RebuildResult {
  locations: string[]; overridesCreated: number; persistent: number; special: number; unique: number; removed: number; cells?: number;
}

export function rebuildSummary(plugin: string, result: RebuildResult): string {
  const n = result.locations.length;
  if (n === 0) return `Nothing to change. The location lists in ${plugin} already match its references.`;
  const where = n === 1 ? '1 location' : `${n} locations`;
  const copies = result.overridesCreated === 1 ? ', 1 of them copied from a master' : result.overridesCreated > 1 ? `, ${result.overridesCreated} of them copied from a master` : '';
  return `Updated ${where} in ${plugin}${copies}. Save the plugin to keep the change.`;
}

export const LOCATION_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'location-overview',
    title: 'Locations',
    body: 'A location groups cells and references into a place the game knows by name, such as a settlement or a dungeon. Quests, encounter zones and the map use it. A location can sit inside a parent location.',
    related: ['location-refs'],
  },
  {
    id: 'location-refs',
    title: 'Location reference data',
    body: 'Each location keeps lists of its persistent references, unique actors, special references and enable parents. The Creation Kit fills these in for you from what is placed in the world. Rebuild from references does the same for every location this plugin touches: it reads each reference in the plugin and in the cells it changes, finds the location it belongs to, and writes what this plugin adds and removes. Exterior cells this plugin gives a location are listed the same way. The lists from the masters stay as they are.',
    related: ['location-overview'],
  },
];

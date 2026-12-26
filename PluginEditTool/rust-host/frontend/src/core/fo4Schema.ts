import { useEffect, useSyncExternalStore } from 'react';
import { getRecords } from './backend';
import type { RecordsHost } from './hosts/recordFlags';

export interface SchemaFlagEntry {
  bit: number;
  label: string;
  short?: string;
  help?: string;
  locked?: boolean;
}

export interface SchemaReplyFlagEntry {
  bit: number;
  label: string;
  short: string;
  help: string;
}

export interface SchemaEnumEntry {
  type: number;
  label: string;
}

export interface Fo4SchemaTables {
  dialogueReplyFlags: SchemaReplyFlagEntry[];
  questStageFlags: SchemaFlagEntry[];
  questLogEntryFlags: SchemaFlagEntry[];
  questObjectiveFlags: SchemaFlagEntry[];
  questAliasKinds: string[];
  sceneActionTypes: SchemaEnumEntry[];
  sceneActionFlags: SchemaFlagEntry[];
  scenePhaseFlags: SchemaFlagEntry[];
  sceneActorFlags: SchemaFlagEntry[];
  sceneActorBehaviorFlags: SchemaFlagEntry[];
  sceneFlags: SchemaFlagEntry[];
  worldspaceFlags: SchemaFlagEntry[];
  worldspaceParentFlags: SchemaFlagEntry[];
  regionEntryTypes: SchemaEnumEntry[];
  regionSoundFlags: SchemaFlagEntry[];
  regionObjectFlags: SchemaFlagEntry[];
  cellFlags: SchemaFlagEntry[];
  cellRecordFlags: SchemaFlagEntry[];
  cellLightingInheritFlags: SchemaFlagEntry[];
}

function emptyTables(): Fo4SchemaTables {
  return {
    dialogueReplyFlags: [],
    questStageFlags: [],
    questLogEntryFlags: [],
    questObjectiveFlags: [],
    questAliasKinds: [],
    sceneActionTypes: [],
    sceneActionFlags: [],
    scenePhaseFlags: [],
    sceneActorFlags: [],
    sceneActorBehaviorFlags: [],
    sceneFlags: [],
    worldspaceFlags: [],
    worldspaceParentFlags: [],
    regionEntryTypes: [],
    regionSoundFlags: [],
    regionObjectFlags: [],
    cellFlags: [],
    cellRecordFlags: [],
    cellLightingInheritFlags: [],
  };
}

export const fo4SchemaTables: Fo4SchemaTables = emptyTables();

let version = 0;
let loaded = false;
let loadError: string | null = null;
let inflight: Promise<Fo4SchemaTables> | null = null;
const listeners = new Set<() => void>();

function notify(): void {
  version += 1;
  for (const listener of listeners) listener();
}

function replaceArray<T>(target: T[], next: readonly T[] | undefined): void {
  target.splice(0, target.length, ...(Array.isArray(next) ? next : []));
}

function applyTables(next: Partial<Fo4SchemaTables>): void {
  replaceArray(fo4SchemaTables.dialogueReplyFlags, next.dialogueReplyFlags);
  replaceArray(fo4SchemaTables.questStageFlags, next.questStageFlags);
  replaceArray(fo4SchemaTables.questLogEntryFlags, next.questLogEntryFlags);
  replaceArray(fo4SchemaTables.questObjectiveFlags, next.questObjectiveFlags);
  replaceArray(fo4SchemaTables.questAliasKinds, next.questAliasKinds);
  replaceArray(fo4SchemaTables.sceneActionTypes, next.sceneActionTypes);
  replaceArray(fo4SchemaTables.sceneActionFlags, next.sceneActionFlags);
  replaceArray(fo4SchemaTables.scenePhaseFlags, next.scenePhaseFlags);
  replaceArray(fo4SchemaTables.sceneActorFlags, next.sceneActorFlags);
  replaceArray(fo4SchemaTables.sceneActorBehaviorFlags, next.sceneActorBehaviorFlags);
  replaceArray(fo4SchemaTables.sceneFlags, next.sceneFlags);
  replaceArray(fo4SchemaTables.worldspaceFlags, next.worldspaceFlags);
  replaceArray(fo4SchemaTables.worldspaceParentFlags, next.worldspaceParentFlags);
  replaceArray(fo4SchemaTables.regionEntryTypes, next.regionEntryTypes);
  replaceArray(fo4SchemaTables.regionSoundFlags, next.regionSoundFlags);
  replaceArray(fo4SchemaTables.regionObjectFlags, next.regionObjectFlags);
  replaceArray(fo4SchemaTables.cellFlags, next.cellFlags);
  replaceArray(fo4SchemaTables.cellRecordFlags, next.cellRecordFlags);
  replaceArray(fo4SchemaTables.cellLightingInheritFlags, next.cellLightingInheritFlags);
}

export function setFo4Schemas(next: Partial<Fo4SchemaTables>): void {
  applyTables(next);
  loaded = true;
  loadError = null;
  notify();
}

export function resetFo4Schemas(): void {
  applyTables(emptyTables());
  loaded = false;
  loadError = null;
  inflight = null;
  notify();
}

export function isFo4SchemasLoaded(): boolean {
  return loaded;
}

export function isCellFlagsSchemaLoaded(): boolean {
  return loaded && fo4SchemaTables.cellFlags.length > 0;
}

export function getFo4SchemaLoadError(): string | null {
  return loadError;
}

export function parseFo4Schemas(raw: string | object): Partial<Fo4SchemaTables> {
  const parsed: unknown = typeof raw === 'string' ? JSON.parse(raw) : raw;
  if (typeof parsed !== 'object' || parsed === null || Array.isArray(parsed)) {
    throw new Error('GetSchemaTables returned an unexpected shape.');
  }
  return parsed as Partial<Fo4SchemaTables>;
}

export function loadFo4Schemas(host?: Pick<RecordsHost, 'GetSchemaTables'>): Promise<Fo4SchemaTables> {
  if (loaded) return Promise.resolve(fo4SchemaTables);
  if (inflight) return inflight;
  const records = host ?? getRecords();
  if (!records?.GetSchemaTables) {
    loadError = 'Editor schema host (GetSchemaTables) is unavailable.';
    console.error('[fo4Schema]', loadError);
    notify();
    return Promise.resolve(fo4SchemaTables);
  }
  loadError = null;
  inflight = records.GetSchemaTables()
    .then(raw => {
      setFo4Schemas(parseFo4Schemas(raw));
      inflight = null;
      return fo4SchemaTables;
    })
    .catch((err: unknown) => {
      const detail = err instanceof Error ? err.message : String(err);
      loadError = `Failed to load Fallout 4 editor schemas: ${detail}`;
      console.error('[fo4Schema]', loadError, err);
      inflight = null;
      notify();
      return fo4SchemaTables;
    });
  return inflight;
}

function subscribe(listener: () => void): () => void {
  listeners.add(listener);
  return () => { listeners.delete(listener); };
}

export function useFo4SchemaVersion(): number {
  const current = useSyncExternalStore(subscribe, () => version, () => version);
  useEffect(() => {
    if (!loaded && !inflight) void loadFo4Schemas();
  }, []);
  return current;
}

export function useFo4SchemaError(): string | null {
  return useSyncExternalStore(subscribe, () => loadError, () => loadError);
}

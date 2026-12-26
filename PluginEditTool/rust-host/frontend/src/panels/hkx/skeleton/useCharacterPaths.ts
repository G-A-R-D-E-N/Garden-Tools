import { useState } from 'react';
import type { HkxCharacterPaths } from './hkxCharacterClient';
import { overrideSummaryText } from './sourceOverrides';

const emptyPaths: HkxCharacterPaths = {
  skeleton: '', ragdoll: '', mapper: '', bodyNif: '', skeletonNif: '', projectHkx: '', dataFolder: '', mo2Instance: '', mo2Profile: '',
};
const AUTO_KEYS = ['skeleton', 'ragdoll', 'mapper', 'bodyNif', 'skeletonNif', 'projectHkx'] as const;

export const trimAll = <T extends object>(value: T): T =>
  Object.fromEntries(Object.entries(value).map(([k, v]) => [k, typeof v === 'string' ? v.trim() : v])) as T;

type InputEvent = { target: { value: string } };

export function useCharacterPaths(defaultDataFolder: string, defaultMo2Instance: string, autoPaths?: Partial<HkxCharacterPaths>) {
  const [paths, setPaths] = useState<HkxCharacterPaths>(emptyPaths);
  const [editedFields, setEditedFields] = useState<Partial<Record<keyof HkxCharacterPaths, boolean>>>({});
  const [editedDataFolder, setEditedDataFolder] = useState(false);
  const [editedMo2Instance, setEditedMo2Instance] = useState(false);

  const shownDataFolder = editedDataFolder ? paths.dataFolder : defaultDataFolder;
  const shownMo2Instance = editedMo2Instance ? paths.mo2Instance : defaultMo2Instance;
  const effective: HkxCharacterPaths = { ...paths };
  for (const key of AUTO_KEYS) {
    if (!editedFields[key]) effective[key] = autoPaths?.[key] || paths[key];
  }
  const trimmedRaw = trimAll(effective);
  const trimmed: HkxCharacterPaths = {
    ...trimmedRaw,
    dataFolder: shownDataFolder.trim(),
    mo2Instance: shownMo2Instance.trim(),
  };
  const summary = overrideSummaryText({
    custom: editedDataFolder || editedMo2Instance || trimmedRaw.mo2Profile !== '',
    dataEdited: editedDataFolder,
    mo2Edited: editedMo2Instance,
    defaultData: defaultDataFolder,
    defaultMo2: defaultMo2Instance,
    idle: 'Game / MO2 paths (optional, for clip links)',
  });

  const setPath = (key: keyof HkxCharacterPaths) => (e: InputEvent) => {
    setEditedFields(prev => ({ ...prev, [key]: true }));
    setPaths(p => ({ ...p, [key]: e.target.value }));
  };
  const setDataFolder = (e: InputEvent) => { setEditedDataFolder(true); setPath('dataFolder')(e); };
  const setMo2Instance = (e: InputEvent) => { setEditedMo2Instance(true); setPath('mo2Instance')(e); };

  return {
    effective, trimmed, shownDataFolder, shownMo2Instance, mo2Profile: paths.mo2Profile, summary,
    setPath, setDataFolder, setMo2Instance,
  };
}

export type CharacterPaths = ReturnType<typeof useCharacterPaths>;

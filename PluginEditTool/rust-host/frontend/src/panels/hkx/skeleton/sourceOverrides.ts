interface OverrideState {
  custom: boolean;
  dataEdited: boolean;
  mo2Edited: boolean;
  defaultData: string;
  defaultMo2: string;
  idle: string;
}

export function overrideSummaryText({ custom, dataEdited, mo2Edited, defaultData, defaultMo2, idle }: OverrideState): string {
  const hasData = defaultData.trim() !== '';
  const hasMo2 = defaultMo2.trim() !== '';
  if (!custom) return hasData || hasMo2 ? 'Game / MO2 paths: using global Settings' : idle;
  if (!mo2Edited && hasMo2) return 'Game / MO2 paths: custom overrides active (global MO2 still active)';
  if (!dataEdited && hasData) return 'Game / MO2 paths: custom overrides active (global Data folder still active)';
  return 'Game / MO2 paths: custom overrides active';
}

export interface SourceOverrides {
  dataFolder: string | null;
  mo2Folder: string | null;
  profile: string;
}

export const NO_OVERRIDES: SourceOverrides = { dataFolder: null, mo2Folder: null, profile: '' };

export const sourcesOf = ({ dataFolder, mo2Folder, profile }: SourceOverrides, defaultData: string, defaultMo2: string) => ({
  dataFolder: (dataFolder ?? defaultData).trim(),
  mo2Folder: (mo2Folder ?? defaultMo2).trim(),
  profile: profile.trim(),
});

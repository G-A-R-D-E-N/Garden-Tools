import { overrideSummaryText, type SourceOverrides } from './sourceOverrides';

export default function HkxSourceOverrideFields({
  overrides, onChange, defaultDataFolder, defaultMo2Instance, off, labels, mo2Placeholder = 'MO2 instance folder (optional)',
}: {
  overrides: SourceOverrides;
  onChange: (next: SourceOverrides) => void;
  defaultDataFolder: string;
  defaultMo2Instance: string;
  off: boolean;
  labels: { data: string; mo2: string; profile: string };
  mo2Placeholder?: string;
}) {
  const { dataFolder, mo2Folder, profile } = overrides;
  const summary = overrideSummaryText({
    custom: dataFolder !== null || mo2Folder !== null || profile.trim() !== '',
    dataEdited: dataFolder !== null,
    mo2Edited: mo2Folder !== null,
    defaultData: defaultDataFolder,
    defaultMo2: defaultMo2Instance,
    idle: 'Game / MO2 paths (configure or override)',
  });
  return (
    <details className="hkx-override">
      <summary>{summary}</summary>
      <div className="hkx-override-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Data folder</span>
          <input value={dataFolder ?? defaultDataFolder} disabled={off} aria-label={labels.data}
                 placeholder="Fallout 4 Data folder"
                 onChange={e => onChange({ ...overrides, dataFolder: e.target.value })} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">MO2 instance folder</span>
          <input value={mo2Folder ?? defaultMo2Instance} disabled={off} aria-label={labels.mo2}
                 placeholder={mo2Placeholder}
                 onChange={e => onChange({ ...overrides, mo2Folder: e.target.value })} />
        </div>
        <div className="hkx-field">
          <span className="hkx-field-label">MO2 profile</span>
          <input value={profile} disabled={off} aria-label={labels.profile}
                 placeholder="MO2 profile (default: selected)"
                 onChange={e => onChange({ ...overrides, profile: e.target.value })} />
        </div>
      </div>
    </details>
  );
}

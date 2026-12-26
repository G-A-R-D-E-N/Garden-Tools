import { useState } from 'react';
import { ListChecks } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import HkxSourceOverrideFields from '../skeleton/HkxSourceOverrideFields';
import { NO_OVERRIDES, sourcesOf, type SourceOverrides } from '../skeleton/sourceOverrides';
import HkxSweepResults from './HkxSweepResults';
import { useSweepRun, type ScanMode, type SweepMode } from './useSweepRun';

const LABELS = { data: 'Sweep Data folder', mo2: 'Sweep MO2 instance folder', profile: 'Sweep MO2 profile' };

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
}

export default function HkxSweepTools({ host, disabled, defaultDataFolder = '', defaultMo2Instance = '' }: Props) {
  const [mode, setMode] = useState<SweepMode>('sweep');
  const [scanMode, setScanMode] = useState<ScanMode>('characters');
  const [overrides, setOverrides] = useState<SourceOverrides>(NO_OVERRIDES);
  const [logPath, setLogPath] = useState('');
  const [logText, setLogText] = useState('');
  const { result, notice, error, busy, clear, run } = useSweepRun(host);

  const sources = sourcesOf(overrides, defaultDataFolder, defaultMo2Instance);
  const hasSources = sources.dataFolder !== '' || sources.mo2Folder !== '';
  const needsInstance = mode === 'diff' || mode === 'modlist';
  const missingInput = needsInstance ? sources.mo2Folder === '' : !hasSources || (mode === 'crash' && !logPath.trim() && !logText.trim());
  const off = disabled || busy;

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><ListChecks size={13} /> Sweep and diff</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Mode</span>
          <select value={mode} disabled={off} aria-label="Sweep mode"
                  onChange={e => { setMode(e.target.value as SweepMode); clear(); }}>
            <option value="sweep">Sweep weapon subgraphs</option>
            <option value="diff">Diff vanilla against mods</option>
            <option value="crash">Crash log subgraph</option>
            <option value="modlist">Modlist scan</option>
          </select>
        </div>
        {mode === 'modlist' ? (
          <div className="hkx-field">
            <span className="hkx-field-label">Scan mode</span>
            <select value={scanMode} disabled={off} aria-label="Modlist scan mode"
                    onChange={e => setScanMode(e.target.value as ScanMode)}>
              <option value="characters">Characters: declared animations</option>
              <option value="clips">Behaviours: clip animations</option>
            </select>
          </div>
        ) : null}
        <HkxSourceOverrideFields overrides={overrides} onChange={setOverrides} labels={LABELS} off={off}
                                 defaultDataFolder={defaultDataFolder} defaultMo2Instance={defaultMo2Instance}
                                 mo2Placeholder={needsInstance ? 'MO2 instance folder (required)' : undefined} />
        {mode === 'crash' ? (
          <>
            <div className="hkx-field">
              <span className="hkx-field-label">Crash log file</span>
              <input value={logPath} disabled={off} aria-label="Crash log path"
                     placeholder="Crash log file (or paste its text below)"
                     onChange={e => setLogPath(e.target.value)} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">Crash log text</span>
              <textarea rows={4} value={logText} disabled={off} aria-label="Crash log text"
                        placeholder="Crash log text"
                        onChange={e => setLogText(e.target.value)} />
            </div>
          </>
        ) : null}
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || missingInput}
                  onClick={() => void run({ mode, scanMode, sources, logPath, logText })}>
            Run
          </button>
        </div>
      </div>

      {result ? <HkxSweepResults result={result} /> : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}

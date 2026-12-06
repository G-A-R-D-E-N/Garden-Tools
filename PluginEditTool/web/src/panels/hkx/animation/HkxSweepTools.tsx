import { useState } from 'react';
import { ListChecks } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import type { HkxChainSources } from '../skeleton/hkxChainClient';
import {
  crashCuts, describeCrash, describeDiff, describeModlist, describeSweep, diffCuts, readCrashSubgraph, readModlistScan, readSubgraphDiff, readSubgraphSweep, scanCuts, sweepCuts,
  type HkxCrashSubgraph, type HkxModlistScan, type HkxSubgraphDiff, type HkxSubgraphSweep, type HkxWeaponGap,
} from './hkxSweepClient';

type Mode = 'sweep' | 'diff' | 'crash' | 'modlist';
type ScanMode = 'characters' | 'clips';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

const gapLine = (gap: HkxWeaponGap) => `${gap.crash ? 'crash' : 'falls back'}: ${gap.message}`;

const Lines = ({ label, items, warn }: { label: string; items: string[]; warn?: boolean }) =>
  items.length > 0 ? (
    <ul className={warn ? 'hkx-list-warn' : 'hkx-list'} role="list" aria-label={label}>
      {items.map((item, i) => <li key={`${i}:${item}`}>{item}</li>)}
    </ul>
  ) : null;

interface Props {
  host?: HkxHost;
  disabled: boolean;
  defaultDataFolder?: string;
  defaultMo2Instance?: string;
}

export default function HkxSweepTools({ host, disabled, defaultDataFolder = '', defaultMo2Instance = '' }: Props) {
  const [mode, setMode] = useState<Mode>('sweep');
  const [scanMode, setScanMode] = useState<ScanMode>('characters');
  const [dataFolder, setDataFolder] = useState<string | null>(null);
  const [mo2Folder, setMo2Folder] = useState<string | null>(null);
  const [profile, setProfile] = useState('');
  const [logPath, setLogPath] = useState('');
  const [logText, setLogText] = useState('');
  const [sweep, setSweep] = useState<HkxSubgraphSweep | null>(null);
  const [diff, setDiff] = useState<HkxSubgraphDiff | null>(null);
  const [crash, setCrash] = useState<HkxCrashSubgraph | null>(null);
  const [scan, setScan] = useState<HkxModlistScan | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const shownDataFolder = dataFolder ?? defaultDataFolder;
  const shownMo2Folder = mo2Folder ?? defaultMo2Instance;
  const sources: HkxChainSources = {
    dataFolder: shownDataFolder.trim(),
    mo2Folder: shownMo2Folder.trim(),
    profile: profile.trim(),
  };
  const hasCustomOverride = dataFolder !== null || mo2Folder !== null || profile.trim() !== '';
  const hasGlobalDefaults = defaultDataFolder.trim() !== '' || defaultMo2Instance.trim() !== '';
  const globalMo2StillActive = mo2Folder === null && defaultMo2Instance.trim() !== '';
  const globalDataStillActive = dataFolder === null && defaultDataFolder.trim() !== '';
  const overrideSummary = hasCustomOverride
    ? globalMo2StillActive
      ? 'Game / MO2 paths: custom overrides active (global MO2 still active)'
      : globalDataStillActive
        ? 'Game / MO2 paths: custom overrides active (global Data folder still active)'
        : 'Game / MO2 paths: custom overrides active'
    : hasGlobalDefaults
      ? 'Game / MO2 paths: using global Settings'
      : 'Game / MO2 paths (configure or override)';
  const hasSources = sources.dataFolder !== '' || sources.mo2Folder !== '';
  const needsInstance = mode === 'diff' || mode === 'modlist';
  const missingInput = needsInstance ? sources.mo2Folder === '' : !hasSources || (mode === 'crash' && !logPath.trim() && !logText.trim());
  const off = disabled || busy;

  const clearVerdict = () => {
    setNotice('');
    setError('');
    setSweep(null);
    setDiff(null);
    setCrash(null);
    setScan(null);
  };

  const run = async () => {
    if (!host) return;
    setBusy(true);
    setNotice('');
    setError('');
    setSweep(null);
    setDiff(null);
    setCrash(null);
    setScan(null);
    try {
      if (mode === 'sweep') {
        const found = await readSubgraphSweep(host, sources);
        setSweep(found);
        setNotice(describeSweep(found));
      } else if (mode === 'diff') {
        const found = await readSubgraphDiff(host, sources);
        setDiff(found);
        setNotice(describeDiff(found));
      } else if (mode === 'crash') {
        const found = await readCrashSubgraph(host, logPath.trim(), logText, sources);
        setCrash(found);
        setNotice(describeCrash(found));
      } else {
        const found = await readModlistScan(host, scanMode, sources);
        setScan(found);
        setNotice(describeModlist(found));
      }
    } catch (e) {
      setNotice('');
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><ListChecks size={13} /> Sweep and diff</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Mode</span>
          <select value={mode} disabled={off} aria-label="Sweep mode"
                  onChange={e => { setMode(e.target.value as Mode); clearVerdict(); }}>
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
        <details className="hkx-override">
          <summary>{overrideSummary}</summary>
          <div className="hkx-override-body">
            <div className="hkx-field">
              <span className="hkx-field-label">Data folder</span>
              <input value={shownDataFolder} disabled={off} aria-label="Sweep Data folder"
                     placeholder="Fallout 4 Data folder"
                     onChange={e => setDataFolder(e.target.value)} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 instance folder</span>
              <input value={shownMo2Folder} disabled={off} aria-label="Sweep MO2 instance folder"
                     placeholder={needsInstance ? 'MO2 instance folder (required)' : 'MO2 instance folder (optional)'}
                     onChange={e => setMo2Folder(e.target.value)} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 profile</span>
              <input value={profile} disabled={off} aria-label="Sweep MO2 profile"
                     placeholder="MO2 profile (default: selected)"
                     onChange={e => setProfile(e.target.value)} />
            </div>
          </div>
        </details>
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
          <button className="sidebar-action-btn" disabled={off || missingInput} onClick={() => void run()}>
            Run
          </button>
        </div>
      </div>

      {sweep ? (
        <>
          {sweep.failures.map(failure => (
            <Lines key={failure.id} label={`Sweep failure ${failure.id}`}
                   items={[`${failure.id}: ${failure.behavior}, ${failure.gap_total} gap(s), ${failure.crash_gaps} crash`, ...failure.gaps.map(gapLine)]} warn />
          ))}
          <Lines label="Sweep cuts" items={sweepCuts(sweep)} warn />
          {sweep.weapon_sets_reason ? <Lines label="Sweep weapon sets" items={[sweep.weapon_sets_reason]} warn /> : null}
          <Lines label="Sweep notes" items={sweep.notes} warn />
        </>
      ) : null}

      {diff ? (
        <>
          <Lines label="Diff new ids" items={diff.new_ids} />
          <Lines label="Diff gone ids" items={diff.gone_ids} warn />
          <Lines label="Diff new weapon behaviours" items={diff.new_weapon_behaviors} />
          <Lines label="Diff clusters" items={diff.clusters.map(c => `${c.behavior}: ${c.new_manifests} new manifest(s)`)} />
          <Lines label="Diff cuts" items={diffCuts(diff)} warn />
          <Lines label="Diff notes" items={diff.notes} warn />
        </>
      ) : null}

      {crash ? (
        <>
          <Lines label="Crash behaviours" items={crash.behavior_paths} />
          <Lines label="Crash missing animations" items={crash.missing} warn />
          <Lines label="Crash weapon gaps" items={crash.gaps.map(gapLine)} warn />
          <Lines label="Crash cuts" items={crashCuts(crash)} warn />
          <Lines label="Crash notes" items={crash.notes} warn />
        </>
      ) : null}

      {scan ? (
        <>
          {scan.findings.map((finding, i) => (
            <Lines key={`${i}:${finding.path}`} label={`Scan finding ${finding.kind}`}
                   items={[`${finding.kind} in ${finding.path}${finding.source ? ` (${finding.source})` : ''}`, ...finding.details]} warn />
          ))}
          <Lines label="Scan cuts" items={scanCuts(scan)} warn />
          <Lines label="Scan notes" items={scan.notes} warn />
        </>
      ) : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}

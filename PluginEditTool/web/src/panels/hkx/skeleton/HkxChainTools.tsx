import { useState } from 'react';
import { Link2 } from 'lucide-react';
import type { HkxHost } from '../../../core/backend';
import {
  describeChain, describeCheck, describeFileProblems, describeSubgraphId, isCleanCheck, readProjectChain, readProjectCheck,
  readSubgraphId,
  type HkxChainLink, type HkxChainSources, type HkxProjectChain, type HkxProjectCheck, type HkxSubgraphIdReply,
} from './hkxChainClient';

const DEFAULT_LIMIT = '2000';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

const linkLine = (link: HkxChainLink) =>
  `${link.role}: ${link.declared}` +
  (link.blocked ? ' (blocked, outside meshes)' : link.exists ? ` (from ${link.source})` : ' (missing)') +
  (link.note ? `, ${link.note}` : '');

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
  initialPath?: string;
}

export default function HkxChainTools({
  host,
  disabled,
  defaultDataFolder = '',
  defaultMo2Instance = '',
  initialPath = '',
}: Props) {
  const [hkxPathOverride, setHkxPathOverride] = useState<string | null>(null);
  const hkxPath = hkxPathOverride ?? initialPath;
  const setHkxPath = (next: string) => setHkxPathOverride(next);
  const [dataFolder, setDataFolder] = useState<string | null>(null);
  const [mo2Folder, setMo2Folder] = useState<string | null>(null);
  const [profile, setProfile] = useState('');
  const [limit, setLimit] = useState(DEFAULT_LIMIT);
  const [subgraphId, setSubgraphId] = useState('');
  const [chain, setChain] = useState<HkxProjectChain | null>(null);
  const [check, setCheck] = useState<HkxProjectCheck | null>(null);
  const [subgraph, setSubgraph] = useState<HkxSubgraphIdReply | null>(null);
  const [reportText, setReportText] = useState('');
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
  const off = disabled || busy;

  const run = async (work: () => Promise<string>, clear: () => void) => {
    if (!host) return;
    setBusy(true);
    setError('');
    clear();
    try {
      setNotice(await work());
    } catch (e) {
      setNotice('');
      setError(messageOf(e));
    } finally {
      setBusy(false);
    }
  };

  const followChain = () => run(async () => {
    const found = await readProjectChain(host!, hkxPath.trim(), sources);
    setChain(found);
    return describeChain(found);
  }, () => { setChain(null); setCheck(null); });

  const checkProject = (format?: 'csv' | 'html') => {
    const count = Number(limit.trim());
    if (!Number.isInteger(count) || count < 1) {
      setError('limit must be a whole number of at least 1');
      return Promise.resolve();
    }
    return run(async () => {
      const found = await readProjectCheck(host!, hkxPath.trim(), sources, count, format);
      setCheck(found);
      setReportText(found.rendered ?? '');
      return describeCheck(found);
    }, () => { setChain(null); setCheck(null); setReportText(''); });
  };

  const readId = () => run(async () => {
    const found = await readSubgraphId(host!, subgraphId.trim(), sources);
    setSubgraph(found);
    return describeSubgraphId(found);
  }, () => setSubgraph(null));

  const needsPath = !hkxPath.trim() || !hasSources;
  const clean = check !== null && isCleanCheck(check);

  return (
    <div className="hkx-tool-card">
      <div className="hkx-tool-header"><Link2 size={13} /> Project chain</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Project HKX path</span>
          <input value={hkxPath} disabled={off} aria-label="Chain project hkx"
                 placeholder="Data-relative .hkx below meshes, e.g. Actors/Foo/Foo.hkx"
                 onChange={e => setHkxPath(e.target.value)} />
        </div>
        <details className="hkx-override">
          <summary>{overrideSummary}</summary>
          <div className="hkx-override-body">
            <div className="hkx-field">
              <span className="hkx-field-label">Data folder</span>
              <input value={shownDataFolder} disabled={off} aria-label="Chain Data folder"
                     placeholder="Fallout 4 Data folder"
                     onChange={e => setDataFolder(e.target.value)} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 instance folder</span>
              <input value={shownMo2Folder} disabled={off} aria-label="Chain MO2 instance folder"
                     placeholder="MO2 instance folder (optional)"
                     onChange={e => setMo2Folder(e.target.value)} />
            </div>
            <div className="hkx-field">
              <span className="hkx-field-label">MO2 profile</span>
              <input value={profile} disabled={off} aria-label="Chain MO2 profile"
                     placeholder="MO2 profile (default: selected)"
                     onChange={e => setProfile(e.target.value)} />
            </div>
          </div>
        </details>
        <div className="hkx-field">
          <span className="hkx-field-label">Check file limit</span>
          <input value={limit} disabled={off} aria-label="Check file limit"
                 placeholder="Most behaviour files to check (the host lowers a limit above its maximum)"
                 onChange={e => setLimit(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void followChain()}>
            Follow chain
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject()}>
            Check project
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject('csv')}>
            Report CSV
          </button>
          <button className="sidebar-action-btn" disabled={off || needsPath} onClick={() => void checkProject('html')}>
            Report HTML
          </button>
        </div>
      </div>

      {chain ? (
        <>
          <Lines label="Chain links" items={chain.links.map(linkLine)} />
          <Lines label="Chain animations" items={chain.animations.map(linkLine)} />
          <Lines label="Chain problems" items={chain.problems} warn />
          <Lines label="Chain warnings" items={chain.warnings} warn />
          <Lines label="Chain notes" items={chain.notes} warn />
        </>
      ) : null}

      {check ? (
        <>
          <div className={clean ? 'hkx-status' : 'papyrus-warn'} aria-label="Check verdict">
            {check.truncated ? `Stopped at the file limit: ${check.read} of ${check.files} file(s) read. ` : ''}
            {clean ? 'Clean' : 'Not clean'}
          </div>
          <div className="hkx-status" aria-label="Check summary">{check.summary}</div>
          <Lines label="Check chain problems" items={check.chain_problems} warn />
          <Lines label="Check chain warnings" items={check.chain_warnings} warn />
          <Lines label="Check findings"
                 items={check.findings.map(f => `${f.level} ${f.code} in ${f.file}: ${f.message}`)} warn />
          <Lines label="Check file problems" items={describeFileProblems(check.report)} warn />
          <Lines label="Check notes" items={check.notes} warn />
          {reportText ? (
            <div className="hkx-field">
              <textarea readOnly rows={8} value={reportText} aria-label="Check report text" />
            </div>
          ) : null}
        </>
      ) : null}

      <div className="hkx-tool-header"><Link2 size={13} /> Crash subgraph id</div>
      <div className="hkx-tool-body">
        <div className="hkx-field">
          <span className="hkx-field-label">Subgraph ID</span>
          <input value={subgraphId} disabled={off} aria-label="Crash subgraph id"
                 placeholder="Decimal id from the crash log, typed here"
                 onChange={e => setSubgraphId(e.target.value)} />
        </div>
        <div className="hkx-action-row">
          <button className="sidebar-action-btn" disabled={off || !subgraphId.trim() || !hasSources}
                  onClick={() => void readId()}>
            Read subgraph
          </button>
        </div>
        <div className="hkx-tool-note">
          Type the decimal id from the crash log. A crash log is not read here, and the animation offset and per-weapon lines are not shown.
        </div>
      </div>

      {subgraph ? (
        <>
          {subgraph.manifest ? (
            <div className="hkx-status" aria-label="Subgraph manifest">
              {subgraph.manifest.path} ({subgraph.manifest.source}): {describeSubgraphId(subgraph)}
            </div>
          ) : null}
          <Lines label="Subgraph behaviours" items={subgraph.manifest?.behavior_paths ?? []} />
          <Lines label="Subgraph unresolved animations" items={subgraph.manifest?.unresolved ?? []} warn />
          <Lines label="Subgraph notes" items={subgraph.notes} warn />
        </>
      ) : null}

      {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
      {notice ? <div className="hkx-status" role="status">{notice}</div> : null}
    </div>
  );
}

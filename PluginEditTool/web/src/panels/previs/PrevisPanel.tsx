import { useEffect, useMemo, useRef, useState } from 'react';
import { Eye, X, AlertTriangle, CheckCircle2, XCircle, Wand2 } from 'lucide-react';
import {
  getPrevis, type PrevisCellReport, type PrevisScanResult, type PrevisGenerateResult, type PrevisPatchStep,
} from '../../core/backend';
import { ocTemplateCandidates, type OcTemplate } from './previsOcTemplates';
import '../papyrus/PapyrusPanel.css';
import './PrevisPanel.css';

const LS = (key: string, fallback: string) => localStorage.getItem('previs.' + key) ?? fallback;

function reasons(row: PrevisCellReport): string {
  const codes = [...row.issues.map(issue => issue.code), ...row.outdated.map(issue => issue.code)];
  return codes.length === 0 ? (row.skips.length === 0 ? 'clean' : 'skipped') : codes.join(', ');
}

function matches(row: PrevisCellReport, filter: string): boolean {
  if (!filter) return true;
  const needle = filter.toLowerCase();
  return row.cell.toLowerCase().includes(needle)
    || row.plugin.toLowerCase().includes(needle)
    || reasons(row).toLowerCase().includes(needle);
}

function Findings({ rows, empty, selected, onSelect }: {
  rows: PrevisCellReport[];
  empty: string;
  selected?: string;
  onSelect?: (row: PrevisCellReport) => void;
}) {
  if (rows.length === 0) return <div className="previs-empty">{empty}</div>;
  return (
    <table className="previs-table">
      <thead>
        <tr>
          <th>Cell</th>
          <th>Plugin</th>
          <th>Findings</th>
        </tr>
      </thead>
      <tbody>
        {rows.map(row => (
          <tr key={row.cell} className={selected === row.cell ? 'previs-row-selected' : ''}
              onClick={() => onSelect?.(row)}>
            <td className="previs-cell">{row.cell}</td>
            <td className="previs-plugin">{row.plugin}</td>
            <td className="previs-reasons">
              {row.issues.map(issue => (
                <span key={'issue-' + issue.code + issue.detail} className="previs-chip previs-chip-broken"
                      title={issue.detail}>{issue.code}</span>
              ))}
              {row.outdated.map(issue => (
                <span key={'outdated-' + issue.code + issue.detail} className="previs-chip previs-chip-outdated"
                      title={issue.detail}>{issue.code}</span>
              ))}
              {row.skips.map(skip => (
                <span key={'skip-' + skip} className="previs-chip previs-chip-skip" title={skip}>skipped</span>
              ))}
            </td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

export default function PrevisPanel({ onClose }: { onClose: () => void }) {
  const [dataDir, setDataDir] = useState(() => LS('dataDir', ''));
  const [filter, setFilter] = useState('');
  const [scan, setScan] = useState<PrevisScanResult | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [log, setLog] = useState('');
  const [pick, setPick] = useState<PrevisCellReport | null>(null);

  const previs = getPrevis();
  const unavailable = !previs;

  useEffect(() => {
    localStorage.setItem('previs.dataDir', dataDir);
  }, [dataDir]);

  useEffect(() => {
    if (!previs) return;
    let cancelled = false;
    (async () => {
      try {
        const folder = await previs.GetDataFolder();
        if (!cancelled && folder?.dataDir) setDataDir(current => current || folder.dataDir);
      } catch {
        return;
      }
    })();
    return () => { cancelled = true; };
  }, [previs]);

  const run = async () => {
    if (!previs) return false;
    setBusy(true);
    setError('');
    try {
      setScan(await previs.Scan(dataDir.trim()));
      return true;
    } catch (e) {
      setScan(null);
      setError('Scan failed: ' + (e instanceof Error ? e.message : String(e)));
      return false;
    } finally {
      setBusy(false);
    }
  };

  const broken = useMemo(() => (scan?.broken ?? []).filter(row => matches(row, filter)), [scan, filter]);
  const outdated = useMemo(() => (scan?.outdated ?? []).filter(row => matches(row, filter)), [scan, filter]);
  const skipped = useMemo(() => (scan?.skipped ?? []).filter(row => matches(row, filter)), [scan, filter]);
  const summary = scan?.summary;
  const clean = !!summary && summary.broken === 0 && summary.skipped === 0 && summary.problems === 0;

  return (
    <div className="papyrus-overlay" onClick={onClose}>
      <div className="papyrus-modal glass-panel previs-modal" onClick={e => e.stopPropagation()}>
        <div className="papyrus-header">
          <span className="papyrus-title"><Eye size={16} /> Previs report</span>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>

        {unavailable && <div className="papyrus-warn">Previs bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="previs-toolbar">
          <input className="previs-path-input" value={dataDir} onChange={e => setDataDir(e.target.value)}
                 placeholder="Path to the game's Data folder…" onKeyDown={e => { if (e.key === 'Enter') run(); }} />
          <button className="papyrus-run" onClick={run} disabled={busy || unavailable}>
            {busy ? 'Scanning…' : 'Scan'}
          </button>
          <input className="previs-filter" value={filter} onChange={e => setFilter(e.target.value)}
                 placeholder="Filter cells, plugins or findings…" />
        </div>

        <div className="previs-body">
          <div className="previs-hint">
            Scan uses saved plugins on disk. Click a broken or outdated row, then use the patch wizard below (no Creation Kit).
          </div>
          <div className="previs-hint">
            The base game itself reports cells here; a non-zero count is not automatically a mod problem.
          </div>

          {error && <div className="papyrus-banner error"><XCircle size={15} /><span className="papyrus-banner-text">{error}</span></div>}
          {log && <div className="papyrus-banner"><span className="papyrus-banner-text">{log}</span></div>}
          {!scan && !error && <div className="previs-empty">{busy ? 'Reading the Data folder…' : 'Press Scan to build the previs report.'}</div>}

          {scan && summary && (
            <>
              {scan.pendingPlugins.length > 0 && (
                <div className="papyrus-warn">
                  Unsaved edits in {scan.pendingPlugins.join(', ')} are not in this scan, which reads the saved files. Save them and scan again.
                </div>
              )}
              <div className="previs-summary">
                <span className="previs-stat"><b>{summary.cells.toLocaleString()}</b> cells</span>
                <span className={`previs-stat ${clean ? 'previs-stat-ok' : 'previs-stat-bad'}`}>
                  {clean ? <CheckCircle2 size={13} /> : <AlertTriangle size={13} />}
                  <b>{summary.broken.toLocaleString()}</b> broken
                </span>
                <span className="previs-stat"><b>{summary.outdated.toLocaleString()}</b> outdated</span>
                <span className="previs-stat"><b>{summary.skipped.toLocaleString()}</b> skipped</span>
                <span className="previs-stat">{summary.tomeFiles.toLocaleString()} tomes</span>
                <span className="previs-stat">{summary.ocNifFiles.toLocaleString()} OC NIFs</span>
                <span className="previs-stat">{summary.cdxRows.toLocaleString()} CDX rows</span>
                <span className="previs-stat">{summary.csgRows.toLocaleString()} CSG rows</span>
              </div>

              {scan.truncated && <div className="previs-hint">The list is truncated; narrow it with the filter.</div>}

              {scan.problems.length > 0 && (
                <div className="previs-problems">
                  <div className="previs-section-head">Scan problems ({scan.problems.length})</div>
                  {scan.problems.map(problem => <div key={problem} className="previs-problem-row">{problem}</div>)}
                </div>
              )}

              <div className="previs-section">
                <div className="previs-section-head">Broken cells ({summary.broken.toLocaleString()})</div>
                <Findings rows={broken} selected={pick?.cell}
                  onSelect={setPick}
                  empty={summary.broken === 0 ? 'No broken cells in this load order.' : 'No broken cells match the filter.'} />
              </div>

              <div className="previs-section">
                <div className="previs-section-head">Outdated cells ({summary.outdated.toLocaleString()})</div>
                <Findings rows={outdated} selected={pick?.cell}
                  onSelect={setPick}
                  empty={summary.outdated === 0 ? 'No stale previs stamps.' : 'No outdated cells match the filter.'} />
              </div>

              <div className="previs-section">
                <div className="previs-section-head">Skipped cells ({summary.skipped.toLocaleString()})</div>
                <Findings rows={skipped} empty={summary.skipped === 0 ? 'No unmeasured cells in this load order.' : 'No skipped cells match the filter.'} />
              </div>

              <PrevisPatchWizard
                key={`${pick?.cell ?? ''}:${pick?.plugin ?? ''}`}
                selectedCell={pick?.cell}
                selectedPlugin={pick?.plugin}
                dataDir={scan.dataDir}
                onLog={setLog}
                onRescan={run}
              />
            </>
          )}
        </div>
      </div>
    </div>
  );
}

const SCAN_DEBOUNCE_MS = 300;

function logGenerateResult(result: PrevisGenerateResult, onLog: (msg: string) => void): boolean {
  const complete = result.complete !== false;
  if (complete) {
    onLog(`OK: ${result.cell} in ${result.plugin}, ${result.groups.length} _OC, `
      + `${result.references} refs, stamp 0x${result.pcmbStamp.toString(16)}.`);
    if (result.cdx) onLog(`CDX: ${result.cdx.path} (${result.cdx.rows} row(s)).`);
  } else {
    onLog(`Refused: ${result.cell} in ${result.plugin}. Nothing was written or staged.`);
  }
  if (result.shell) onLog(`_OC template ${result.shell.autoResolved ? 'resolved' : 'named'}: ${result.shell.path}`);
  for (const limitation of result.limitations ?? []) onLog(`Previs limitation: ${limitation}`);
  for (const warning of result.warnings ?? []) onLog(`Previs warning: ${warning}`);
  return complete;
}

type PrevisPatchWizardProps = {
  selectedCell?: string;
  selectedPlugin?: string;
  dataDir?: string;
  onLog: (msg: string) => void;
  onRescan?: () => Promise<boolean>;
};

export function PrevisPatchWizard({ selectedCell, selectedPlugin, dataDir, onLog, onRescan }: PrevisPatchWizardProps) {
  const [steps, setSteps] = useState<PrevisPatchStep[]>([]);
  const [patchPlugin, setPatchPlugin] = useState('xPrevisPatch.esp');
  const [cellKey, setCellKey] = useState(selectedCell ?? '');
  const [sourcePlugin, setSourcePlugin] = useState(selectedPlugin ?? '');
  const [pcmb, setPcmb] = useState('0');
  const [visi, setVisi] = useState('0');
  const [xcriJson, setXcriJson] = useState('{"mesh_ids":[],"refs":[]}');
  const [sourceNif, setSourceNif] = useState('');
  const [outputOc, setOutputOc] = useState('');
  const [containerKind, setContainerKind] = useState('cdx');
  const [containerSource, setContainerSource] = useState('');
  const [containerOutput, setContainerOutput] = useState('');
  const [planJson, setPlanJson] = useState<Record<string, unknown> | null>(null);
  const [planGroup, setPlanGroup] = useState('0');
  const [busy, setBusy] = useState(false);
  const [templates, setTemplates] = useState<OcTemplate[]>([]);
  const [templatesTruncated, setTemplatesTruncated] = useState(false);
  const autoFilledNif = useRef('');
  const userClearedTemplate = useRef(false);
  const sourceNifRef = useRef(sourceNif);
  useEffect(() => { sourceNifRef.current = sourceNif; }, [sourceNif]);
  const candidates = useMemo(
    () => ocTemplateCandidates(templates, patchPlugin, outputOc),
    [templates, patchPlugin, outputOc],
  );

  useEffect(() => {
    const previs = getPrevis();
    const cell = cellKey.trim();
    if (!previs?.ResolveOcTemplate || !cell) return;
    let cancelled = false;
    const timer = setTimeout(() => {
      void previs
        .ResolveOcTemplate!(cell, sourcePlugin.trim() || undefined, patchPlugin.trim() || undefined)
        .then(result => {
          if (cancelled) return;
          setTemplates(result.templates);
          setTemplatesTruncated(result.truncated);
          const foreign = ocTemplateCandidates(result.templates, patchPlugin, '');
          const pick = foreign.length === 1 ? foreign[0].path : '';
          const current = sourceNifRef.current;
          if (!userClearedTemplate.current && (!current.trim() || current === autoFilledNif.current)) {
            autoFilledNif.current = pick;
            setSourceNif(pick);
          }
          if (result.suggestedOutputOc) {
            setOutputOc(prev => (prev.trim() ? prev : result.suggestedOutputOc));
          }
          if (foreign.length > 0) {
            onLog(`Found ${foreign.length} _OC template(s) for cell prefix ${result.cellPrefix}.`);
          }
        })
        .catch(() => undefined);
    }, SCAN_DEBOUNCE_MS);
    return () => {
      cancelled = true;
      clearTimeout(timer);
    };
  }, [cellKey, sourcePlugin, patchPlugin, onLog]);

  useEffect(() => {
    const previs = getPrevis();
    if (!previs?.PatchWorkflow) return;
    void previs.PatchWorkflow().then(setSteps).catch(() => setSteps([]));
  }, []);

  const run = async (label: string, fn: () => Promise<void>) => {
    setBusy(true);
    try {
      await fn();
    } catch (e) {
      onLog(`${label}: ${e instanceof Error ? e.message : String(e)}`);
    } finally {
      setBusy(false);
    }
  };

  const previs = getPrevis();

  const chooseTemplate = (path: string) => {
    userClearedTemplate.current = !path.trim();
    setSourceNif(path);
  };

  const planGroupIndex = () => {
    const group = Number.parseInt(planGroup, 10);
    return Number.isFinite(group) ? group : 0;
  };

  const modelPathFromPlan = (plan: Record<string, unknown> | null, groupIndex: number): string => {
    if (!plan || !Array.isArray(plan.groups)) return '';
    const group = plan.groups[groupIndex];
    if (!group || typeof group !== 'object') return '';
    const path = (group as { modelPath?: string }).modelPath;
    return typeof path === 'string' ? path.trim() : '';
  };

  const resolveStatMeshPath = (modelPath: string): string => {
    if (!modelPath || !dataDir?.trim()) return '';
    const root = dataDir.trim().replace(/[/\\]+$/, '');
    const relative = modelPath.replace(/^[/\\]+/, '').replace(/\//g, '\\');
    return `${root}\\${relative}`;
  };

  const patchBakeFromPlan = async (
    templateOc: string,
    plan: Record<string, unknown>,
    groupIndex: number,
  ) => {
    const modelPath = modelPathFromPlan(plan, groupIndex);
    const statMesh = resolveStatMeshPath(modelPath);
    if (statMesh && templateOc.trim()) {
      return previs!.PatchBake!(statMesh, outputOc, plan, groupIndex, templateOc.trim());
    }
    return previs!.PatchBake!(templateOc, outputOc, plan, groupIndex);
  };

  return (
    <div className="previs-wizard">
      <div className="previs-section-head"><Wand2 size={14} /> Patch selected cell (CK-free)</div>
      <p className="previs-hint">
        Generate previs runs the whole CK-free path in one call: plan, bake _OC, XCRI, PCMB/VISI and the
        patch's CDX row. The template is optional: leave it empty and generate uses the cell's own _OC from
        Data. Use the single-step buttons only to inspect one step; a manual stamp with an empty
        XCRI marks a cell precombined without pointing at any combined mesh.
      </p>
      <div className="previs-wizard-grid">
        <label>Cell</label>
        <input className="previs-path-input" value={cellKey} onChange={e => {
          userClearedTemplate.current = false;
          setCellKey(e.target.value);
        }} />
        <label>Patch plugin</label>
        <input className="previs-path-input" value={patchPlugin} onChange={e => setPatchPlugin(e.target.value)} />
        <label>Source plugin (optional)</label>
        <input className="previs-path-input" value={sourcePlugin} onChange={e => setSourcePlugin(e.target.value)} />
        <label>Template _OC.NIF</label>
        <input className="previs-path-input" value={sourceNif} onChange={e => chooseTemplate(e.target.value)}
          placeholder="Measured vanilla _OC with matching instance count" />
        {candidates.length > 0 && (
          <>
            <label htmlFor="previs-template-candidates">Template candidates</label>
            <select id="previs-template-candidates" className="previs-path-input"
              value={candidates.some(c => c.path === sourceNif) ? sourceNif : ''}
              onChange={e => chooseTemplate(e.target.value)}>
              <option value="">Generate picks the cell's own _OC from Data</option>
              {candidates.map(c => <option key={c.path} value={c.path}>{c.relative}</option>)}
            </select>
          </>
        )}
      </div>
      {templatesTruncated && <div className="previs-hint">The template list may be truncated; set the source plugin to narrow it.</div>}
      <div className="previs-wizard-actions">
        <button className="papyrus-run" type="button"
          disabled={busy || !previs?.Generate || !previs?.PatchSave || !cellKey || !patchPlugin}
          onClick={() => run('Run patch', async () => {
            const result = await previs!.Generate!(
              patchPlugin.trim(), cellKey.trim(), sourcePlugin.trim() || undefined, sourceNif.trim(), 2, true);
            if (!logGenerateResult(result, onLog)) {
              onLog('Run patch stopped: the patch plugin was not saved. Fix the limitations above and run it again.');
              return;
            }
            const writeContainer = previs!.PatchWriteContainer;
            if (writeContainer && containerSource.trim() && containerOutput.trim()) {
              const containerMsg = await writeContainer(containerKind, containerSource, containerOutput);
              onLog(typeof containerMsg === 'string' ? containerMsg : JSON.stringify(containerMsg));
            }
            const saveMsg = await previs!.PatchSave!(patchPlugin);
            onLog(typeof saveMsg === 'string' ? saveMsg : JSON.stringify(saveMsg));
            if (onRescan) await onRescan();
          })}>
          Run patch
        </button>
        <button className="papyrus-run" type="button"
          disabled={busy || !previs?.Generate || !cellKey || !patchPlugin}
          onClick={() => run('Generate', async () => {
            const result = await previs!.Generate!(
              patchPlugin.trim(), cellKey.trim(), sourcePlugin.trim() || undefined, sourceNif.trim(), 2, true);
            if (!logGenerateResult(result, onLog)) return;
            onLog('Save patch to persist the CELL override.');
            if (onRescan) await onRescan();
          })}>
          Generate previs
        </button>
        <button className="papyrus-run" type="button" disabled={busy || !onRescan}
          onClick={() => run('Verify', async () => {
            if (await onRescan!()) onLog('Re-scanned load order after patch (save plugins on disk first).');
          })}>
          Re-scan
        </button>
      </div>
      <details className="previs-advanced">
        <summary>Advanced single-step tools</summary>
        <div className="previs-wizard-grid">
          <label>PCMB stamp</label>
          <input className="previs-path-input" value={pcmb} onChange={e => setPcmb(e.target.value)} placeholder="hex or decimal" />
          <label>VISI stamp</label>
          <input className="previs-path-input" value={visi} onChange={e => setVisi(e.target.value)} />
          <label>XCRI JSON</label>
          <input className="previs-path-input" value={xcriJson} onChange={e => setXcriJson(e.target.value)} />
          <label>Plan group #</label>
          <input className="previs-path-input" value={planGroup} onChange={e => setPlanGroup(e.target.value)} />
          <label>Output _OC path</label>
          <input className="previs-path-input" value={outputOc} onChange={e => setOutputOc(e.target.value)} />
          <label>Container kind</label>
          <select className="previs-path-input" value={containerKind} onChange={e => setContainerKind(e.target.value)}>
            <option value="cdx">cdx</option>
            <option value="csg">csg</option>
            <option value="uvd">uvd</option>
          </select>
          <label>Container source</label>
          <input className="previs-path-input" value={containerSource} onChange={e => setContainerSource(e.target.value)} />
          <label>Container output</label>
          <input className="previs-path-input" value={containerOutput} onChange={e => setContainerOutput(e.target.value)} />
        </div>
        <div className="previs-wizard-actions">
          <button className="papyrus-run" disabled={busy || !previs?.PatchDisable || !cellKey || !patchPlugin}
            onClick={() => run('Disable', async () => {
              const msg = await previs!.PatchDisable!(cellKey, patchPlugin, sourcePlugin, true);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Disable stale
          </button>
          <button className="papyrus-run" disabled={busy || !previs?.PatchPlan || !cellKey || !sourcePlugin}
            onClick={() => run('Plan', async () => {
              const msg = await previs!.PatchPlan!(cellKey, sourcePlugin, 2);
              if (msg && typeof msg === 'object') setPlanJson(msg as Record<string, unknown>);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg, null, 2));
            })}>
            Plan groups
          </button>
          <button className="papyrus-run" disabled={busy || !previs?.PatchBake || !sourceNif || !outputOc}
            onClick={() => run('Bake', async () => {
              const msg = await previs!.PatchBake!(sourceNif, outputOc);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Template copy only
          </button>
          <button className="papyrus-run"
            disabled={busy || !previs?.PatchBake || !sourceNif || !outputOc || !planJson}
            onClick={() => run('Bake plan', async () => {
              if (!planJson) throw new Error('Run Plan groups first.');
              const msg = await patchBakeFromPlan(sourceNif, planJson, planGroupIndex());
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Bake placements
          </button>
          <button className="papyrus-run" disabled={busy || !previs?.PatchStamp || !cellKey || !patchPlugin}
            onClick={() => run('Stamp', async () => {
              const msg = await previs!.PatchStamp!(
                patchPlugin, cellKey, sourcePlugin, pcmb, visi, xcriJson, true);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Stamp CELL
          </button>
          <button className="papyrus-run" disabled={busy || !previs?.PatchWriteContainer || !containerSource || !containerOutput}
            onClick={() => run('Container', async () => {
              const msg = await previs!.PatchWriteContainer!(containerKind, containerSource, containerOutput);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Rewrite container
          </button>
          <button className="papyrus-run" disabled={busy || !previs?.PatchSave || !patchPlugin}
            onClick={() => run('Save', async () => {
              const msg = await previs!.PatchSave!(patchPlugin);
              onLog(typeof msg === 'string' ? msg : JSON.stringify(msg));
            })}>
            Save patch
          </button>
        </div>
      </details>
      {steps.length > 0 && (
        <ol className="previs-wizard-steps">
          {steps.map(step => (
            <li key={step.id}>
              <strong>{step.title}</strong>: {step.detail}{' '}
              <span className={`previs-wizard-badge previs-wizard-badge-${step.status}`}>{step.status}</span>
            </li>
          ))}
        </ol>
      )}
    </div>
  );
}

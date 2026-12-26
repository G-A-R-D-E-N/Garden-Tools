import { useEffect, useRef, useState } from 'react';
import { getArchive } from '../../core/backend';
import { errorText } from '../../core/errors';
import type { CkStatus, ModPackCandidate, ModsHost } from '../../core/hosts/mods';
import { useDialogs } from '../../core/useDialogs';
import { browseFolder, type ModSession } from './useModSession';

const CK_JOBS = [
  ['precombined', 'Generate precombines'],
  ['compress-psg', 'Compress PSG'],
  ['build-cdx', 'Build CDX'],
  ['previs', 'Generate previs'],
  ['animdata', 'Generate AnimTextData'],
] as const;

const CK_POLL_MS = 3000;

export function MassPack({ session, instanceDir }: { session: ModSession; instanceDir: string }) {
  const { host, busy, attempt } = session;
  const [found, setFound] = useState<ModPackCandidate[] | null>(null);
  const [aside, setAside] = useState(false);
  const archive = getArchive();
  const ready = found?.filter(candidate => !candidate.skipReason) ?? [];

  const scan = () => void attempt(async () => { setFound((await host.ScanMassPack(instanceDir)).mods); });

  const packOne = async (candidate: ModPackCandidate, files: string[], suffix: string, format: string) => {
    if (files.length === 0 || !archive) return;
    const sources = JSON.stringify(files.map(file => `${candidate.root}/${file}`));
    await archive.Pack(sources, `${candidate.root}/${candidate.stem} - ${suffix}.ba2`, format, candidate.root,
      true, false, false, '{}');
  };

  const packAll = () => void attempt(async () => {
    const failed: string[] = [];
    const succeeded = new Set<string>();
    let packed = 0;
    for (const candidate of ready) {
      try {
        await packOne(candidate, candidate.general, 'Main', 'General');
        await packOne(candidate, candidate.textures, 'Textures', 'DDS');
        if (aside) {
          await host.SetAside(instanceDir, candidate.mod, [...candidate.general, ...candidate.textures]);
        }
        succeeded.add(candidate.mod);
        packed += 1;
      } catch (error) {
        failed.push(`${candidate.mod}: ${errorText(error)}`);
      }
    }
    setFound(current => (failed.length === 0 || !current ? null : current.filter(c => !succeeded.has(c.mod))));
    return { text: `Packed ${packed} of ${ready.length} mods.`, warnings: failed };
  });

  return (
    <section className="mods-section" aria-label="Mass BA2">
      <h3>Pack mods into BA2 archives</h3>
      <div className="mods-row">
        <button type="button" disabled={busy} onClick={scan}>Scan mods</button>
        <button type="button" disabled={busy || !archive || ready.length === 0} onClick={packAll}>
          Pack {ready.length} mods
        </button>
        <label><input type="checkbox" checked={aside} onChange={event => setAside(event.target.checked)} />
          Move packed loose files to loose-backup</label>
      </div>
      {found && (
        <ul className="mods-list">
          {found.map(candidate => (
            <li key={candidate.mod}>
              <span className="mods-name">{candidate.mod}</span>
              <span className="mods-muted">
                {candidate.skipReason || `${candidate.general.length} files, ${candidate.textures.length} textures`}
              </span>
            </li>
          ))}
        </ul>
      )}
    </section>
  );
}

export function ArchlistForm({ session }: { session: ModSession }) {
  const { host, busy, attempt } = session;
  const [source, setSource] = useState('');
  const [output, setOutput] = useState('');

  const write = () => void attempt(async () => {
    const result = await host.WriteArchlist(source.trim(), output.trim());
    return { text: `Listed ${result.files} files in ${output.trim()}`, warnings: [] };
  });

  return (
    <section className="mods-section" aria-label="Archive list">
      <h3>Create an archive list</h3>
      <div className="mods-row">
        <input aria-label="Data folder to list" className="mods-grow" placeholder="Folder laid out like Data"
          value={source} onChange={event => setSource(event.target.value)} />
        <button type="button" onClick={() => browseFolder(setSource)}>Folder…</button>
      </div>
      <div className="mods-row">
        <input aria-label="Archive list file" className="mods-grow" placeholder="Output .achlist file" value={output}
          onChange={event => setOutput(event.target.value)} />
        <button type="button" disabled={busy || !source.trim() || !output.trim()} onClick={write}>Write list</button>
      </div>
    </section>
  );
}

function CkStatusView({ status }: { status: CkStatus }) {
  if (!status.job) return null;
  return (
    <div role="status">
      <div>{status.job}: {status.running ? 'running' : `exited with code ${status.exitCode ?? 'unknown'}`}</div>
      {!status.running && status.outputs?.map(output => (
        <div key={output.path} className={output.written ? 'mods-muted' : 'mods-error'}>
          {output.written ? 'Written' : 'Not written'}: {output.path}
        </div>
      ))}
      {status.warnings?.map(warning => <div key={warning} className="mods-warning">{warning}</div>)}
    </div>
  );
}

export function CkJobs({ host }: { host: ModsHost }) {
  const [job, setJob] = useState<string>(CK_JOBS[0][0]);
  const [plugin, setPlugin] = useState('');
  const [outputDir, setOutputDir] = useState('');
  const [status, setStatus] = useState<CkStatus>({ job: null, running: false });
  const [problem, setProblem] = useState('');
  const [notice, setNotice] = useState('');
  const [pending, setPending] = useState(false);
  const genRef = useRef(0);
  const { confirm } = useDialogs();

  const run = (action: () => Promise<CkStatus>) => {
    const gen = ++genRef.current;
    setPending(true);
    setProblem('');
    action().then(
      found => { if (gen === genRef.current) setStatus(found); },
      error => {
        if (gen === genRef.current) {
          setProblem(errorText(error));
          // Rearm status polling if a failed request interrupted it.
          setStatus(current => (current.running ? { ...current } : current));
        }
      },
    ).finally(() => { if (gen === genRef.current) setPending(false); });
  };

  // A job started before the panel was closed is still running in the host.
  useEffect(() => {
    let current = true;
    const gen = genRef.current;
    host.CkStatus().then(
      found => { if (current && gen === genRef.current) setStatus(found); },
      error => { if (current && gen === genRef.current) setProblem(errorText(error)); },
    );
    return () => { current = false; };
  }, [host]);

  useEffect(() => {
    if (!status.running) return undefined;
    const gen = genRef.current;
    const timer = setTimeout(() => {
      host.CkStatus().then(
        found => { if (gen === genRef.current) { setProblem(''); setStatus(found); } },
        // A new object schedules the next poll after a failed read.
        error => { if (gen === genRef.current) { setProblem(errorText(error)); setStatus(current => ({ ...current })); } },
      );
    }, CK_POLL_MS);
    return () => clearTimeout(timer);
  }, [host, status]);

  const start = () => run(async () => {
    const started = await host.CkStart(job, plugin.trim(), job === 'animdata' ? outputDir.trim() : '');
    setStatus({ job, running: started.running, warnings: started.warnings });
    return host.CkStatus();
  });

  const restore = async () => {
    const ok = await confirm({
      title: 'Restore the newest Creation Kit backup?',
      message: 'Files it overwrites are first copied into the replaced folder of the backup. Files added since the '
        + 'backup was taken are moved into its created folder.',
      confirmLabel: 'Restore',
      danger: true,
    });
    if (!ok) return;
    setPending(true);
    setProblem('');
    setNotice('');
    host.CkRestore().then(
      done => setNotice(`Restored ${done.restored} files and set ${done.moved} aside in ${done.folder}`),
      error => setProblem(errorText(error)),
    ).finally(() => setPending(false));
  };

  const merge = (kind: 'precombined' | 'previs') => {
    setPending(true);
    setProblem('');
    setNotice('');
    host.CkMerge(kind, plugin.trim()).then(
      done => setNotice([
        `Merged ${done.cells} cells into ${plugin.trim()}; a copy of the plugin is in ${done.backup}.`,
        done.addedMasters.length ? `Added masters: ${done.addedMasters.join(', ')}.` : '',
        ...done.warnings,
      ].filter(Boolean).join(' ')),
      error => setProblem(errorText(error)),
    ).finally(() => setPending(false));
  };

  return (
    <section className="mods-section" aria-label="Creation Kit">
      <h3>Creation Kit jobs</h3>
      <div className="mods-row">
        <select aria-label="Creation Kit job" value={job} onChange={event => setJob(event.target.value)}>
          {CK_JOBS.map(([id, label]) => <option key={id} value={id}>{label}</option>)}
        </select>
        <input aria-label="Plugin for the Creation Kit" placeholder="Plugin, e.g. MyMod.esp" value={plugin}
          onChange={event => setPlugin(event.target.value)} />
        {job === 'animdata' && (
          <input aria-label="AnimTextData output folder" className="mods-grow" placeholder="Empty output folder"
            value={outputDir} onChange={event => setOutputDir(event.target.value)} />
        )}
        <button type="button" disabled={pending || status.running || !plugin.trim()} onClick={start}>Start</button>
        <button type="button" disabled={pending || !status.running} onClick={() => run(() => host.CkCancel())}>Cancel</button>
        <button type="button" disabled={pending || status.running} onClick={() => void restore()}>Restore last backup</button>
        <button type="button" disabled={pending || status.running || !plugin.trim()} onClick={() => merge('precombined')}>
          Merge CombinedObjects.esp
        </button>
        <button type="button" disabled={pending || status.running || !plugin.trim()} onClick={() => merge('previs')}>
          Merge PreVis.esp
        </button>
      </div>
      {notice && <div role="status" className="mods-muted">{notice}</div>}
      {problem && <div className="mods-error" role="alert">{problem}</div>}
      <CkStatusView status={status} />
    </section>
  );
}

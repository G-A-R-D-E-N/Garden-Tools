import { useEffect, useState } from 'react';
import { X } from 'lucide-react';
import { errorText } from './errors';
import './PluginMergeDialog.css';
import { focusOnMount } from './overlay';

export interface MergeRequest {
  loadPlugins: () => Promise<string[]>;
  run: (sources: string[], target: string, apply: boolean) => Promise<string>;
  title?: string;
  description?: string;
  previewOk?: string;
  actionLabel?: string;
}

const PREVIEW_OK = 'DRY RUN: would merge';
const DESCRIPTION = 'Copies every record of the checked plugins into the target, renumbering FormIDs that collide and combining masters. '
  + 'The source plugins are never changed. Plugins with cells, worlds, dialogue or quest children are refused.';
const NAME_OK = /^[^\\/:*?"<>|]+$/;

const withExtension = (name: string) => (/\.(esp|esm|esl)$/i.test(name) ? name : `${name}.esp`);

export default function PluginMergeDialog({ req, onClose }: { req: MergeRequest; onClose: (result: string | null) => void }) {
  const [names, setNames] = useState<string[]>([]);
  const [sources, setSources] = useState<string[]>([]);
  const [target, setTarget] = useState('');
  const [report, setReport] = useState('');
  const [ready, setReady] = useState(false);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');

  useEffect(() => {
    let cancelled = false;
    req.loadPlugins().then(list => { if (!cancelled) setNames(list); })
      .catch(e => { if (!cancelled) setError('Could not read the load order: ' + errorText(e)); });
    return () => { cancelled = true; };
  }, [req]);

  const invalidate = () => { setReport(''); setReady(false); setError(''); };
  const toggle = (name: string) => {
    invalidate();
    setSources(current => current.includes(name) ? current.filter(n => n !== name) : [...current, name]);
  };

  const title = req.title ?? 'Merge plugins';
  const actionLabel = req.actionLabel ?? 'Merge';
  const ordered = names.filter(name => sources.includes(name));
  const close = () => { if (!busy) onClose(null); };
  const trimmed = target.trim();
  const targetFull = withExtension(trimmed).toLowerCase();
  const targetIsSource = trimmed.length > 0 && sources.some(s => s.toLowerCase() === targetFull);
  const canPreview = !busy && sources.length > 0 && NAME_OK.test(trimmed) && !targetIsSource;

  const preview = async () => {
    setBusy(true); setError('');
    try {
      const text = await req.run(ordered, trimmed, false);
      setReport(text);
      setReady(text.startsWith(req.previewOk ?? PREVIEW_OK));
    } catch (e) {
      setReport(''); setReady(false); setError('Preview failed: ' + errorText(e));
    } finally { setBusy(false); }
  };

  const merge = async () => {
    setBusy(true); setError('');
    try {
      onClose(await req.run(ordered, trimmed, true));
    } catch (e) {
      setError(`${actionLabel} failed: ` + errorText(e));
      setBusy(false);
    }
  };

  return (
    <div className="ptd-overlay" onClick={close}>
      <div className="ptd-modal glass-panel pmd-modal" role="dialog" aria-label={title}
           onClick={e => e.stopPropagation()}
           tabIndex={-1} ref={focusOnMount}
           onKeyDown={e => { if (e.key === 'Escape') { e.stopPropagation(); close(); } }}>
        <div className="ptd-header">
          <span className="ptd-title">{title}</span>
          <button className="ptd-close" disabled={busy} onClick={close} title="Cancel (Esc)"><X size={15} /></button>
        </div>
        <div className="ptd-desc">
          {req.description ?? DESCRIPTION}
        </div>
        <div className="pmd-sources" role="group" aria-label="Source plugins">
          <SourceChoices names={names} sources={sources} busy={busy} onToggle={toggle} />
        </div>
        <label className="ptd-extra">
          <span>Target plugin (an existing editable plugin or a new name)</span>
          <input list="pmd-targets" value={target} disabled={busy} placeholder="MergedPlugins.esp"
                 onChange={e => { invalidate(); setTarget(e.target.value); }} />
          <datalist id="pmd-targets">{names.map(name => <option key={name} value={name} />)}</datalist>
        </label>
        {targetIsSource && <div className="ptd-note ptd-note-warn">The target cannot also be a source.</div>}
        {error && <div className="ptd-note ptd-note-warn">{error}</div>}
        {report && <pre className="pmd-report" aria-label="Merge report">{report}</pre>}
        <div className="ptd-actions">
          <button className="ptd-btn" disabled={busy} onClick={close}>Cancel</button>
          <button className="ptd-btn" disabled={!canPreview} onClick={preview}>Preview</button>
          <button className="ptd-btn ptd-btn-primary" disabled={!ready || busy} onClick={merge}>{actionLabel}</button>
        </div>
      </div>
    </div>
  );
}

function SourceChoices({ names, sources, busy, onToggle }: {
  names: string[]; sources: string[]; busy: boolean; onToggle: (name: string) => void;
}) {
  if (names.length === 0) return <div className="ptd-note">No plugins are loaded.</div>;
  return (
    <>
      {names.map(name => (
        <label key={name} className="pmd-source">
          <input type="checkbox" checked={sources.includes(name)} disabled={busy} onChange={() => onToggle(name)} />
          <span>{name}</span>
        </label>
      ))}
    </>
  );
}

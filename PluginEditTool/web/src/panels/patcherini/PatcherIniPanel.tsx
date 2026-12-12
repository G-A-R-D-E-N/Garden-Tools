import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { FileCog, FolderOpen, FilePlus2, Save, X, Plus, Search, Eye } from 'lucide-react';
import {
  getBackend, getPatcherIni,
  type PatcherAddEntryResult, type PatcherDiagnostic, type PatcherFormat, type PatcherIniFile,
  type PatcherPreview, type PatcherValidation, type SearchHit,
} from '../../core/backend';
import { bridgeErrorText } from '../../core/errors';
import {
  ADD_FIELDS, FORMATS, ROBCO_KEYS, addEntryFields, diagnosticRange, formReference, insertAt,
  isPatcherFormat, restoreLineEndings, splitEditorLines, splitLineEndings, suggestedPath, worstSeverityByLine,
  type LineEndings,
} from './patcherIniModel';
import './PatcherIniPanel.css';

const VALIDATE_DELAY_MS = 400;
const LOOKUP_DELAY_MS = 250;

const fileName = (path: string) => path.split(/[\\/]/).pop() || path;

export default function PatcherIniPanel({ onClose }: { onClose: () => void }) {
  const [format, setFormat] = useState<PatcherFormat>('bos');
  const [text, setText] = useState('');
  const [path, setPath] = useState('');
  const [saved, setSaved] = useState('');
  const [endings, setEndings] = useState<LineEndings>({ byLine: new Map(), fallback: '\n' });
  const [validation, setValidation] = useState<PatcherValidation | null>(null);
  const [preview, setPreview] = useState<PatcherPreview | null>(null);
  const [message, setMessage] = useState('');
  const [error, setError] = useState('');
  const [validateError, setValidateError] = useState('');
  const [query, setQuery] = useState('');
  const [hits, setHits] = useState<SearchHit[]>([]);
  const [values, setValues] = useState<Record<string, string>>({});
  const [rows, setRows] = useState([{ key: ROBCO_KEYS[0], value: '' }]);
  const editor = useRef<HTMLTextAreaElement>(null);
  const gutter = useRef<HTMLDivElement>(null);
  const validateSeq = useRef(0);
  const latestText = useRef(text);
  useEffect(() => { latestText.current = text; }, [text]);
  const dirty = text !== saved;
  const host = getPatcherIni();
  const backend = getBackend();

  useEffect(() => {
    if (!backend) return undefined;
    const seq = ++validateSeq.current;
    const timer = window.setTimeout(async () => {
      try {
        const answer = JSON.parse(await backend.PatcherIniValidate(format, text, null)) as PatcherValidation;
        if (seq === validateSeq.current) { setValidation(answer); setValidateError(''); }
      } catch (e) {
        if (seq === validateSeq.current) { setValidation(null); setValidateError(bridgeErrorText(e)); }
      }
    }, VALIDATE_DELAY_MS);
    return () => window.clearTimeout(timer);
  }, [backend, format, text]);

  useEffect(() => {
    if (!backend || query.trim() === '') { setHits([]); return undefined; }
    let cancelled = false;
    const timer = window.setTimeout(async () => {
      try {
        const found = JSON.parse(await backend.SearchRecords(query, '')) as SearchHit[];
        if (!cancelled) setHits(found.slice(0, 40));
      } catch {
        if (!cancelled) setHits([]);
      }
    }, LOOKUP_DELAY_MS);
    return () => { cancelled = true; window.clearTimeout(timer); };
  }, [backend, query]);

  const diagnostics = validation?.Diagnostics ?? [];
  const marks = useMemo(() => worstSeverityByLine(diagnostics), [diagnostics]);
  const lineCount = useMemo(() => splitEditorLines(text).length, [text]);

  const fail = (e: unknown) => { setError(bridgeErrorText(e)); setMessage(''); };
  const confirmDiscard = () => !dirty || window.confirm('Discard the unsaved changes to this INI?');

  const load = (next: { text: string; path: string; format: PatcherFormat }) => {
    const { text: lf, endings: found } = splitLineEndings(next.text);
    setEndings(found);
    setText(lf);
    setSaved(lf);
    setPath(next.path);
    setFormat(next.format);
    setPreview(null);
    setError('');
    setMessage('');
  };

  const newFile = () => {
    if (confirmDiscard()) load({ text: '', path: '', format });
  };

  const openFile = async () => {
    if (!host || !confirmDiscard()) return;
    try {
      const picked = await host.BrowseForOpen();
      if (!picked) return;
      const file = JSON.parse(await host.Read(picked)) as PatcherIniFile;
      load({ text: file.Text, path: picked, format: isPatcherFormat(file.Format) ? file.Format : format });
      setMessage(`Opened ${fileName(picked)}`);
    } catch (e) { fail(e); }
  };

  const save = async (asNew: boolean) => {
    if (!host) return;
    const sent = text;
    try {
      let target = asNew ? '' : path;
      if (!target) target = await host.BrowseForSave(suggestedPath(format, path));
      if (!target) return;
      await host.Write(target, restoreLineEndings(sent, endings));
      setPath(target);
      setSaved(sent);
      setError('');
      setMessage(`Saved ${fileName(target)}`);
    } catch (e) { fail(e); }
  };

  const runPreview = async () => {
    if (!backend) return;
    try {
      setPreview(JSON.parse(await backend.PatcherIniPreview(format, text, null)) as PatcherPreview);
      setError('');
    } catch (e) { setPreview(null); fail(e); }
  };

  const addEntry = async () => {
    if (!backend) return;
    const sent = text;
    try {
      const fields = addEntryFields(format, values, rows);
      const added = JSON.parse(await backend.PatcherIniAddEntry(format, sent, fields)) as PatcherAddEntryResult;
      if (latestText.current !== sent) {
        setError('The text changed while the entry was being added; add it again.');
        setMessage('');
        return;
      }
      setText(added.Text);
      setError('');
      setMessage(`Added line ${added.LineNumber}`);
    } catch (e) { fail(e); }
  };

  const selectDiagnostic = (row: PatcherDiagnostic) => {
    const { from, to } = diagnosticRange(text, row);
    const area = editor.current;
    if (!area) return;
    area.focus();
    area.setSelectionRange(from, to);
  };

  const insertReference = (hit: SearchHit) => {
    const area = editor.current;
    const next = insertAt(text, area?.selectionStart ?? text.length, formReference(format, hit));
    setText(next.text);
    window.setTimeout(() => { area?.focus(); area?.setSelectionRange(next.caret, next.caret); }, 0);
  };

  const close = useCallback(() => {
    if (!dirty || window.confirm('Close with unsaved changes to this INI?')) onClose();
  }, [dirty, onClose]);

  const formatMeta = FORMATS.find(f => f.id === format);

  return (
    <div className="pi-overlay">
      <div className="pi-modal">
        <div className="pi-header">
          <span className="pi-title"><FileCog size={16} /> Patcher INIs</span>
          <select aria-label="Patcher format" value={format} onChange={e => setFormat(e.target.value as PatcherFormat)}>
            {FORMATS.map(f => <option key={f.id} value={f.id}>{f.label}</option>)}
          </select>
          <button onClick={newFile} title="Start an empty file in this format"><FilePlus2 size={14} /> New</button>
          <button onClick={openFile} disabled={!host}><FolderOpen size={14} /> Open</button>
          <button onClick={() => save(false)} disabled={!host}><Save size={14} /> Save</button>
          <button onClick={() => save(true)} disabled={!host}>Save as</button>
          <span className="pi-path" title={path}>{path ? fileName(path) : `Unsaved (${formatMeta?.fileHint})`}{dirty ? ' *' : ''}</span>
          <button className="pi-close" onClick={close} title="Close"><X size={16} /></button>
        </div>
        {(!host || !backend) && <div className="pi-warning">Patcher INI bridge not available in this build.</div>}
        {(error || validateError) && <div className="pi-error" role="alert">{error || validateError}</div>}
        {message && !error && <div className="pi-message">{message}</div>}
        <div className="pi-body">
          <div className="pi-editor-column">
            <div className="pi-editor">
              <div className="pi-gutter" ref={gutter} aria-hidden="true">
                {Array.from({ length: lineCount }, (_, i) => (
                  <div key={i} className={`pi-gutter-line ${marks.get(i + 1) ?? ''}`}>{i + 1}</div>
                ))}
              </div>
              <textarea
                ref={editor}
                className="pi-textarea"
                aria-label="INI text"
                spellCheck={false}
                wrap="off"
                value={text}
                onChange={e => setText(e.target.value)}
                onScroll={e => { if (gutter.current) gutter.current.scrollTop = e.currentTarget.scrollTop; }}
              />
            </div>
            <div className="pi-findings">
              <div className="pi-findings-head">
                {validation
                  ? `${validation.Errors} errors, ${validation.Warnings} warnings, ${validation.Infos} notes${validation.EnvironmentLoaded ? '' : ' (load plugins to check records)'}`
                  : 'Checking...'}
              </div>
              <ul>
                {diagnostics.map((row, i) => (
                  <li key={i} className={row.Severity}>
                    <button onClick={() => selectDiagnostic(row)}>Line {row.Line}: {row.Message}</button>
                  </li>
                ))}
              </ul>
            </div>
          </div>
          <div className="pi-side">
            <section>
              <h4><Search size={13} /> Look up a record</h4>
              <input aria-label="Look up a record" value={query} onChange={e => setQuery(e.target.value)} placeholder="EditorID or FormID" />
              <ul className="pi-hits">
                {hits.map(hit => (
                  <li key={hit.FormKey + hit.Type}>
                    <button onClick={() => insertReference(hit)} title="Insert at the cursor">
                      {hit.EditorID || hit.FormKey} <small>{hit.Type} {hit.Plugin}</small>
                    </button>
                  </li>
                ))}
              </ul>
            </section>
            <section>
              <h4><Plus size={13} /> Add an entry</h4>
              {format === 'robco' ? (
                <>
                  {rows.map((row, i) => (
                    <div className="pi-row" key={i}>
                      <select aria-label={`Key ${i + 1}`} value={row.key}
                        onChange={e => setRows(rows.map((r, j) => (j === i ? { ...r, key: e.target.value } : r)))}>
                        {ROBCO_KEYS.map(k => <option key={k}>{k}</option>)}
                      </select>
                      <input aria-label={`Value ${i + 1}`} value={row.value} placeholder="Plugin.esp|800,Plugin.esp|801"
                        onChange={e => setRows(rows.map((r, j) => (j === i ? { ...r, value: e.target.value } : r)))} />
                    </div>
                  ))}
                  <button onClick={() => setRows([...rows, { key: ROBCO_KEYS[0], value: '' }])}>Add segment</button>
                </>
              ) : ADD_FIELDS[format].map(spec => (
                <label className="pi-field" key={spec.name}>
                  <span>{spec.label}</span>
                  {spec.options ? (
                    <select value={values[spec.name] ?? spec.options[0]}
                      onChange={e => setValues({ ...values, [spec.name]: e.target.value })}>
                      {spec.options.map(o => <option key={o}>{o}</option>)}
                    </select>
                  ) : (
                    <input value={values[spec.name] ?? ''} placeholder={spec.placeholder}
                      onChange={e => setValues({ ...values, [spec.name]: e.target.value })} />
                  )}
                </label>
              ))}
              <button className="pi-primary" onClick={addEntry} disabled={!backend}>Add to file</button>
            </section>
            <section>
              <h4><Eye size={13} /> Preview</h4>
              <button onClick={runPreview} disabled={!backend}>Show targeted records</button>
              {preview && (
                <div className="pi-preview">
                  {preview.Entries.length === 0 && <p>No entries.</p>}
                  {preview.Entries.map(entry => (
                    <div key={entry.Line} className="pi-preview-entry">
                      <strong>Line {entry.Line}: {entry.Summary}</strong>
                      {entry.Targets.map((target, i) => (
                        <div key={i} className="pi-target">
                          {target.Role}: {target.EditorID || target.FormKey}{target.Name ? ` "${target.Name}"` : ''} <small>{target.Type} {target.Plugin}</small>
                        </div>
                      ))}
                      {entry.Truncated && <div className="pi-note">Showing {entry.Targets.length} of {entry.TotalTargets}</div>}
                      {entry.Notes.map((note, i) => <div key={i} className="pi-note">{note}</div>)}
                    </div>
                  ))}
                  {preview.Truncated && <p className="pi-note">Showing the first {preview.Entries.length} of {preview.TotalEntries} entries.</p>}
                </div>
              )}
            </section>
          </div>
        </div>
      </div>
    </div>
  );
}

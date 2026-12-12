import { useEffect, useEffectEvent, useRef, useState, type ChangeEvent } from 'react';
import { AlertTriangle, ChevronLeft, ChevronRight } from 'lucide-react';
import {
  getBackend,
  type StringsHost, type TranslationApplyResult, type TranslationPage,
} from '../../core/backend';
import { errorText } from '../../core/errors';
import {
  editsToRows, effectiveTarget, filterRows, importedEdits, mergeSuggestions, rowStatus, setEdit, settledKeys,
  type Edits, type TranslationFilter,
} from './translationModel';
import './LocalizationPanel.css';

const LANGUAGES = ['en', 'de', 'it', 'es', 'esmx', 'fr', 'pl', 'ptbr', 'cn', 'ru', 'ja'];
const PAGE_SIZE = 500;

const summary = (result: TranslationApplyResult) =>
  Object.entries(result.counts).filter(([, n]) => n > 0).map(([name, n]) => `${n} ${name}`).join(', ') || 'nothing to do';

const download = (text: string, name: string, type: string) => {
  const url = URL.createObjectURL(new Blob([text], { type }));
  const link = document.createElement('a');
  link.href = url;
  link.download = name;
  link.click();
  URL.revokeObjectURL(url);
};

interface Props {
  strings: StringsHost;
  plugin: string;
  language: string;
  onDirty: (dirty: boolean) => void;
}

export default function TranslationGrid({ strings, plugin, language, onDirty }: Props) {
  const [source, setSource] = useState('en');
  const [target, setTarget] = useState(language === 'en' ? 'fr' : language);
  const [page, setPage] = useState<TranslationPage | null>(null);
  const [edits, setEdits] = useState<Edits>({});
  const [filter, setFilter] = useState<TranslationFilter>('all');
  const [search, setSearch] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [message, setMessage] = useState('');
  const [needsSave, setNeedsSave] = useState(false);
  const seq = useRef(0);
  const pageSeq = useRef(0);
  const importRef = useRef<HTMLInputElement>(null);
  const editCount = Object.keys(edits).length;
  const locked = editCount > 0;

  useEffect(() => { onDirty(editCount > 0 || needsSave); }, [editCount, needsSave, onDirty]);

  const run = async (label: string, work: () => Promise<void>) => {
    const mine = ++seq.current;
    setBusy(true);
    setError('');
    try { await work(); } catch (e) {
      if (seq.current === mine) setError(`${label}: ${errorText(e)}`);
    } finally { if (seq.current === mine) setBusy(false); }
  };

  const collect = async (offset: number, dictionary = '', format = '') =>
    JSON.parse(await strings.TranslationCollect(plugin, source, target, '', 'all', offset, PAGE_SIZE, dictionary, format)) as TranslationPage;

  const showPage = async (offset: number, dictionary = '') => {
    const mine = ++pageSeq.current;
    const result = await collect(offset, dictionary);
    if (pageSeq.current !== mine) return null;
    setPage(result);
    return result;
  };

  const load = (offset: number) => run('Could not collect texts', async () => { await showPage(offset); });

  const scope = `${plugin}\n${source}\n${target}`;
  const [loadedScope, setLoadedScope] = useState(scope);
  if (loadedScope !== scope) {
    setLoadedScope(scope);
    setPage(null);
    setMessage('');
  }

  const loadFirst = useEffectEvent(() => { void load(0); });
  useEffect(() => {
    pageSeq.current++;
    if (plugin) queueMicrotask(loadFirst);
  }, [plugin, source, target]);

  const suggest = () => run('Could not suggest from the dictionary', async () => {
    if (page?.localized) await strings.TranslationDictionaryBuild(plugin, source, target, '', 0, 1);
    const result = await showPage(page?.offset ?? 0, `${source}>${target}`).catch((e: unknown) => {
      if (page?.localized || !/TranslationDictionaryMissing|No dictionary named/.test(errorText(e))) throw e;
      throw new Error(`no ${source}>${target} dictionary yet; a plugin that is not localized needs one built from a translated plugin first (translation_dictionary_build with target_plugin)`);
    });
    if (!result) return;
    const filled = Object.keys(mergeSuggestions(result.rows, edits)).length - editCount;
    setEdits(current => mergeSuggestions(result.rows, current));
    setMessage(`Filled ${filled} blank targets from the dictionary.`);
  });

  const exportAs = (format: 'csv' | 'json') => run('Could not export', async () => {
    const result = await collect(0, '', format);
    download(result.export?.text ?? '', `${plugin}-${source}-${target}.${format}`,
             format === 'csv' ? 'text/csv' : 'application/json');
  });

  const importChosen = async (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (!file) return;
    const text = await file.text();
    await run('Could not import', async () => {
      const result = JSON.parse(await strings.TranslationApply(plugin, text, source, target, true, true)) as TranslationApplyResult;
      setEdits(current => importedEdits(result.results, current));
      setMessage(`Imported rows: ${summary(result)}.`);
    });
  };

  const submit = (dryRun: boolean) => run(dryRun ? 'Could not preview' : 'Could not apply', async () => {
    const sent = edits;
    const sentRows = editsToRows(sent);
    const result = JSON.parse(await strings.TranslationApply(plugin, JSON.stringify(sentRows), source, target, true, dryRun)) as TranslationApplyResult;
    if (dryRun) {
      setMessage(`Preview: ${summary(result)}.`);
      return;
    }
    const settled = settledKeys(result.results, sent);
    const refused = sentRows.length - settled.size;
    setMessage(`Applied: ${summary(result)}.${refused > 0 ? ` ${refused} edits were not applied and are kept.` : ''}`);
    setEdits(current => Object.fromEntries(Object.entries(current)
      .filter(([key, edit]) => !settled.has(key) || sent[key].target !== edit.target)));
    if (result.pending === true) setNeedsSave(true);
    const refreshed = await showPage(page?.offset ?? 0);
    if (refreshed?.pending === true) setNeedsSave(true);
  });

  const save = () => run('Could not save', async () => {
    if (page?.localized) {
      await strings.SaveStringTables(plugin, target);
    } else {
      const backend = getBackend();
      if (!backend) throw new Error('Plugin bridge not available.');
      const saved = await backend.SavePlugin(plugin, '');
      if (/error|fail/i.test(saved)) throw new Error(saved);
    }
    setNeedsSave(false);
    setMessage('Saved.');
  });

  const rows = page ? filterRows(page.rows, edits, filter, search) : [];
  const localized = page?.localized ?? false;
  const stateText = (status: string) => status === 'changed' ? 'Changed' : status === 'translated' ? 'Translated' : 'Untranslated';

  return (
    <>
      <div className="localization-toolbar">
        <select aria-label="Source language" value={source} onChange={e => setSource(e.target.value)} disabled={busy || locked}>
          {LANGUAGES.map(l => <option key={l} value={l}>{l}</option>)}
        </select>
        <select aria-label="Target language" value={target} onChange={e => setTarget(e.target.value)} disabled={busy || locked || needsSave}>
          {LANGUAGES.map(l => <option key={l} value={l}>{l}</option>)}
        </select>
        <select aria-label="Filter rows" value={filter} onChange={e => setFilter(e.target.value as TranslationFilter)}>
          <option value="all">All</option>
          <option value="untranslated">Untranslated</option>
          <option value="changed">Changed</option>
        </select>
        <div className="localization-search">
          <input aria-label="Search translations" value={search} onChange={e => setSearch(e.target.value)} placeholder="Source, target or editor ID" />
        </div>
      </div>

      <div className="localization-actions">
        <button onClick={suggest} disabled={busy || !page}>Suggest from dictionary</button>
        <button onClick={() => exportAs('csv')} disabled={busy || !plugin}>Export CSV</button>
        <button onClick={() => exportAs('json')} disabled={busy || !plugin}>Export JSON</button>
        <button onClick={() => importRef.current?.click()} disabled={busy || !plugin}>Import</button>
        <input ref={importRef} type="file" accept=".json,.csv,application/json,text/csv" aria-label="Import translations" hidden onChange={importChosen} />
        <button onClick={() => submit(true)} disabled={busy || !locked}>Preview</button>
        <button onClick={() => submit(false)} disabled={busy || !locked}>Apply</button>
        <button onClick={save} disabled={busy || !needsSave}>Save</button>
        {locked && <span className="localization-pending">{`${editCount} unapplied edits`}</span>}
        {!locked && needsSave && <span className="localization-pending">{localized ? 'Unsaved string tables' : 'Unsaved plugin'}</span>}
        {message && <span>{message}</span>}
      </div>

      <div className="localization-body">
        {error && (
          <div className="papyrus-banner error">
            <AlertTriangle size={15} />
            <span className="papyrus-banner-text">{error}</span>
          </div>
        )}
        {!page ? (
          <div className="nif-view-empty">{!plugin ? 'Pick a plugin to translate.' : busy ? 'Loading…' : ''}</div>
        ) : (
          <>
            <div className="localization-pager">
              <button onClick={() => load(Math.max(0, page.offset - PAGE_SIZE))} disabled={busy || page.offset === 0}>
                <ChevronLeft size={13} /> Prev
              </button>
              <span>
                {`${page.total === 0 ? 0 : page.offset + 1}-${page.offset + page.rows.length} of ${page.total.toLocaleString()}`}
                {` (${page.counts.translated} translated, ${page.counts.untranslated} untranslated)`}
              </span>
              <button onClick={() => load(page.offset + PAGE_SIZE)} disabled={busy || page.offset + PAGE_SIZE >= page.total}>
                Next <ChevronRight size={13} />
              </button>
            </div>
            {page.total === 0 ? (
              <div className="nif-view-empty">This plugin has no translatable text.</div>
            ) : (
              <table className="localization-table localization-grid">
                <thead>
                  <tr><th>Record</th><th>Source ({source})</th><th>Target ({target})</th><th>Status</th></tr>
                </thead>
                <tbody>
                  {rows.map(row => (
                    <tr key={row.key}>
                      <td>{`${row.editorId || row.formKey} ${row.record}:${row.subrecord}`}</td>
                      <td className="localization-text">{row.source}</td>
                      <td>
                        <textarea aria-label={`Target for ${row.key}`} rows={2} value={effectiveTarget(row, edits)}
                                  onChange={e => setEdits(current => setEdit(current, row, e.target.value))} />
                      </td>
                      <td className="localization-status">{stateText(rowStatus(row, edits))}</td>
                    </tr>
                  ))}
                </tbody>
              </table>
            )}
          </>
        )}
      </div>
    </>
  );
}

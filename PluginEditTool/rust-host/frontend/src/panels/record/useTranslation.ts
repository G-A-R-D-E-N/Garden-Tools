import { useEffect, useEffectEvent, useRef, useState, type ChangeEvent } from 'react';
import { getBackend, type StringsHost, type TranslationApplyResult, type TranslationPage } from '../../core/backend';
import { errorText, saveFailureText } from '../../core/errors';
import { useDialogs } from '../../core/useDialogs';
import { editsToRows, importedEdits, mergeSuggestions, settledKeys, type Edits } from './translationModel';
import { saveStringTables } from './useStringActions';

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

interface Options {
  strings: StringsHost;
  plugin: string;
  language: string;
}

function useTranslationPage({ strings, plugin, language }: Options) {
  const [source, setSource] = useState('en');
  const [target, setTarget] = useState(language === 'en' ? 'fr' : language);
  const [page, setPage] = useState<TranslationPage | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [message, setMessage] = useState('');
  const [needsSave, setNeedsSave] = useState(false);
  const seq = useRef(0);
  const pageSeq = useRef(0);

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
    if (result.pending === true) setNeedsSave(true);
    return result;
  };

  const load = (offset: number) => run('Could not collect texts', async () => { await showPage(offset); });

  const scope = `${plugin}\n${source}\n${target}`;
  const [loadedScope, setLoadedScope] = useState(scope);
  if (loadedScope !== scope) {
    setLoadedScope(scope);
    setPage(null);
    setMessage('');
    setNeedsSave(false);
  }

  const loadFirst = useEffectEvent(() => { void load(0); });
  useEffect(() => {
    pageSeq.current++;
    if (plugin) queueMicrotask(loadFirst);
  }, [plugin, source, target]);

  return {
    source, setSource, target, setTarget, page, busy, error, message, setMessage, needsSave, setNeedsSave,
    run, collect, showPage, load,
  };
}

export function useTranslation(options: Options & { onDirty: (dirty: boolean) => void }) {
  const { strings, plugin, onDirty } = options;
  const { confirm } = useDialogs();
  const pages = useTranslationPage(options);
  const { source, target, page, run, collect, showPage, setMessage, needsSave, setNeedsSave } = pages;
  const [edits, setEdits] = useState<Edits>({});
  const editCount = Object.keys(edits).length;

  useEffect(() => { onDirty(editCount > 0 || needsSave); }, [editCount, needsSave, onDirty]);

  const suggest = () => run('Could not suggest from the dictionary', async () => {
    if (page?.localized) await strings.TranslationDictionaryBuild(plugin, source, target, '', 0, 1);
    const result = await showPage(page?.offset ?? 0, `${source}>${target}`);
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
    await showPage(page?.offset ?? 0);
  });

  const save = () => run('Could not save', async () => {
    if (page?.localized) {
      await saveStringTables(strings, plugin, target, confirm);
    } else {
      const backend = getBackend();
      if (!backend) throw new Error('Plugin bridge not available.');
      const saved = await backend.SavePlugin(plugin, '');
      if (saveFailureText(saved)) throw new Error(saved);
    }
    setNeedsSave(false);
    setMessage('Saved.');
  });

  return { ...pages, edits, setEdits, editCount, suggest, exportAs, importChosen, submit, save };
}

export type Translation = ReturnType<typeof useTranslation>;

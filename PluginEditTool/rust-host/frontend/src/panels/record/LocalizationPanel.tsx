import { useState, useEffect } from 'react';
import { Languages, X } from 'lucide-react';
import { getAppInterop, getStrings, type StringRow } from '../../core/backend';
import { errorText } from '../../core/errors';
import TranslationGrid from './TranslationGrid';
import { LocalizationRecordEdits } from './LocalizationRecordEdits';
import { parseStringIdSearch, stringWarnings } from './localizationDiagnostics';
import { useRecordStringEdits } from './useRecordStringEdits';
import { usePreviewGeneration } from '../../assetBrowser/preview/previewGeneration';
import { LocalizationBanners, LocalizationResults } from './LocalizationResults';
import { LocalizationActions, LocalizationToolbar, type LocalizationMode } from './LocalizationToolbar';
import { useStringActions } from './useStringActions';
import { useStringRows, useStringTables } from './useStringRows';
import { resolveInitialLanguage, toFallout4StringsCode } from '../../i18n/languages';
import '../papyrus/PapyrusPanel.css';
import './LocalizationPanel.css';

const LS = (k: string, d: string) => localStorage.getItem('localization.' + k) ?? d;
const setLS = (k: string, v: string) => localStorage.setItem('localization.' + k, v);

export default function LocalizationPanel({ onClose }: { onClose: () => void }) {
  const [plugins, setPlugins] = useState<string[]>([]);
  const [localized, setLocalized] = useState<string[]>([]);
  const environment = usePreviewGeneration();
  const [plugin, setPlugin] = useState('');
  const [language, setLanguage] = useState(() => LS('language', toFallout4StringsCode(resolveInitialLanguage())));
  const [query, setQuery] = useState('');
  const [applied, setApplied] = useState('');
  const [mode, setMode] = useState<LocalizationMode>('browse');
  const [translating, setTranslating] = useState(false);
  const strings = getStrings();
  const appInterop = getAppInterop();
  const unavailable = !strings;
  const rows = useStringRows(strings);
  const { page, editing, setEditing, busy, setBusy, setError, readPage } = rows;
  const { tables, skipped, listed, table, setTable, loadTables } = useStringTables(strings, rows);
  const locked = editing !== null || (mode === 'translate' && translating);
  const reload = () => loadTables(plugin, language, table, applied, page?.offset ?? 0);
  const actions = useStringActions(strings, { plugin, language, table }, { editing, setEditing, setBusy, setError }, reload);
  const records = useRecordStringEdits(strings, { environment, plugin, language }, { setBusy, setError, reload },
    name => setLocalized(names => [...names, name]));

  useEffect(() => {
    if (!appInterop) return;
    appInterop.GetPlugins()
      .then(raw => {
        const list = JSON.parse(raw) as { Key: string; IsLocalized?: boolean }[];
        setPlugins(list.map(row => row.Key));
        setLocalized(list.filter(row => row.IsLocalized).map(row => row.Key));
      })
      .catch(e => { setPlugins([]); setLocalized([]); setError('Could not list plugins: ' + errorText(e)); });
  }, [appInterop, environment, setError]);

  const selectPlugin = (name: string) => {
    if (locked) return;
    setPlugin(name);
    setQuery('');
    setApplied('');
    loadTables(name, language, table, '');
  };

  const selectLanguage = (lang: string) => {
    if (locked) return;
    setLanguage(lang);
    setLS('language', lang);
    loadTables(plugin, lang, table, applied);
  };

  const selectTable = (t: string) => {
    if (locked) return;
    setTable(t);
    readPage(plugin, language, t, applied, 0);
  };

  const submitSearch = () => {
    if (locked) return;
    const filter = query.trim();
    setApplied(filter);
    const id = parseStringIdSearch(filter);
    if (plugin && id !== null) rows.lookupId(plugin, language, id);
    else readPage(plugin, language, table, filter, 0);
  };

  const goTo = (start: number) => {
    if (locked) return;
    readPage(plugin, language, table, applied, start);
  };

  const startEdit = (index: number, row: StringRow) => {
    if (editing && editing.index !== index) return;
    setEditing({ id: row.id, index });
    actions.setDraft(row.text);
  };

  const status = { unavailable, locked, busy };
  const warnings = stringWarnings({ plugin, language, localized: localized.includes(plugin), listed, tables, lookup: rows.lookup });

  return (
    <div className="localization-workspace">
      <div className="papyrus-header">
        <span className="papyrus-title"><Languages size={16} /> Localization</span>
        <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
      </div>

      {unavailable && <div className="papyrus-warn">Strings bridge not available -- run the desktop app (not the browser dev server).</div>}

      <LocalizationToolbar pick={{ plugins, plugin, selectPlugin, language, selectLanguage, tables, table, selectTable }}
        view={{ mode, setMode }} search={{ query, setQuery, submitSearch }} status={status} />

      {mode === 'translate' ? (strings && <TranslationGrid strings={strings} plugin={plugin} language={language} onDirty={setTranslating} />) : <>
        <LocalizationActions actions={actions} localize={() => { void records.localize(); }}
          status={{ ...status, plugin, table, pending: tables.some(t => t.pending) }} />
        <LocalizationRecordEdits plugin={plugin} records={records} disabled={busy || unavailable || !plugin || locked} />

        <div className="localization-body">
          <LocalizationBanners skipped={skipped} warnings={warnings} notice={records.notice || rows.notice} error={rows.error} />
          <LocalizationResults page={page} lookup={rows.lookup} applied={applied}
            source={{ plugin, tableCount: tables.length }} edit={{ editing, setEditing, startEdit }}
            actions={actions} status={status} goTo={goTo} />
        </div>
      </>}
    </div>
  );
}

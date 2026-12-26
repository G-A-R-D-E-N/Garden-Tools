import { useRef } from 'react';
import { Search } from 'lucide-react';
import type { StringTableInfo } from '../../core/backend';
import type { StringActions } from './useStringActions';

const LANGUAGES = ['en', 'de', 'it', 'es', 'esmx', 'fr', 'pl', 'ptbr', 'cn', 'ru', 'ja'];

export type LocalizationMode = 'browse' | 'translate';

interface ToolbarProps {
  pick: {
    plugins: string[]; plugin: string; selectPlugin: (name: string) => void;
    language: string; selectLanguage: (language: string) => void;
    tables: StringTableInfo[]; table: string; selectTable: (table: string) => void;
  };
  view: { mode: LocalizationMode; setMode: (mode: LocalizationMode) => void };
  search: { query: string; setQuery: (query: string) => void; submitSearch: () => void };
  status: { unavailable: boolean; locked: boolean; busy: boolean };
}

export function LocalizationToolbar({ pick, view, search, status }: ToolbarProps) {
  const { plugins, plugin, selectPlugin, language, selectLanguage, tables, table, selectTable } = pick;
  const { mode, setMode } = view;
  const { query, setQuery, submitSearch } = search;
  const { unavailable, locked, busy } = status;
  return (
    <div className="localization-toolbar">
      <select aria-label="Plugin" value={plugin} onChange={e => selectPlugin(e.target.value)} disabled={unavailable || locked}>
        <option value="">Choose a plugin…</option>
        {plugins.map(p => <option key={p} value={p}>{p}</option>)}
      </select>
      <div className="localization-mode">
        <button aria-pressed={mode === 'browse'} onClick={() => setMode('browse')} disabled={locked}>Browse tables</button>
        <button aria-pressed={mode === 'translate'} onClick={() => setMode('translate')} disabled={locked}>Translate</button>
      </div>
      {mode === 'browse' && <>
      <select aria-label="Language" value={language} onChange={e => selectLanguage(e.target.value)} disabled={unavailable || locked}>
        {LANGUAGES.map(l => <option key={l} value={l}>{l}</option>)}
      </select>
      <select aria-label="String table" value={table} onChange={e => selectTable(e.target.value)} disabled={unavailable || locked || tables.length === 0}>
        {tables.length === 0 && <option value="">No tables</option>}
        {tables.map(t => <option key={t.kind} value={t.kind}>{`${t.pending ? '* ' : ''}${t.kind} (${typeof t.count === 'number' ? `${t.count}, ` : ''}${t.source})`}</option>)}
      </select>
      <form className="localization-search" onSubmit={e => { e.preventDefault(); submitSearch(); }}>
        <input aria-label="Search text or ID" value={query} onChange={e => setQuery(e.target.value)} placeholder="Text or ID"
               disabled={unavailable || !table || locked} />
        <button type="submit" disabled={unavailable || busy || !table || locked}>
          <Search size={13} /> Search
        </button>
      </form>
      </>}
    </div>
  );
}

interface ActionsProps {
  actions: StringActions;
  localize: () => void;
  status: { unavailable: boolean; locked: boolean; busy: boolean; plugin: string; table: string; pending: boolean };
}

export function LocalizationActions({ actions, localize, status }: ActionsProps) {
  const { newText, setNewText, importMode, setImportMode, addRow, exportTable, importChosen, saveTables, discardEdits } = actions;
  const { unavailable, locked, busy, plugin, table, pending } = status;
  const importRef = useRef<HTMLInputElement>(null);
  const noTable = unavailable || !table;
  const noPlugin = busy || unavailable || !plugin || locked;
  return (
    <div className="localization-actions">
      <input aria-label="New string text" value={newText} onChange={e => setNewText(e.target.value)} placeholder="New string text"
             disabled={noTable} />
      <button onClick={addRow} disabled={busy || noTable || newText === '' || locked}>Add string</button>
      <button onClick={exportTable} disabled={noTable}>Export</button>
      <button onClick={() => importRef.current?.click()} disabled={noTable || locked}>Import</button>
      <select aria-label="Import mode" value={importMode} onChange={e => setImportMode(e.target.value as 'merge' | 'replace')} disabled={unavailable}>
        <option value="merge">Merge</option>
        <option value="replace">Replace</option>
      </select>
      <input ref={importRef} type="file" accept=".json,application/json" aria-label="Import file" hidden onChange={importChosen} />
      <button onClick={localize} disabled={noPlugin}>Localize plugin</button>
      <button onClick={saveTables} disabled={noPlugin}>Save string tables</button>
      <button onClick={() => { void discardEdits(); }} disabled={noPlugin}>Discard edits</button>
      {pending && <span className="localization-pending">Unsaved edits</span>}
    </div>
  );
}

import { useEffect, useRef, useState, type ChangeEvent } from 'react';
import type { StringsHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useDialogs, type DialogApi } from '../../core/useDialogs';
import type { Editing } from './useStringRows';

interface Selection { plugin: string; language: string; table: string }

interface Surface {
  editing: Editing | null;
  setEditing: (editing: Editing | null) => void;
  setBusy: (busy: boolean) => void;
  setError: (message: string) => void;
}

function exportMismatch(text: string, table: string, language: string): string {
  let header: { kind?: unknown; language?: unknown } | null;
  try { header = JSON.parse(text) as { kind?: unknown; language?: unknown }; } catch { header = null; }
  const exportedKind = typeof header?.kind === 'string' ? header.kind : '';
  const exportedLanguage = typeof header?.language === 'string' ? header.language : '';
  if ((exportedKind && exportedKind !== table) || (exportedLanguage && exportedLanguage !== language)) {
    return `This export holds ${exportedKind || 'unknown'} strings for `
      + `${exportedLanguage || 'an unknown language'}, not ${table} (${language}).`;
  }
  return '';
}

async function retryConfirmed(kind: string, ask: () => Promise<boolean>,
                              call: (confirmed: boolean) => Promise<unknown>) {
  try {
    await call(false);
  } catch (e) {
    if (!errorText(e).includes(kind) || !await ask()) throw e;
    await call(true);
  }
}

export async function saveStringTables(strings: StringsHost, plugin: string, language: string,
                                       confirm: DialogApi['confirm']) {
  const save = (recover: boolean) => retryConfirmed('StringTablesChangedOnDisk', () => confirm({
    title: 'Overwrite changed string tables?', danger: true, confirmLabel: 'Overwrite',
    message: `The ${language} string tables of ${plugin} changed on disk. Overwrite them with the unsaved edits?`,
  }), force => force || recover
    ? strings.SaveStringTables(plugin, language, force, recover)
    : strings.SaveStringTables(plugin, language));
  await retryConfirmed('StagedStringsSessionConflict', () => confirm({
    title: 'Save edits made before a reload?', danger: true, confirmLabel: 'Save',
    message: `The unsaved ${language} string edits of ${plugin} were made before a reload. Save them anyway?`,
  }), save);
}

function exportTable(strings: StringsHost, { plugin, language, table }: Selection, setError: (message: string) => void) {
  strings.ExportStrings(plugin, language, table)
    .then(raw => {
      const url = URL.createObjectURL(new Blob([raw], { type: 'application/json' }));
      const link = document.createElement('a');
      link.href = url;
      link.download = `${plugin}-${table}-${language}.json`;
      link.click();
      URL.revokeObjectURL(url);
    })
    .catch(e => setError(`Could not export strings: ${errorText(e)}`));
}

export function useStringActions(strings: StringsHost | undefined, selection: Selection, surface: Surface, reload: () => void) {
  const { confirm: askConfirm } = useDialogs();
  const { plugin, language, table } = selection;
  const { editing, setEditing, setBusy, setError } = surface;
  const [draft, setDraft] = useState('');
  const [newText, setNewText] = useState('');
  const [importMode, setImportMode] = useState<'merge' | 'replace'>('merge');
  const draftRef = useRef(draft);
  const selectionRef = useRef({ plugin, language, table });
  useEffect(() => {
    draftRef.current = draft;
    selectionRef.current = { plugin, language, table };
  });

  const write = (label: string, call: (host: StringsHost) => Promise<unknown>, after: () => void = reload) => {
    if (!strings) return;
    const target = { plugin, language, table };
    setBusy(true);
    call(strings)
      .then(() => {
        setError('');
        const current = selectionRef.current;
        if (current.plugin !== target.plugin || current.language !== target.language ||
            current.table !== target.table) { setBusy(false); return; }
        after();
      })
      .catch(e => { setBusy(false); setError(`${label}: ${errorText(e)}`); });
  };

  const saveEdit = () => {
    if (!editing) return;
    const { id } = editing;
    const submitted = draft;
    write('Could not save edit', h => h.SetString(plugin, language, table, id, submitted), () => {
      if (draftRef.current !== submitted) { setBusy(false); return; }
      setEditing(null);
      reload();
    });
  };

  const removeRow = async (id: number) => {
    if (!await askConfirm({
      title: 'Remove string?', danger: true, confirmLabel: 'Remove',
      message: `Remove string ${id} from ${table} (${language})? Saving the string tables writes the removal.`,
    })) return;
    write('Could not remove string', h => h.RemoveString(plugin, language, table, id));
  };

  const discardEdits = async () => {
    if (!await askConfirm({
      title: 'Discard every string edit?',
      danger: true,
      confirmLabel: 'Discard',
      message: `Discard every unsaved edit in all ${language} string tables of ${plugin}? This cannot be undone.`,
    })) return;
    write('Could not discard string edits', h => retryConfirmed('StringsStillReferenced', () => askConfirm({
      title: 'Discard strings the plugin still uses?', danger: true, confirmLabel: 'Discard anyway',
      message: `The open plugin may still use these ${language} string tables. Discard them anyway?`,
    }), force => force ? h.DiscardStringEdits(plugin, language, true) : h.DiscardStringEdits(plugin, language)));
  };

  const addRow = () => write('Could not add string', h => h.AddString(plugin, language, table, newText), () => {
    setNewText('');
    reload();
  });

  const importChosen = async (e: ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    e.target.value = '';
    if (!file) return;
    const text = await file.text();
    const mismatch = exportMismatch(text, table, language);
    if (mismatch) {
      setError(mismatch);
      return;
    }
    if (importMode === 'replace' && !await askConfirm({
      title: 'Replace every string?', danger: true, confirmLabel: 'Replace',
      message: `Replace all strings in ${table} (${language}) with the rows in this file? Strings the file does not list are removed.`,
    })) return;
    write('Could not import strings', async h => h.ImportStrings(plugin, language, table, text, importMode));
  };

  return {
    draft, setDraft, newText, setNewText, importMode, setImportMode,
    saveEdit, removeRow, discardEdits, addRow, importChosen,
    saveTables: () => write('Could not save string tables', h => saveStringTables(h, plugin, language, askConfirm)),
    exportTable: () => { if (strings) exportTable(strings, selection, setError); },
  };
}

export type StringActions = ReturnType<typeof useStringActions>;

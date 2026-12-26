import { useCallback, useEffect, useRef, useState } from 'react';
import { getBackend, type Backend, type ConflictMatrix } from '../../core/backend';
import { errorText } from '../../core/errors';
import { readFieldValue, useRecordUndo } from '../../panels/record/recordUndo';
import { friendlyError } from '../friendlyErrors';
import { snapshotOf, type Snapshot } from './recordModel';

const textAt = (row: Record<string, unknown>, key: string, fallback: string) => {
  const value = typeof row[key] === 'string' ? row[key] : row[fallback];
  return typeof value === 'string' ? value : '';
};

function toMatrix(parsed: unknown, formKey: string): ConflictMatrix | null {
  if (!Array.isArray(parsed)) return parsed && typeof parsed === 'object' ? parsed as ConflictMatrix : null;
  const rows = parsed.filter((row): row is Record<string, unknown> => !!row && typeof row === 'object');
  const plugins = [...new Set(rows.map(row => textAt(row, 'plugin', 'Plugin')).filter(Boolean))];
  const first: Record<string, unknown> = rows[0] ?? {};
  return {
    FormKey: formKey,
    EditorID: textAt(first, 'editorId', 'EditorID'),
    Type: textAt(first, 'signature', 'Type'),
    Winner: plugins.length ? plugins[plugins.length - 1] : '',
    Plugins: plugins,
    Rows: [],
    Level: 'onlyone',
  };
}

export function useRecordEditor(plugin: string, formKey: string) {
  const [snap, setSnap] = useState<Snapshot | null>(null);
  const [error, setError] = useState('');
  const seq = useRef(0);

  const load = useCallback(async () => {
    const mine = ++seq.current;
    const b = getBackend();
    if (!b) { setError('No backend bridge.'); return; }
    try {
      const raw = await b.GetConflictMatrix(formKey) as unknown;
      const parsed = (typeof raw === 'string' ? (raw ? JSON.parse(raw) : null) : raw ?? null) as unknown;
      const matrix = toMatrix(parsed, formKey);
      if (mine !== seq.current) return;
      const next = matrix ? snapshotOf(matrix, plugin) : null;
      setSnap(next);
      if (!next) setError(`${formKey} is not in ${plugin}.`);
    } catch (e) {
      if (mine === seq.current) setError(friendlyError(errorText(e)).text);
    }
  }, [plugin, formKey]);

  useEffect(() => { void Promise.resolve().then(load); }, [load]);

  const undo = useRecordUndo(`${plugin}|${formKey}`, load);

  const edit = useCallback(async (action: (b: Backend) => Promise<unknown>, structural = false) => {
    const b = getBackend();
    if (!b) { setError('No backend bridge.'); return false; }
    let ok = true;
    try {
      await action(b);
      setError('');
      if (structural) undo.dropRecord(formKey);
    } catch (e) {
      setError(friendlyError(errorText(e)).text);
      ok = false;
    }
    await load();
    return ok;
  }, [load, undo, formKey]);

  const setField = useCallback((path: string, value: string, label?: string) => edit(async b => {
    const before = await readFieldValue(plugin, formKey, path).catch(() => null);
    await b.SetField(plugin, formKey, path, value);
    await undo.record({ plugin, formKey, field: path, label: label ?? path, before, after: value });
  }), [edit, plugin, formKey, undo]);

  const insertLink = useCallback((listPath: string, index: number, target: string) =>
    edit(b => b.InsertFormLinkListElement(plugin, formKey, listPath, index, target), true), [edit, plugin, formKey]);
  const removeLink = useCallback((listPath: string, index: number) =>
    edit(b => b.RemoveFormLinkListElement(plugin, formKey, listPath, index), true), [edit, plugin, formKey]);

  return { snap, error, setError, reload: load, edit, setField, insertLink, removeLink, undo, plugin, formKey };
}

export type RecordEditor = ReturnType<typeof useRecordEditor>;

export function useEditablePlugins() {
  const [plugins, setPlugins] = useState<string[]>([]);
  const [plugin, setPlugin] = useState('');
  useEffect(() => {
    const b = getBackend();
    if (!b) return;
    void Promise.resolve().then(() => b.GetEditablePlugins()).then(raw => {
      const names = (JSON.parse(raw) as unknown[]).filter((n): n is string => typeof n === 'string');
      setPlugins(names);
      setPlugin(current => current || names[0] || '');
    }).catch(() => undefined);
  }, []);
  return { plugins, plugin, setPlugin };
}

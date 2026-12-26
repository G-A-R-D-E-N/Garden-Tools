import { useCallback, useEffect, useRef, useState } from 'react';
import type { ConflictMatrix } from '../../core/backend';
import { errorText } from '../../core/errors';
import { useUndoStack } from '../../Editors/useUndoStack';
import { subscribePluginChanged } from '../plugin/pluginChangedBus';
import { isModelPathField, refreshBoundsAfterModelEdit } from './objectBounds';
import { back } from './recordActions';

export interface FieldEdit {
  plugin: string;
  formKey: string;
  field: string;
  label: string;
  before: string;
  after: string;
}

export interface UndoMessage { text: string; seq: number }

type Refresh = (formKey: string, plugin: string) => Promise<void>;

export async function readFieldValue(plugin: string, formKey: string, field: string): Promise<string | null> {
  const b = back();
  if (!b) throw new Error('Backend bridge unavailable');
  const raw = await b.GetConflictMatrix(formKey);
  const matrix: ConflictMatrix | null = raw ? JSON.parse(raw) : null;
  if (!matrix?.Plugins?.length) return null;
  const col = matrix.Plugins.indexOf(plugin);
  const row = matrix.Rows.find(r => r.Field === field);
  return col < 0 || !row ? null : row.Values[col] ?? '';
}

export function useRecordUndo(sessionKey: string, refresh: Refresh) {
  const stack = useUndoStack();
  const { push, reset, drop } = stack;
  const [message, setMessage] = useState<UndoMessage | null>(null);
  const seq = useRef(0);
  const refreshRef = useRef(refresh);
  useEffect(() => { refreshRef.current = refresh; });
  const say = useCallback((text: string) => setMessage({ text, seq: ++seq.current }), []);

  useEffect(() => { reset(); }, [sessionKey, reset]);
  useEffect(() => subscribePluginChanged(event =>
    drop(entry => !event.Plugin || entry.scope?.plugin === event.Plugin)), [drop]);

  const step = useCallback(async (edit: FieldEdit, state: { current: string; canonical: string }, verb: 'Undo' | 'Redo') => {
    const target = verb === 'Undo' ? edit.before : edit.after;
    const expected = verb === 'Undo' ? edit.before : state.canonical;
    const { plugin, formKey, field, label } = edit;
    const b = back();
    let now: string | null;
    try {
      if (!b) throw new Error('Backend bridge unavailable');
      now = await readFieldValue(plugin, formKey, field);
    } catch (e) {
      say(`${verb} failed: ${errorText(e)}`);
      throw e;
    }
    if (now === null) { say(`${verb} skipped: ${label} no longer exists in ${plugin}.`); return false; }
    if (now !== state.current) {
      say(`${verb} refused: ${label} in ${plugin} changed since your edit (now "${now}", expected "${state.current}").`);
      return false;
    }
    try {
      await b!.SetField(plugin, formKey, field, target);
    } catch (e) {
      say(`${verb} failed, entry dropped: ${errorText(e)}`);
      return false;
    }
    let boundsNote = '';
    if (isModelPathField(field) && target.trim()) {
      const bounds = await refreshBoundsAfterModelEdit(plugin, formKey).catch(e => `Object bounds were not updated: ${errorText(e)}`);
      if (bounds) boundsNote = ` ${bounds}`;
    }
    const landed = await readFieldValue(plugin, formKey, field).catch(() => null);
    await refreshRef.current(edit.formKey, edit.plugin).catch(() => {});
    if (landed === null) { say(`${verb}: ${label} was written but could not be read back, entry dropped.${boundsNote}`); return false; }
    state.current = landed;
    say((landed !== expected ? `${verb}: ${label} was written but reads back as "${landed}", not "${expected}".` : `${verb}: ${label}`) + boundsNote);
  }, [say]);

  const record = useCallback(async (edit: Omit<FieldEdit, 'before'> & { before: string | null }) => {
    const canonical = await readFieldValue(edit.plugin, edit.formKey, edit.field).catch(() => null);
    const { before } = edit;
    if (before === null || canonical === null) {
      say(`Undo unavailable for ${edit.label}: its value could not be read from ${edit.plugin}.`);
      return;
    }
    if (canonical === before) return;
    const full = { ...edit, before };
    const state = { current: canonical, canonical };
    push({
      label: edit.label,
      scope: { plugin: edit.plugin, formKey: edit.formKey },
      undo: () => step(full, state, 'Undo'),
      redo: () => step(full, state, 'Redo'),
    });
  }, [push, step, say]);

  const dropRecord = useCallback((formKey: string) => drop(entry => entry.scope?.formKey === formKey), [drop]);

  return {
    record, dropRecord, message,
    undo: stack.undo, redo: stack.redo, canUndo: stack.canUndo, canRedo: stack.canRedo,
    undoEntry: stack.undoEntry, redoEntry: stack.redoEntry,
  };
}

export type RecordUndo = ReturnType<typeof useRecordUndo>;

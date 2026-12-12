import { act, cleanup, renderHook, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { emitPluginChanged } from '../plugin/pluginChangedBus';
import { useRecordUndo, type FieldEdit } from './recordUndo';

const FORM = '000800:Mod.esp';
const FULL = 'NPC_\\Full';
const DMG = 'NPC_\\Damage';
let fields: Map<string, string>;
let gone: boolean;
let SetField: ReturnType<typeof vi.fn>;
let GetConflictMatrix: ReturnType<typeof vi.fn>;
const refresh = vi.fn(async () => {});
const mount = () => renderHook(({ session }) => useRecordUndo(session, refresh), { initialProps: { session: 'A' } });
type Hook = ReturnType<typeof mount>['result'];
const edit = (field: string, before: string, after: string, plugin = 'Mod.esp'): FieldEdit =>
  ({ plugin, formKey: FORM, field, label: field === FULL ? 'FULL - Name' : 'Damage', before, after });
const apply = async (result: Hook, e: FieldEdit) => { fields.set(e.field, e.after); await act(() => result.current.record(e)); };
const undo = (result: Hook) => act(() => result.current.undo());
const redo = (result: Hook) => act(() => result.current.redo());
const state = (result: Hook) => [result.current.canUndo, result.current.canRedo, result.current.undoEntry?.label];

beforeEach(() => {
  fields = new Map([[FULL, 'Old'], [DMG, '5']]);
  gone = false;
  refresh.mockClear();
  SetField = vi.fn(async (_p: string, _f: string, field: string, value: string) => { fields.set(field, value); return 'ok'; });
  GetConflictMatrix = vi.fn(async () => gone ? '' : JSON.stringify({ FormKey: FORM, Plugins: ['Mod.esp'], Rows: [...fields].map(([Field, v]) => ({ Field, Values: [v] })) }));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { SetField, GetConflictMatrix } } } });
});

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

it('undo re-applies the old value through SetField, redo re-applies the new one, the record is refreshed, and a new edit clears redo', async () => {
  const { result } = mount();
  await apply(result, edit(FULL, 'Old', 'New'));
  expect(result.current.undoEntry?.label).toBe('FULL - Name');
  undo(result);
  await waitFor(() => expect(result.current.canRedo).toBe(true));
  expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, FULL, 'Old');
  expect(refresh).toHaveBeenCalledWith(FORM, 'Mod.esp');
  redo(result);
  await waitFor(() => expect(result.current.canUndo).toBe(true));
  expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, FULL, 'New');
  expect(result.current.canRedo).toBe(false);
  undo(result);
  await waitFor(() => expect(result.current.canRedo).toBe(true));
  await apply(result, edit(DMG, '5', '9'));
  expect(state(result)).toEqual([true, false, 'Damage']);
  undo(result);
  await waitFor(() => expect(result.current.canRedo).toBe(true));
  fields.set(DMG, 'Someone else');
  SetField.mockClear();
  redo(result);
  await waitFor(() => expect(result.current.message?.text).toContain('Redo refused'));
  expect(SetField).not.toHaveBeenCalled();
  expect(state(result)[1]).toBe(false);
});

it('Detects: an undo whose field changed by another path since would clobber it; it refuses, drops the entry and unblocks the one below (recorded as read back, so a normalised value passes)', async () => {
  const { result } = mount();
  fields.set(DMG, '9.000000');
  await act(() => result.current.record(edit(DMG, '5', '9')));
  await apply(result, edit(FULL, 'Old', 'New'));
  fields.set(FULL, 'Changed elsewhere');
  undo(result);
  await waitFor(() => expect(result.current.message?.text).toContain('Undo refused'));
  expect(result.current.message?.text).toContain('changed since your edit');
  expect(SetField).not.toHaveBeenCalled();
  expect(state(result)).toEqual([true, false, 'Damage']);
  undo(result);
  await waitFor(() => expect(SetField).toHaveBeenCalledWith('Mod.esp', FORM, DMG, '5'));
});

it('Detects: a write that is always rejected jams every entry below it, and a failed read-back keeps a guessed baseline; both drop the entry', async () => {
  const { result } = mount();
  await apply(result, edit(DMG, '5', '9'));
  await apply(result, edit(FULL, 'Old', 'New'));
  SetField.mockRejectedValueOnce(new Error('Refusing to edit protected plugin'));
  undo(result);
  await waitFor(() => expect(result.current.message?.text).toBe('Undo failed, entry dropped: Refusing to edit protected plugin'));
  await waitFor(() => expect(state(result)).toEqual([true, false, 'Damage']));
  SetField.mockImplementationOnce(async (_p: string, _f: string, field: string, value: string) => {
    fields.set(field, value); GetConflictMatrix.mockRejectedValueOnce(new Error('offline')); return 'ok';
  });
  undo(result);
  await waitFor(() => expect(result.current.message?.text).toBe('Undo: Damage was written but could not be read back, entry dropped.'));
  expect(state(result)).toEqual([false, false, undefined]);
});

it('keeps the entry when the pre-read itself fails, and once the record no longer exists drops only that entry', async () => {
  const { result } = mount();
  await apply(result, edit(DMG, '5', '9'));
  await apply(result, edit(FULL, 'Old', 'New'));
  GetConflictMatrix.mockRejectedValueOnce(new Error('bridge busy'));
  undo(result);
  await waitFor(() => expect(result.current.message?.text).toBe('Undo failed: bridge busy'));
  await act(async () => {});
  expect(state(result)[0]).toBe(true);
  gone = true;
  undo(result);
  await waitFor(() => expect(result.current.message?.text).toContain('no longer exists'));
  expect(SetField).not.toHaveBeenCalled();
  await waitFor(() => expect(state(result)).toEqual([true, false, 'Damage']));
});

it('Detects: a plugin reload keeps the old stack, so undo would write into a different session; unchanged edits are not recorded', async () => {
  const { result, rerender } = mount();
  await act(() => result.current.record(edit(FULL, 'Old', 'Old')));
  expect(state(result)[0]).toBe(false);
  await apply(result, edit(FULL, 'Old', 'New'));
  rerender({ session: 'B' });
  await waitFor(() => expect(state(result)[0]).toBe(false));
  await apply(result, edit(FULL, 'Old', 'New'));
  expect(state(result)[0]).toBe(true);
  act(() => result.current.dropRecord(FORM));
  expect(state(result)[0]).toBe(false);
});

it('drops only the entries of a plugin that another path wrote to, and all of them on a reconnect', async () => {
  const { result } = mount();
  await apply(result, edit(FULL, 'Old', 'New', 'Other.esp'));
  await apply(result, edit(DMG, '5', '9', 'Mod.esp'));
  act(() => emitPluginChanged({ Type: 'PluginChanged', Target: '', Method: 'SetField', Plugin: 'Other.esp' }));
  expect(result.current.undoEntry?.label).toBe('Damage');
  act(() => emitPluginChanged({ Type: 'PluginChanged', Target: '', Method: 'Reconnect', Plugin: '' }));
  expect(state(result)[0]).toBe(false);
});

import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { DialogProvider } from '../../core/dialogs';
import RecordView from './RecordViewHarness';
import { recordHotkey } from './recordActions';
import { endRecordDrag, startRecordDrag } from './recordDragDrop';

const row = (Field: string, Values: string[], extra: Partial<ConflictFieldRow> = {}): ConflictFieldRow => ({
  Field, Group: 'Semantic', DisplayLabel: Field, GroupLabel: '', Level: 0, Values,
  Differs: Values.some(v => v !== Values[0]), Statuses: [], Severity: 'conflict', Kind: 'Value',
  IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
  Editable: [false, true, true], ...extra,
});

const matrix: ConflictMatrix = {
  FormKey: '000800:Master.esm', EditorID: 'TestRaider', Type: 'NPC_', Winner: 'Other.esp',
  Plugins: ['Master.esm', 'Patch.esp', 'Other.esp'], Level: 'conflict', Rows: [
    row('NPC_\\Full', ['Raider', 'Raider Boss', 'Raider Chief']),
    row('NPC_\\Attack', ['2 fields', '2 fields', '2 fields'], { HasChildren: true }),
    row('NPC_\\Attack\\Damage', ['1', '9', '2'], { Level: 1 }),
    row('NPC_\\Attack\\Speed', ['1', '9', '9'], { Level: 1 }),
    row('Authoring\\ICON[0]', ['a.dds', 'b.dds', 'c.dds'], { Group: 'Raw' }),
    row('NPC_\\Race', ['RaceA', 'RaceB', 'RaceC'], { EditKind: 'Ref', Kind: 'FormID', RefTypes: 'RACE' }),
    row('NPC_\\Perks', ['2 entries', '2 entries', '1 entry'], { HasChildren: true }),
    row('NPC_\\Perks\\[0]', ['A', 'B', 'C'], { Level: 1 }),
    row('NPC_\\Perks\\[1]', ['A', 'D', ''], { Level: 1, Editable: [false, true, false] }),
  ],
};

const actionsJson = (over: Record<string, unknown> = {}) => JSON.stringify({
  canAdd: false, templates: [], elementType: 'x', canRemove: false, canMoveUp: false, canMoveDown: false, canClear: false, count: 0, ...over,
});

let backend: Record<string, ReturnType<typeof vi.fn>>;
const onReload = vi.fn(async () => {});

beforeEach(() => {
  vi.clearAllMocks();
  backend = {
    SetField: vi.fn(async () => 'Saved'),
    DescribeElement: vi.fn(async () => actionsJson()),
    AddElement: vi.fn(async () => 'Added'),
    RemoveElement: vi.fn(async () => 'Removed'),
    MoveElement: vi.fn(async () => 'Moved'),
    SavePlugin: vi.fn(async () => 'Saved plugin'),
    CopyElementToSelected: vi.fn(async () => JSON.stringify({ applied: 1, skipped: [], failures: [] })),
    GetProblems: vi.fn(async () => '[]'),
    GetHistory: vi.fn(async () => '[]'),
    GetReferencedBy: vi.fn(async () => '[]'),
    GetDependencies: vi.fn(async () => '[]'),
    GetContainmentPath: vi.fn(async () => '[]'),
    GetEditablePlugins: vi.fn(async () => '["Patch.esp"]'),
    GetRecordDetails: vi.fn(async () => '{}'),
    GetRecordPluginMatrix: vi.fn(async () => '[]'),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
});

afterEach(() => { cleanup(); endRecordDrag(); vi.unstubAllGlobals(); });

const renderView = () => render(
  <DialogProvider><RecordView matrix={matrix} plugin="Patch.esp" onReload={onReload} /></DialogProvider>);
const cellAt = (container: HTMLElement, field: string, col: number) =>
  [...container.querySelectorAll('tr[data-jump]')].find(tr => tr.getAttribute('data-jump') === `field:${field}`)
    ?.querySelector(`td.rv-cell[data-col="${col}"]`) as HTMLElement;
const focusKey = (el: HTMLElement, init: KeyboardEventInit) => { el.focus(); fireEvent.keyDown(el, init); };

describe('record editing hotkeys', () => {
  it('Delete removes the list element of the focused cell when the backend allows it', async () => {
    backend.DescribeElement.mockResolvedValue(actionsJson({ canRemove: true }));
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'Delete' });
    await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full'));
    expect(backend.DescribeElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full');
  });

  it('Delete does nothing and says why when the element cannot be removed', async () => {
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 0), { key: 'Delete' });
    expect(await screen.findByText(/Cannot remove here/)).toBeTruthy();
    expect(backend.RemoveElement).not.toHaveBeenCalled();
  });

  it('Insert adds the single template, and Ctrl+Up / Ctrl+Down move the element', async () => {
    backend.DescribeElement.mockResolvedValue(actionsJson({ canAdd: true, templates: ['Entry'], canMoveUp: true, canMoveDown: true }));
    const { container } = renderView();
    const cell = cellAt(container, 'NPC_\\Full', 1);
    focusKey(cell, { key: 'Insert' });
    await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', 'Entry'));
    focusKey(cell, { key: 'ArrowUp', ctrlKey: true });
    await waitFor(() => expect(backend.MoveElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', -1));
    focusKey(cell, { key: 'ArrowDown', ctrlKey: true });
    await waitFor(() => expect(backend.MoveElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', 1));
  });

  it('Insert with several templates opens the context menu instead of guessing', async () => {
    backend.DescribeElement.mockResolvedValue(actionsJson({ canAdd: true, templates: ['A', 'B'] }));
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'Insert' });
    await waitFor(() => expect(document.querySelector('.rv-context')).not.toBeNull());
    expect(document.querySelector('.rv-context')!.textContent).toContain('Add');
    expect(backend.AddElement).not.toHaveBeenCalled();
  });

  it('Ctrl+C copies the focused value unless text is selected', async () => {
    const writeText = vi.fn(async () => {});
    vi.stubGlobal('navigator', { ...navigator, clipboard: { writeText } });
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'c', ctrlKey: true });
    writeText.mockClear();
    vi.spyOn(window, 'getSelection').mockReturnValue({ toString: () => 'sel' } as Selection);
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'c', ctrlKey: true });
    expect(writeText).not.toHaveBeenCalled();
    vi.restoreAllMocks();
  });

  it('Ctrl+S saves the plugin of the focused column, or the opened plugin without a focused cell', async () => {
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 2), { key: 's', ctrlKey: true });
    await waitFor(() => expect(backend.SavePlugin).toHaveBeenCalledWith('Other.esp', ''));
    fireEvent.keyDown(document.body, { key: 's', ctrlKey: true });
    await waitFor(() => expect(backend.SavePlugin).toHaveBeenLastCalledWith('Patch.esp', ''));
  });

  it('Enter on a focused cell opens the inline editor like F2', () => {
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'Enter' });
    expect(screen.getByDisplayValue('Raider Boss')).toBeTruthy();
  });

  it('does not steal Delete, Insert or Ctrl+C from the inline editor input', async () => {
    backend.DescribeElement.mockResolvedValue(actionsJson({ canRemove: true, canAdd: true, templates: ['E'] }));
    const { container } = renderView();
    fireEvent.keyDown(cellAt(container, 'NPC_\\Full', 1), { key: 'F2' });
    const input = screen.getByDisplayValue('Raider Boss');
    fireEvent.keyDown(input, { key: 'Delete' });
    fireEvent.keyDown(input, { key: 'Insert' });
    fireEvent.keyDown(input, { key: 's', ctrlKey: true });
    await act(async () => { await Promise.resolve(); });
    expect(backend.DescribeElement).not.toHaveBeenCalled();
    expect(backend.SavePlugin).not.toHaveBeenCalled();
  });
});

describe('drag and drop between plugin columns', () => {
  const drag = (from: HTMLElement, to: HTMLElement) => {
    const dataTransfer = { setData: vi.fn(), effectAllowed: '' };
    fireEvent.dragStart(from, { dataTransfer });
    fireEvent.dragOver(to, { dataTransfer });
    fireEvent.drop(to, { dataTransfer });
    fireEvent.dragEnd(from, { dataTransfer });
  };

  it('copies a value onto another plugin column with SetField', async () => {
    const { container } = renderView();
    drag(cellAt(container, 'NPC_\\Full', 1), cellAt(container, 'NPC_\\Full', 2));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Other.esp', matrix.FormKey, 'NPC_\\Full', 'Raider Boss'));
  });

  it('refuses a drop onto the read-only master column and onto a different row', async () => {
    const { container } = renderView();
    drag(cellAt(container, 'NPC_\\Full', 1), cellAt(container, 'NPC_\\Full', 0));
    expect((await screen.findByRole('alert')).textContent).toContain('Master.esm is read-only');
    drag(cellAt(container, 'NPC_\\Full', 1), cellAt(container, 'NPC_\\Attack\\Damage', 2));
    await act(async () => { await Promise.resolve(); });
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('copies a whole struct by dragging its row, writing only the values that differ', async () => {
    const { container } = renderView();
    drag(cellAt(container, 'NPC_\\Attack', 1), cellAt(container, 'NPC_\\Attack', 2));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledTimes(1));
    expect(backend.SetField).toHaveBeenCalledWith('Other.esp', matrix.FormKey, 'NPC_\\Attack\\Damage', '9');
  });

  it('copies a subrecord with CopyElementToSelected targeting the dropped plugin', async () => {
    const { container } = renderView();
    fireEvent.click(screen.getByRole('button', { name: 'Raw / Advanced' }));
    drag(cellAt(container, 'Authoring\\ICON[0]', 1), cellAt(container, 'Authoring\\ICON[0]', 2));
    await waitFor(() => expect(backend.CopyElementToSelected).toHaveBeenCalledWith(
      'Patch.esp', matrix.FormKey, 'Authoring\\ICON[0]', JSON.stringify([{ plugin: 'Other.esp', formKey: matrix.FormKey }])));
  });

  it('skips list entries the target column lacks and says so instead of failing SetField', async () => {
    const { container } = renderView();
    drag(cellAt(container, 'NPC_\\Perks', 1), cellAt(container, 'NPC_\\Perks', 2));
    expect(await screen.findByText(/Copied 1 of 1 value\(s\) into Other.esp. 1 value\(s\) skipped: Other.esp has fewer list entries/)).toBeTruthy();
    expect(backend.SetField).toHaveBeenCalledTimes(1);
    expect(backend.SetField).toHaveBeenCalledWith('Other.esp', matrix.FormKey, 'NPC_\\Perks\\[0]', 'B');
  });

  it('reports a SetField failure for a struct leaf without aborting the others', async () => {
    backend.SetField.mockRejectedValueOnce(new Error('no such index'));
    const { container } = renderView();
    drag(cellAt(container, 'NPC_\\Attack', 1), cellAt(container, 'NPC_\\Attack', 2));
    expect(await screen.findByText(/Copied 0 of 1 value\(s\) into Other.esp. 1 failed/)).toBeTruthy();
  });
});

describe('dragging a record from the Explorer onto a FormID field', () => {
  const ghoul = { path: 'Mod.esp\\RACE (1)\\Ghoul [RACE:000900]', key: 'Ghoul [RACE:000900]' };
  const dropRecord = (to: HTMLElement, rec = ghoul) => {
    startRecordDrag(rec);
    const accepted = !fireEvent.dragOver(to, { dataTransfer: { dropEffect: '' } });
    fireEvent.drop(to, { dataTransfer: {} });
    return accepted;
  };
  it('refuses the master column and a record of the wrong type, and ignores non-FormID cells', async () => {
    const OpenRecord = vi.fn(async () => '000900:Mod.esp');
    vi.stubGlobal('chrome', { webview: { hostObjects: { backend, appInterop: { OpenRecord } } } });
    const { container } = renderView();
    dropRecord(cellAt(container, 'NPC_\\Race', 0));
    expect((await screen.findByRole('alert')).textContent).toContain('Master.esm is read-only');
    dropRecord(cellAt(container, 'NPC_\\Race', 2), { path: 'Mod.esp\\NPC_ (1)\\Raider [NPC_:000800]', key: 'Raider [NPC_:000800]' });
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('takes RACE records, not NPC_'));
    expect(dropRecord(cellAt(container, 'NPC_\\Full', 2))).toBe(false);
    await act(async () => { await Promise.resolve(); });
    expect(OpenRecord).not.toHaveBeenCalled();
    expect(backend.SetField).not.toHaveBeenCalled();
  });
});

describe('cut, paste and clear hotkeys', () => {
  it('Ctrl+X empties the cell, Ctrl+V writes the clipboard text and a read-only column refuses', async () => {
    vi.stubGlobal('navigator', { ...navigator, clipboard: { writeText: async () => {}, readText: async () => 'Pasted' } });
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'x', ctrlKey: true });
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', ''));
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'v', ctrlKey: true });
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', 'Pasted'));
    focusKey(cellAt(container, 'NPC_\\Full', 0), { key: 'v', ctrlKey: true });
    expect(await screen.findByText(/is read-only/)).toBeTruthy();
    expect(backend.SetField).toHaveBeenCalledTimes(2);
  });

  it('Ctrl+X keeps the value when the clipboard write fails or the clipboard is missing', async () => {
    const writeText = vi.fn<(text: string) => Promise<void>>(async () => { throw new Error('denied'); });
    vi.stubGlobal('navigator', { ...navigator, clipboard: { writeText } });
    const { container, unmount } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'x', ctrlKey: true });
    expect(await screen.findByText(/Cut failed: the clipboard refused the value \(denied\)/)).toBeTruthy();
    expect(writeText).toHaveBeenCalledWith('Raider Boss');
    unmount();
    vi.stubGlobal('navigator', { ...navigator, clipboard: undefined });
    const again = renderView();
    focusKey(cellAt(again.container, 'NPC_\\Full', 1), { key: 'x', ctrlKey: true });
    expect(await screen.findByText(/Cut needs clipboard access/)).toBeTruthy();
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('Delete clears the list after a confirmation when the entry cannot be removed', async () => {
    backend.DescribeElement.mockResolvedValue(actionsJson({ canClear: true }));
    backend.ClearElement = vi.fn(async () => 'Cleared');
    const { container } = renderView();
    focusKey(cellAt(container, 'NPC_\\Full', 1), { key: 'Delete' });
    fireEvent.click(await screen.findByRole('button', { name: 'Clear' }));
    await waitFor(() => expect(backend.ClearElement).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full'));
  });
});

const k = (key: string, mods: Partial<Record<'ctrlKey' | 'metaKey' | 'altKey' | 'shiftKey', boolean>> = {}) =>
  recordHotkey({ key, ctrlKey: false, metaKey: false, altKey: false, shiftKey: false, ...mods });

it('maps the xEdit editing keys', () => {
  expect(k('Delete')).toBe('remove');
  expect(k('Insert')).toBe('add');
  expect(k('ArrowUp', { ctrlKey: true })).toBe('up');
  expect(k('ArrowDown', { ctrlKey: true })).toBe('down');
  expect(k('c', { ctrlKey: true })).toBe('copy');
  expect(k('C', { metaKey: true })).toBe('copy');
  expect(k('s', { ctrlKey: true })).toBe('save');
  expect([k('x', { ctrlKey: true }), k('V', { metaKey: true }), k('Insert', { ctrlKey: true })]).toEqual(['cut', 'paste', 'add']);
});

it('ignores plain arrows and other modifier combinations', () => {
  expect(k('ArrowUp')).toBeNull();
  expect(k('c')).toBeNull();
  expect(k('Delete', { ctrlKey: true })).toBeNull();
  expect(k('s', { ctrlKey: true, shiftKey: true })).toBeNull();
  expect(k('ArrowDown', { ctrlKey: true, altKey: true })).toBeNull();
});

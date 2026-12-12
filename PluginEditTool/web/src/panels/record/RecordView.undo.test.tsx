import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { DialogProvider } from '../../core/dialogs';
import RecordsWorkspace, { type RecordsWorkspaceProps } from '../../Shell/RecordsWorkspace';
import { WorkbenchActiveContext } from '../../Shell/workbenchContext';
import RecordViewHarness from './RecordViewHarness';
import { startRecordDrag } from './recordDragDrop';

const FORM = '000800:Mod.esp';
const FIELD = 'NPC_\\Full';
let current: string;
let SetField: ReturnType<typeof vi.fn>;
const row = (over: Partial<ConflictFieldRow>) => ({
  Field: FIELD, Group: 'Semantic', DisplayLabel: 'FULL - Name', GroupLabel: '', Level: 0, Values: ['Old'],
  Differs: false, Statuses: [], Severity: 'none', Kind: 'Value', IsSummary: false, HasChildren: false,
  EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null, Editable: [true], ...over,
} as ConflictFieldRow);
const matrix: ConflictMatrix = {
  FormKey: FORM, EditorID: 'TestRaider', Type: 'NPC_', Winner: 'Mod.esp', Plugins: ['Mod.esp'], Level: 'onlyone',
  Rows: [row({}), row({ Field: 'NPC_\\Race', DisplayLabel: 'RACE - Race', EditKind: 'Ref', RefType: 'RACE', RefTypes: 'RACE', Values: ['Human'] })],
};

beforeEach(() => {
  current = 'Old';
  SetField = vi.fn(async (_p: string, _f: string, _field: string, value: string) => { current = value; return 'Saved'; });
  const empty = vi.fn(async () => '[]');
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: {
    SetField,
    GetConflictMatrix: vi.fn(async () => JSON.stringify({ ...matrix, Rows: [{ ...matrix.Rows[0], Values: [current] }] })),
    GetProblems: empty, GetHistory: empty, GetReferencedBy: empty, GetDependencies: empty, GetContainmentPath: empty,
    GetEditablePlugins: empty, SearchRecords: empty,
    DescribeElement: vi.fn(async () => JSON.stringify({ canAdd: false, templates: [], elementType: '', canRemove: false, canMoveUp: true, canMoveDown: false, canClear: false, count: 1 })),
    MoveElement: vi.fn(async () => 'Moved'),
  } } } });
});

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

const tree = (active = true) => (
  <WorkbenchActiveContext.Provider value={active}>
    <DialogProvider><RecordViewHarness matrix={matrix} plugin="Mod.esp" onReload={async () => {}} /></DialogProvider>
  </WorkbenchActiveContext.Provider>
);
const open = { title: 'TestRaider', plugin: 'Mod.esp', matrix };
const workspace = (over: Partial<RecordsWorkspaceProps> = {}) => (
  <DialogProvider><RecordsWorkspace {...{ treeMode: 'files', plugins: [], favourites: [], recSel: {}, recPicked: [], conflictSel: {},
    mcpFeed: [], recordTab: 'grid', openRecords: [open], activeKey: FORM, openRecord: open, onReloadMatrix: async () => {}, ...over,
  } as unknown as RecordsWorkspaceProps} /></DialogProvider>
);
const btn = (name: string) => screen.getByRole('button', { name }) as HTMLButtonElement;
const ctrl = (key: string, extra: object = {}) => ({ key, ctrlKey: true, ...extra });
const settle = () => new Promise(r => setTimeout(r, 20));

async function editName() {
  fireEvent.doubleClick(screen.getByText('Old'));
  const input = screen.getByDisplayValue('Old');
  fireEvent.change(input, { target: { value: 'New' } });
  fireEvent.keyDown(input, { key: 'Enter' });
  await waitFor(() => expect(SetField).toHaveBeenCalledWith('Mod.esp', FORM, FIELD, 'New'));
  await waitFor(() => expect(btn('Undo').disabled).toBe(false));
}

it('Ctrl+Z outside any input undoes the edit through SetField, Ctrl+Y / Ctrl+Shift+Z redo it', async () => {
  render(tree());
  expect([btn('Undo').disabled, btn('Redo').disabled]).toEqual([true, true]);
  await editName();
  expect(btn('Undo').getAttribute('title')).toBe('Undo: FULL - Name');
  fireEvent.keyDown(document.body, ctrl('z'));
  await waitFor(() => expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, FIELD, 'Old'));
  await waitFor(() => expect(btn('Redo').disabled).toBe(false));
  expect(btn('Redo').getAttribute('title')).toBe('Redo: FULL - Name');
  fireEvent.keyDown(document.body, ctrl('y'));
  await waitFor(() => expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, FIELD, 'New'));
  await waitFor(() => expect(btn('Undo').disabled).toBe(false));
  fireEvent.keyDown(document.body, ctrl('z'));
  await waitFor(() => expect(SetField).toHaveBeenCalledTimes(3));
  await waitFor(() => expect(btn('Redo').disabled).toBe(false));
  fireEvent.keyDown(document.body, ctrl('z', { shiftKey: true }));
  await waitFor(() => expect(SetField).toHaveBeenCalledTimes(4));
});

it('Detects: Ctrl+Z inside a text input, or while the record pane is hidden, rewrites the record; a stale Undo click is refused in the status bar', async () => {
  const view = render(tree());
  await editName();
  SetField.mockClear();
  fireEvent.keyDown(screen.getByLabelText('Filter fields'), ctrl('z'));
  fireEvent.keyDown(screen.getByPlaceholderText('any value…'), ctrl('y'));
  view.rerender(tree(false));
  fireEvent.keyDown(document.body, ctrl('z'));
  await settle();
  expect(SetField).not.toHaveBeenCalled();
  view.rerender(tree());
  current = 'Changed elsewhere';
  fireEvent.click(btn('Undo'));
  await screen.findByText(/Undo refused: FULL - Name/);
  expect(SetField).not.toHaveBeenCalled();
  expect(btn('Undo').disabled).toBe(true);
});

it('Detects: a record reload (RecordView remount) would lose the undo stack if it lived in the view; an environment reload clears it', async () => {
  const view = render(workspace());
  await editName();
  view.rerender(workspace({ recordLoading: true }));
  view.rerender(workspace());
  expect(btn('Undo').disabled).toBe(false);
  fireEvent.keyDown(document.body, ctrl('z'));
  await waitFor(() => expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, FIELD, 'Old'));
  view.rerender(workspace({ undoSession: 'reloaded' }));
  await waitFor(() => expect(btn('Undo').disabled).toBe(true));
});

it('Detects: Ctrl+Z under a dialog, the reference picker or the context menu writes nothing, and moving a list element drops the record undo entries, so Undo cannot replay a stale value', async () => {
  render(tree());
  await editName();
  SetField.mockClear();
  const dialog = document.body.appendChild(document.createElement('div'));
  dialog.setAttribute('role', 'dialog');
  fireEvent.keyDown(document.body, ctrl('z'));
  dialog.remove();
  fireEvent.doubleClick(screen.getByText('Human'));
  await screen.findByText('No matches.');
  fireEvent.keyDown(document.body, ctrl('z'));
  await settle();
  expect(btn('Undo').disabled).toBe(false);
  fireEvent.keyDown(document.body, { key: 'Escape' });
  fireEvent.contextMenu(screen.getByText('Old'));
  const moveUp = await screen.findByRole('button', { name: /^Move up/ });
  fireEvent.keyDown(document.body, ctrl('z'));
  fireEvent.click(moveUp);
  await waitFor(() => expect(btn('Undo').disabled).toBe(true));
  await settle();
  expect(SetField).not.toHaveBeenCalled();
});

it('Detects: a record dropped from the Explorer onto a FormID field goes through the undoable single-value write', async () => {
  let race = 'Human';
  SetField.mockImplementation(async (_p: string, _f: string, _field: string, value: string) => { race = value; return 'Saved'; });
  const hosts = (window as unknown as { chrome: { webview: { hostObjects: Record<string, Record<string, unknown>> } } }).chrome.webview.hostObjects;
  hosts.backend.GetConflictMatrix = vi.fn(async () => JSON.stringify({ ...matrix, Rows: [{ ...matrix.Rows[0], Values: [current] }, { ...matrix.Rows[1], Values: [race] }] }));
  const OpenRecord = vi.fn<(path: string) => Promise<string>>(async () => '000900:Mod.esp');
  hosts.appInterop = { OpenRecord };
  render(tree());
  const cell = screen.getByText('Human').closest('td') as HTMLElement;
  startRecordDrag({ path: 'Mod.esp\\RACE (1)\\Ghoul [RACE:000900]', key: 'Ghoul [RACE:000900]' });
  fireEvent.dragOver(cell, { dataTransfer: { dropEffect: '' } });
  fireEvent.drop(cell, { dataTransfer: {} });
  await waitFor(() => expect(SetField).toHaveBeenCalledWith('Mod.esp', FORM, 'NPC_\\Race', '000900:Mod.esp'));
  expect(OpenRecord).toHaveBeenCalledWith('Mod.esp\\RACE (1)\\Ghoul [RACE:000900]');
  await waitFor(() => expect(btn('Undo').disabled).toBe(false));
  expect(btn('Undo').getAttribute('title')).toBe('Undo: RACE - Race');
  fireEvent.click(btn('Undo'));
  await waitFor(() => expect(SetField).toHaveBeenLastCalledWith('Mod.esp', FORM, 'NPC_\\Race', 'Human'));
});

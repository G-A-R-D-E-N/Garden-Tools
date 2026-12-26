import { describe, expect, it, vi } from 'vitest';
import type { CellListItem } from '../../../core/backend';
import type { DialogApi } from '../../../core/useDialogs';
import { cellOwner, createCellListActions, editorIdProblem } from './cellListActions';

const LOADED = [{ Name: 'Fallout4.esm', Kind: 'master', LoadOrder: 0, Editable: false }, { Name: 'Mine.esp', Kind: 'plugin', LoadOrder: 1, Editable: true }];

function interior(): CellListItem {
  return {
    formKey: '0000A001:Fallout4.esm', editorId: 'Vault111', name: '', plugin: 'Fallout4.esm', interior: true,
    worldspaceFormKey: null, worldspaceEditorId: '', worldspaceName: '', gridX: null, gridY: null,
  };
}

function own(): CellListItem {
  return { ...interior(), formKey: '000802:Mine.esp', editorId: 'MyRoom', plugin: 'Mine.esp' };
}

function setup(answers: { editorId: string | null; target: string | null; confirmed?: boolean }) {
  const backend = {
    GetActivePlugins: vi.fn(async () => JSON.stringify(LOADED)),
    CreatePlugin: vi.fn(async () => 'created'),
    OpenPlugin: vi.fn(async () => JSON.stringify({ sessionId: 7 })),
    SavePlugin: vi.fn(async () => 'Saved'),
    CreateInteriorCell: vi.fn(async () => JSON.stringify({ ok: true, plugin: 'Mine.esp', formKey: '000800:Mine.esp' })),
    DuplicateInteriorCell: vi.fn(async () => JSON.stringify({ ok: true, plugin: 'Mine.esp', formKey: '000801:Mine.esp', references: 3, navmeshesSkipped: 1 })),
    CreateWorldspace: vi.fn(async () => JSON.stringify({ ok: true, plugin: 'Mine.esp', worldspace: '000803:Mine.esp', persistentCell: '000804:Mine.esp' })),
    DeleteCell: vi.fn(async () => JSON.stringify({ ok: true, plugin: 'Mine.esp', formKey: '000802:Mine.esp', references: 1, navmeshes: 2 })),
  };
  const cell = { SetCellProperties: vi.fn(async () => '{}') };
  const prompt = vi.fn<DialogApi['prompt']>(async () => answers.editorId);
  const pickPlugin = vi.fn<DialogApi['pickPlugin']>(async () => (answers.target === null ? null : { target: answers.target, extra: '' }));
  const report = vi.fn<(line: string, logLine: string) => void>();
  const confirm = vi.fn<DialogApi['confirm']>(async () => answers.confirmed ?? true);
  const onChanged = vi.fn();
  const onDeleted = vi.fn();
  const onWorldspaceCreated = vi.fn();
  const actions = createCellListActions({
    backend, cell, dialogs: { prompt, pickPlugin, confirm }, defaultTarget: 'Mine.esp', report, onChanged, onDeleted, onWorldspaceCreated,
  });
  return { actions, backend, cell, prompt, pickPlugin, confirm, report, onChanged, onDeleted, onWorldspaceCreated };
}

describe('cell list actions', () => {
  it('creates an interior cell in the picked plugin, saves it and opens it', async () => {
    const s = setup({ editorId: ' MyRoom ', target: 'Mine.esp' });
    await s.actions.newInteriorCell();
    expect(s.backend.CreateInteriorCell).toHaveBeenCalledExactlyOnceWith('Mine.esp', 'MyRoom', 7);
    expect(s.backend.SavePlugin).toHaveBeenCalledExactlyOnceWith('Mine.esp', '');
    expect(s.onChanged).toHaveBeenCalledExactlyOnceWith('000800:Mine.esp', 'Mine.esp');
    expect(s.report.mock.calls[0][0]).toContain('Created interior cell MyRoom');
  });

  it('duplicates an interior cell and reports the reference count and skipped navmeshes', async () => {
    const s = setup({ editorId: 'Vault111Copy', target: 'Mine.esp' });
    await s.actions.duplicateCell(interior());
    expect(s.prompt.mock.calls[0][0].defaultValue).toBe('Vault111Copy');
    expect(s.backend.DuplicateInteriorCell).toHaveBeenCalledExactlyOnceWith('Mine.esp', '0000A001:Fallout4.esm', 'Vault111Copy', 7);
    expect(s.report.mock.calls[0][0]).toMatch(/with 3 references; 1 navmesh not copied/);
    expect(s.onChanged).toHaveBeenCalledExactlyOnceWith('000801:Mine.esp', 'Mine.esp');
  });

  it('renames through the cell properties edit in the picked plugin', async () => {
    const s = setup({ editorId: 'Vault111Renamed', target: 'Mine.esp' });
    await s.actions.renameCell(interior());
    expect(s.cell.SetCellProperties).toHaveBeenCalledExactlyOnceWith('0000A001:Fallout4.esm', 'Mine.esp', { EditorId: 'Vault111Renamed' }, 7);
    expect(s.onChanged).toHaveBeenCalledExactlyOnceWith('0000A001:Fallout4.esm', 'Mine.esp');
  });

  it('offers rename on the Rust host', () => {
    vi.stubGlobal('__FO4IDE_HTTP_BRIDGE__', true);
    expect(setup({ editorId: 'MyRoom', target: 'Mine.esp' }).actions.canRename).toBe(true);
    vi.unstubAllGlobals();
    expect(setup({ editorId: 'MyRoom', target: 'Mine.esp' }).actions.canRename).toBe(true);
  });

  it('deletes a cell from the plugin that owns it after a confirm and does not reopen it', async () => {
    const s = setup({ editorId: null, target: null });
    await s.actions.deleteCell(own());
    expect(s.confirm.mock.calls[0][0].danger).toBe(true);
    expect(s.backend.DeleteCell).toHaveBeenCalledExactlyOnceWith('Mine.esp', '000802:Mine.esp', 7);
    expect(s.backend.SavePlugin).toHaveBeenCalledExactlyOnceWith('Mine.esp', '');
    expect(s.report.mock.calls[0][0]).toBe('Deleted MyRoom with 1 reference and 2 navmeshes from Mine.esp');
    expect(s.onDeleted).toHaveBeenCalledExactlyOnceWith('000802:Mine.esp', 'Mine.esp');
    expect(s.onChanged).not.toHaveBeenCalled();

    const kept = setup({ editorId: null, target: null, confirmed: false });
    await kept.actions.deleteCell(own());
    expect(kept.backend.DeleteCell).not.toHaveBeenCalled();
    expect(kept.report).not.toHaveBeenCalled();
    expect(cellOwner('000802:Mine.esp')).toBe('Mine.esp');
    expect(cellOwner('000802')).toBe('');
  });

  it('creates a worldspace and hands it to grid mode instead of opening a cell', async () => {
    const s = setup({ editorId: 'NewLands', target: 'Mine.esp' });
    await s.actions.newWorldspace();
    expect(s.backend.CreateWorldspace).toHaveBeenCalledExactlyOnceWith('Mine.esp', 'NewLands', 7);
    expect(s.onWorldspaceCreated).toHaveBeenCalledExactlyOnceWith('000803:Mine.esp', 'NewLands', 'Mine.esp');
    expect(s.onChanged).not.toHaveBeenCalled();
    expect(s.report.mock.calls[0][0]).toBe('Created worldspace NewLands (000803:Mine.esp) in Mine.esp');
  });

  it.each([
    ['CreateWorldspace', 'New worldspace', (s: ReturnType<typeof setup>) => s.actions.newWorldspace()],
    ['DuplicateInteriorCell', 'Duplicate cell', (s: ReturnType<typeof setup>) => s.actions.duplicateCell(interior())],
    ['DeleteCell', 'Delete cell', (s: ReturnType<typeof setup>) => s.actions.deleteCell(own())],
  ] as const)('opens the written plugin before %s and stops when it cannot', async (method, label, act) => {
    const ok = setup({ editorId: 'Room', target: 'Mine.esp' });
    await act(ok);
    expect(ok.backend.OpenPlugin).toHaveBeenCalledExactlyOnceWith('Mine.esp');
    expect(ok.backend.OpenPlugin.mock.invocationCallOrder[0]).toBeLessThan(ok.backend[method].mock.invocationCallOrder[0]);

    const locked = setup({ editorId: 'Room', target: 'Mine.esp' });
    locked.backend.OpenPlugin.mockRejectedValueOnce(new Error('file is locked'));
    await act(locked);
    expect(locked.backend[method]).not.toHaveBeenCalled();
    expect(locked.report.mock.calls[0][0]).toBe(`${label} failed: Could not open edit session for Mine.esp: file is locked`);
  });

  it('does nothing when either question is cancelled', async () => {
    const noName = setup({ editorId: null, target: 'Mine.esp' });
    await noName.actions.newInteriorCell();
    expect(noName.pickPlugin).not.toHaveBeenCalled();
    const noTarget = setup({ editorId: 'Room', target: null });
    await noTarget.actions.duplicateCell(interior());
    expect(noTarget.backend.DuplicateInteriorCell).not.toHaveBeenCalled();
    expect(noName.report).not.toHaveBeenCalled();
    expect(noTarget.report).not.toHaveBeenCalled();
  });

  it('reports a refusal from the backend and a game plugin target without opening anything', async () => {
    const refused = setup({ editorId: 'Room', target: 'Mine.esp' });
    refused.backend.CreateInteriorCell.mockRejectedValueOnce(new Error('CELL editor ID is already used in this plugin'));
    await refused.actions.newInteriorCell();
    expect(refused.report.mock.calls[0][0]).toBe('New interior cell failed: CELL editor ID is already used in this plugin');
    expect(refused.onChanged).not.toHaveBeenCalled();

    const gamePlugin = setup({ editorId: 'Room', target: 'Fallout4.esm' });
    await gamePlugin.actions.renameCell(interior());
    expect(gamePlugin.cell.SetCellProperties).not.toHaveBeenCalled();
    expect(gamePlugin.report.mock.calls[0][0]).toMatch(/Rename cell failed: Fallout4.esm is a game plugin/);
  });

  it('checks editor IDs for blanks and spaces', () => {
    expect(editorIdProblem('')).toBe('Enter an editor ID.');
    expect(editorIdProblem('My Room')).toBe('Editor IDs cannot contain spaces.');
    expect(editorIdProblem('MyRoom01')).toBeNull();
  });
});

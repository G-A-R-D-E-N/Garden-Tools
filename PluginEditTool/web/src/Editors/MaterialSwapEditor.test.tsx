import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import MaterialSwapEditor from './MaterialSwapEditor';
import { draftOf, parseMaterialSwap, rowProblems, swapOf } from './material/materialSwapData';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';

const CREATED = '000C00:Patch.esp';
const SWAP = {
  treeFolder: 'Props',
  substitutions: [
    { original: 'Props\\Box.BGSM', replacement: 'Props\\BoxRust.BGSM', folder: null, colorRemappingIndex: 0.5 },
    { original: 'Props\\Lid.BGSM', replacement: null, folder: null, colorRemappingIndex: null },
  ],
};

function install(extra: Record<string, unknown> = {}) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CREATED })),
    GetConflictMatrix: async () => matrixJson('MSWP', CREATED, 'Patch.esp', 'NewSwap', {}),
    GetMaterialSwap: vi.fn(async () => JSON.stringify(SWAP)),
    SetMaterialSwap: vi.fn(async () => 'ok'),
    ...extra,
  });
}

async function createOne() {
  render(<MaterialSwapEditor onBack={() => undefined} />);
  fireEvent.change(screen.getByLabelText('New material swap editor ID'), { target: { value: 'NewSwap' } });
  await waitFor(() => expect((screen.getByLabelText('Create material swap in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: 'New material swap' }));
  await screen.findByText(/Editing NewSwap/);
  await screen.findByLabelText('Substitution 2 original material');
}

const valueOf = (label: string) => (screen.getByLabelText(label) as HTMLInputElement).value;

afterEach(() => cleanup());

describe('MaterialSwapEditor', () => {
  it('shows each substitution and writes the edited list as one swap', async () => {
    const backend = install();
    await createOne();
    expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'MSWP', { schema: true, editorId: 'NewSwap' });
    expect(backend.GetMaterialSwap).toHaveBeenCalledWith('Patch.esp', CREATED);
    expect(valueOf('Tree folder')).toBe('Props');
    expect(valueOf('Substitution 1 replacement material')).toBe('Props\\BoxRust.BGSM');
    expect(valueOf('Substitution 1 colour remap index')).toBe('0.5');
    expect(valueOf('Substitution 2 replacement material')).toBe('');

    const save = screen.getByRole('button', { name: 'Save substitutions' }) as HTMLButtonElement;
    expect(save.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Substitution 2 replacement material'), { target: { value: 'Props\\LidRust.BGSM' } });
    fireEvent.change(screen.getByLabelText('Substitution 2 colour remap index'), { target: { value: '2' } });
    expect(save.disabled).toBe(false);
    fireEvent.click(save);

    await waitFor(() => expect(backend.SetMaterialSwap).toHaveBeenCalledTimes(1));
    const [plugin, formKey, payload] = backend.SetMaterialSwap.mock.calls[0] as [string, string, string];
    expect([plugin, formKey]).toEqual(['Patch.esp', CREATED]);
    expect(JSON.parse(payload)).toEqual({
      treeFolder: 'Props',
      substitutions: [
        SWAP.substitutions[0],
        { original: 'Props\\Lid.BGSM', replacement: 'Props\\LidRust.BGSM', folder: null, colorRemappingIndex: 2 },
      ],
    });
    await waitFor(() => expect(backend.GetMaterialSwap).toHaveBeenCalledTimes(2));
  });

  it('locks the fields while a save is running so the reload cannot drop new edits', async () => {
    let finish: (value: string) => void = () => undefined;
    const backend = install({ SetMaterialSwap: vi.fn(() => new Promise<string>(resolve => { finish = resolve; })) });
    await createOne();
    fireEvent.change(screen.getByLabelText('Tree folder'), { target: { value: 'Props2' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save substitutions' }));
    await waitFor(() => expect(backend.SetMaterialSwap).toHaveBeenCalledTimes(1));
    expect((screen.getByLabelText('Tree folder') as HTMLInputElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Add substitution' }) as HTMLButtonElement).disabled).toBe(true);
    finish('ok');
    await waitFor(() => expect((screen.getByLabelText('Tree folder') as HTMLInputElement).disabled).toBe(false));
  });

  it('adds and removes substitutions and blocks saving a missing or repeated original', async () => {
    const backend = install();
    await createOne();
    fireEvent.click(screen.getByRole('button', { name: 'Add substitution' }));
    expect(screen.getByText('Substitution 3 needs an original material.')).toBeTruthy();
    const save = screen.getByRole('button', { name: 'Save substitutions' }) as HTMLButtonElement;
    expect(save.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Substitution 3 original material'), { target: { value: 'props/box.bgsm' } });
    expect(screen.getByText('Substitution 3 swaps the same material as substitution 1.')).toBeTruthy();
    expect(save.disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Remove substitution 1' }));
    expect(save.disabled).toBe(false);
    fireEvent.click(save);
    await waitFor(() => expect(backend.SetMaterialSwap).toHaveBeenCalledTimes(1));
    const payload = JSON.parse((backend.SetMaterialSwap.mock.calls[0] as string[])[2]) as { substitutions: { original: string }[] };
    expect(payload.substitutions.map(entry => entry.original)).toEqual(['Props\\Lid.BGSM', 'props/box.bgsm']);
  });

  it('shows the error the backend gives and keeps the edits', async () => {
    install({ SetMaterialSwap: vi.fn(async () => { throw new Error('MaterialSwapLayout: not in the expected layout'); }) });
    await createOne();
    fireEvent.change(screen.getByLabelText('Tree folder'), { target: { value: 'Props\\New' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save substitutions' }));
    expect(await screen.findByRole('alert')).toBeTruthy();
    expect(valueOf('Tree folder')).toBe('Props\\New');
  });
});

describe('materialSwapData', () => {
  it('keeps an empty replacement that was stored and drops a blank one that was not', () => {
    const draft = draftOf(parseMaterialSwap({ treeFolder: null, substitutions: [
      { original: 'a', replacement: '', folder: null, colorRemappingIndex: null },
      { original: 'b', replacement: null, folder: 'f', colorRemappingIndex: 1 },
    ] }));
    expect(swapOf(draft)).toEqual({ treeFolder: null, substitutions: [
      { original: 'a', replacement: '', folder: null, colorRemappingIndex: null },
      { original: 'b', replacement: null, folder: 'f', colorRemappingIndex: 1 },
    ] });
    expect(rowProblems({ treeFolder: '', rows: [{ ...draft.rows[0], remap: 'x' }] })).toEqual(['Substitution 1 has a colour remap index that is not a number.']);
  });
});

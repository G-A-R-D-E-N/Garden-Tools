import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { RecordsHost, SearchHit } from '../../core/backend';
import SelectedRefFlagActions from './SelectedRefFlagActions';

const hit = (formKey: string, plugin: string, type = 'REFR'): SearchHit => ({ FormKey: formKey, EditorID: '', Type: type, Plugin: plugin });

function installHost() {
  const records = {
    GetRecordFlags: vi.fn(async () => ''),
    SetRecordFlagBits: vi.fn(async (_plugin: string, keys: string[]) =>
      JSON.stringify({ changed: keys.length, unchanged: 0, skipped: [], message: 'ok' })),
    SetVwdFromMeshes: vi.fn(async (_plugin: string, _apply: boolean, keys?: string[]) =>
      JSON.stringify({ applied: true, changed: keys?.length ?? 0, candidates: keys?.length ?? 0, formKeys: [], message: 'ok' })),
  } satisfies RecordsHost;
  Object.assign(window, { chrome: { webview: { hostObjects: { records } } } });
  return records;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
});

describe('SelectedRefFlagActions', () => {
  it('renders nothing when no placed reference is selected', () => {
    installHost();
    const { container } = render(<SelectedRefFlagActions picked={[hit('000800:Mod.esp', 'Mod.esp', 'STAT')]} />);
    expect(container.textContent).toBe('');
  });

  it('sets Visible when distant per plugin on the selected placed references only', async () => {
    const records = installHost();
    const onChanged = vi.fn();
    render(<SelectedRefFlagActions
      picked={[hit('000801:Mod.esp', 'Mod.esp'), hit('000802:Other.esp', 'Other.esp'), hit('000803:Mod.esp', 'Mod.esp', 'STAT')]}
      onChanged={onChanged} />);
    fireEvent.click(screen.getByText('Set VWD'));
    await waitFor(() => expect(onChanged).toHaveBeenCalledTimes(1));
    expect(records.SetRecordFlagBits).toHaveBeenCalledWith('Mod.esp', ['000801:Mod.esp'], 15, true);
    expect(records.SetRecordFlagBits).toHaveBeenCalledWith('Other.esp', ['000802:Other.esp'], 15, true);
    expect(onChanged).toHaveBeenCalledWith(['000801:Mod.esp', '000802:Other.esp']);
    await screen.findByText(/changed on 2 reference\(s\); save the plugin/);
  });

  it('clears Visible when distant', async () => {
    const records = installHost();
    render(<SelectedRefFlagActions picked={[hit('000801:Mod.esp', 'Mod.esp')]} />);
    fireEvent.click(screen.getByText('Clear VWD'));
    await waitFor(() => expect(records.SetRecordFlagBits).toHaveBeenCalledWith('Mod.esp', ['000801:Mod.esp'], 15, false));
  });

  it('applies the mesh rule to the selection only', async () => {
    const records = installHost();
    render(<SelectedRefFlagActions picked={[hit('000801:Mod.esp', 'Mod.esp')]} />);
    fireEvent.click(screen.getByText('VWD where base has LOD mesh'));
    await waitFor(() => expect(records.SetVwdFromMeshes).toHaveBeenCalledWith('Mod.esp', true, ['000801:Mod.esp']));
  });

  it('shows the skipped count and reasons from a flag edit', async () => {
    const records = installHost();
    records.SetRecordFlagBits.mockResolvedValue(JSON.stringify({
      changed: 1, unchanged: 0, message: 'ok',
      skipped: [{ formKey: '000802:Mod.esp', reason: 'not in ACHR' }, { formKey: '000803:Mod.esp', reason: 'not in ACHR' }, { formKey: '000804:Mod.esp', reason: 'its cell is missing' }],
    }));
    render(<SelectedRefFlagActions picked={[hit('000801:Mod.esp', 'Mod.esp')]} />);
    fireEvent.click(screen.getByText('Set VWD'));
    await screen.findByText(/Skipped 3: 2 not in ACHR, 1 its cell is missing\./);
  });

  it('shows the skipped buckets of the mesh rule', async () => {
    const records = installHost();
    records.SetVwdFromMeshes.mockResolvedValue(JSON.stringify({
      applied: true, changed: 2, candidates: 2, formKeys: [], message: 'ok',
      alreadyVisibleWhenDistant: 1, baseHasNoDistantMesh: 4, inInteriorCells: 0, baseHasNoVisibleWhenDistantFlag: 0, unresolved: 1,
    }));
    render(<SelectedRefFlagActions picked={[hit('000801:Mod.esp', 'Mod.esp')]} />);
    fireEvent.click(screen.getByText('VWD where base has LOD mesh'));
    await screen.findByText(/Skipped 6: 1 already visible when distant, 4 base has no distant mesh, 1 base not resolved\./);
  });

  it('reports a refused plugin and still updates the others', async () => {
    const records = installHost();
    records.SetRecordFlagBits.mockImplementation(async (plugin: string, keys: string[]) => {
      if (plugin === 'Fallout4.esm') throw new Error('Refusing to modify protected or game-Data plugin: Fallout4.esm');
      return JSON.stringify({ changed: keys.length, unchanged: 0, skipped: [], message: 'ok' });
    });
    const onChanged = vi.fn();
    render(<SelectedRefFlagActions picked={[hit('000801:Mod.esp', 'Mod.esp'), hit('000802:Fallout4.esm', 'Fallout4.esm')]} onChanged={onChanged} />);
    fireEvent.click(screen.getByText('Set VWD'));
    await screen.findByText(/Fallout4\.esm: Refusing to modify protected/);
    expect(onChanged).toHaveBeenCalledWith(['000801:Mod.esp']);
  });
});

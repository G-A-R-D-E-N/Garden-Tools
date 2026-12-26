import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { RecordFlagsResult, RecordsHost } from '../../core/backend';
import RecordFlagsPanel from './RecordFlagsPanel';

const stat: RecordFlagsResult = {
  formKey: '000800:Mod.esp', signature: 'STAT', flags: 0x8000,
  rows: [
    { bit: 5, name: 'Deleted', set: false, editable: false },
    { bit: 12, name: 'Ignored', set: false, editable: true },
    { bit: 15, name: 'Has Distant LOD', set: true, editable: true },
  ],
};

function installHost() {
  let current = stat;
  const records = {
    GetRecordFlags: vi.fn(async (plugin: string) => JSON.stringify(plugin === 'Base.esm' ? stat : current)),
    SetRecordFlagBits: vi.fn(async (_plugin: string, _keys: string[], bit: number, value: boolean) => {
      current = { ...current, rows: current.rows.map(r => (r.bit === bit ? { ...r, set: value } : r)) };
      return JSON.stringify({ changed: 1, unchanged: 0, skipped: [], message: 'Set bit.' });
    }),
    SetVwdFromMeshes: vi.fn(async () => ''),
  } satisfies RecordsHost;
  Object.assign(window, { chrome: { webview: { hostObjects: { records } } } });
  return records;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
});

const props = { formKey: '000800:Mod.esp', plugins: ['Base.esm', 'Mod.esp'], initialPlugin: 'Mod.esp', editablePlugins: ['Mod.esp'] };

describe('RecordFlagsPanel', () => {
  it('lists the named flags and checks the ones that are set', async () => {
    installHost();
    render(<RecordFlagsPanel {...props} />);
    const lod = await screen.findByLabelText('Has Distant LOD');
    expect((lod as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Ignored') as HTMLInputElement).checked).toBe(false);
    expect(screen.getByText('flags 0x00008000')).toBeTruthy();
  });

  it('keeps the Deleted row disabled and sends other toggles to SetRecordFlagBits', async () => {
    const records = installHost();
    const onChanged = vi.fn();
    render(<RecordFlagsPanel {...props} onChanged={onChanged} />);
    await screen.findByLabelText('Ignored');
    expect((screen.getByLabelText('Deleted') as HTMLInputElement).disabled).toBe(true);

    fireEvent.click(screen.getByLabelText('Ignored'));
    await waitFor(() => expect(records.SetRecordFlagBits).toHaveBeenCalledWith('Mod.esp', ['000800:Mod.esp'], 12, true));
    await waitFor(() => expect((screen.getByLabelText('Ignored') as HTMLInputElement).checked).toBe(true));
    expect(onChanged).toHaveBeenCalledTimes(1);
  });

  it('disables every flag for a plugin that cannot be edited', async () => {
    installHost();
    render(<RecordFlagsPanel {...props} />);
    await screen.findByLabelText('Ignored');
    fireEvent.change(screen.getByRole('combobox'), { target: { value: 'Base.esm' } });
    await waitFor(() => expect(screen.getByText('read-only plugin')).toBeTruthy());
    expect((screen.getByLabelText('Ignored') as HTMLInputElement).disabled).toBe(true);
  });

  it('shows the reply message beside the skip reasons', async () => {
    const records = installHost();
    records.SetRecordFlagBits.mockResolvedValue(JSON.stringify({
      changed: 0, unchanged: 0, skipped: [{ formKey: '000800:Mod.esp', reason: 'its cell is missing' }], message: 'Reload failed.',
    }));
    render(<RecordFlagsPanel {...props} />);
    await screen.findByLabelText('Ignored');
    fireEvent.click(screen.getByLabelText('Ignored'));
    await screen.findByText('its cell is missing; Reload failed.');
  });

  it('shows the refusal text when the backend refuses the change', async () => {
    const records = installHost();
    records.SetRecordFlagBits.mockImplementation(async () => { throw new Error('The deleted flag only follows delete and undelete operations'); });
    render(<RecordFlagsPanel {...props} />);
    await screen.findByLabelText('Ignored');
    fireEvent.click(screen.getByLabelText('Ignored'));
    await screen.findByText('The deleted flag only follows delete and undelete operations');
    expect((screen.getByLabelText('Ignored') as HTMLInputElement).checked).toBe(false);
  });
});

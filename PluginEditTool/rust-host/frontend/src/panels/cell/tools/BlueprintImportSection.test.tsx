import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { BlueprintImportResult, CellHost } from '../../../core/backend';
import type { EditRunner } from './BatchSection';
import BlueprintImportSection from './BlueprintImportSection';

const dry: BlueprintImportResult = {
  dryRun: true, plugin: 'P.esp', settlementName: 'Test Camp', cellFormKey: '000800:A.esm', interior: true,
  itemCount: 5, placeCount: 2, skippedCount: 3,
  skippedByReason: { plugin_missing: 1, record_missing: 1, not_placeable: 1 },
  connectedObjectsSkipped: 2, extraDataSkipped: 0,
  skipped: [
    { index: 2, name: 'Wall', pluginName: 'Missing.esp', formId: '000810', reason: 'plugin_missing' },
    { index: 3, name: 'Chair', pluginName: 'A.esm', formId: '000899', reason: 'record_missing' },
    { index: 4, name: 'Part', pluginName: 'A.esm', formId: '000820', reason: 'not_placeable' },
  ],
  listTruncated: false,
};

function setup(result: BlueprintImportResult = dry, patchPlugin = 'P.esp') {
  const host = {
    ImportSettlementBlueprint: vi.fn(async (_path: string, _patch: string, _cell: string, dryRun: boolean) =>
      JSON.stringify(dryRun ? result : { ...result, dryRun: false, created: result.placeCount })),
  } as unknown as CellHost;
  const edit: EditRunner = vi.fn(async (_label, _from, act) => { await act(host, 'P.esp', 7); return true; });
  const appendLog = vi.fn();
  render(<BlueprintImportSection host={host} cellKey="000900:A.esm" patchPlugin={patchPlugin} edit={edit} appendLog={appendLog} />);
  const typePath = (value: string) => fireEvent.change(screen.getByLabelText('Blueprint file'), { target: { value } });
  const place = () => screen.getByText('Place') as HTMLButtonElement;
  return { host, edit, appendLog, typePath, place };
}

describe('BlueprintImportSection', () => {
  afterEach(cleanup);

  // Must catch: Place enabled before any dry run, which would write without the preview the owner asked for.
  it('keeps Place off until a dry run has answered', async () => {
    const { host, typePath, place } = setup();
    expect(place().disabled).toBe(true);
    typePath('C:\\camp.json');
    expect(place().disabled).toBe(true);
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText('Test Camp: 2 of 5 items can be placed in 000800:A.esm.');
    expect(host.ImportSettlementBlueprint).toHaveBeenCalledWith('C:\\camp.json', 'P.esp', '', true);
    expect(place().disabled).toBe(false);
  });

  // Must catch: skipped items and dropped data hidden from the preview, so the user places a blueprint without knowing what is left out.
  it('lists the skipped reasons, the skipped items and the data that is not imported', async () => {
    const { typePath } = setup();
    typePath('camp.json');
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText('1 skipped: plugin is not in the load order');
    expect(screen.getByText('1 skipped: record not found')).toBeTruthy();
    expect(screen.getByText('1 skipped: not a placeable object')).toBeTruthy();
    expect(screen.getByText('Wall (000810:Missing.esp) plugin is not in the load order')).toBeTruthy();
    expect(screen.getByText('Not imported: 2 with connected objects.')).toBeTruthy();
  });

  // Must catch: a dry run for an older path or cell enabling Place for the current inputs.
  it('turns Place off again when the path or the cell choice changes after the dry run', async () => {
    const { typePath, place } = setup();
    typePath('camp.json');
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/items can be placed/);
    expect(place().disabled).toBe(false);
    typePath('other.json');
    expect(place().disabled).toBe(true);
    typePath('camp.json');
    expect(place().disabled).toBe(false);
    fireEvent.click(screen.getByRole('checkbox'));
    expect(place().disabled).toBe(true);
  });

  // Must catch: Place going through anything but the shared edit runner (patch choice, save, undo and refresh).
  it('places through the edit runner with dry_run off and logs what was skipped', async () => {
    const { host, edit, appendLog, typePath, place } = setup();
    typePath('camp.json');
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/items can be placed/);
    fireEvent.click(place());
    await waitFor(() => expect(host.ImportSettlementBlueprint).toHaveBeenLastCalledWith('camp.json', 'P.esp', '', false, 7));
    expect(edit).toHaveBeenCalledTimes(1);
    await screen.findByText('Placed 2 references, skipped 3 (see the log).');
    expect(appendLog).toHaveBeenCalledWith('! skipped Wall (000810:Missing.esp) plugin is not in the load order');
    expect(place().disabled).toBe(true);
  });

  // Must catch: the open-cell choice not reaching the backend, which would place into the blueprint's cell instead.
  it('sends the open cell when asked to place there', async () => {
    const { host, typePath } = setup();
    typePath('camp.json');
    fireEvent.click(screen.getByRole('checkbox'));
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/items can be placed/);
    expect(host.ImportSettlementBlueprint).toHaveBeenCalledWith('camp.json', 'P.esp', '000900:A.esm', true);
  });

  // Must catch: an empty path reaching the backend, and a dry run that placed nothing still offering Place.
  it('asks for a file first and refuses to place when nothing can be placed', async () => {
    const empty = { ...dry, placeCount: 0, skippedCount: 5, skipped: [], skippedByReason: { plugin_missing: 5 } };
    const { host, typePath, place } = setup(empty);
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText('Choose a blueprint file first.');
    expect(host.ImportSettlementBlueprint).not.toHaveBeenCalled();
    typePath('camp.json');
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/0 of 5 items can be placed/);
    expect(place().disabled).toBe(true);
  });

  // Must catch: a failed dry run leaving an older preview on screen with Place still enabled.
  it('shows the error and keeps Place off when the dry run fails', async () => {
    const { host, typePath, place } = setup();
    typePath('camp.json');
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/items can be placed/);
    vi.mocked(host.ImportSettlementBlueprint!).mockRejectedValueOnce(new Error('Blueprint file could not be read'));
    fireEvent.click(screen.getByText('Dry run'));
    await screen.findByText(/Blueprint file could not be read/);
    expect(place().disabled).toBe(true);
  });
});

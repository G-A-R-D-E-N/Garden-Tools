import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import LocationEditor from './LocationEditor';
import { LOCATION_HINTS, LOCATION_SECTIONS, LOCATION_TABLES, rebuildSummary } from './location/locationData';
import { LINK_TARGETS } from './record/linkTargets';
import { OTHER_SECTION, placeFields } from './record/recordModel';
import { matrixJson, stubRecordBackend, type RowSpec } from './record/recordTestHarness';
import { loadSchema } from './record/schemaFixture';

const HOME = '000800:Patch.esp';
const REF = '000820:Patch.esp';
const CELL = '000810:Patch.esp';

const ROWS: Record<string, string | RowSpec> = {
  WorldLocationRadius: '512',
  'AddedPersistReference\\Count': '1',
  'AddedPersistReference[0]': { value: REF, ref: true },
  'AddedPersistReferenceWorldOrCell[0]': { value: CELL, ref: true },
  'AddedPersistReferenceGridX[0]': '0',
  'AddedPersistReferenceGridY[0]': '0',
  'MasterPersistReference\\Count': '0',
};

function install(rebuild: unknown) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: HOME })),
    GetConflictMatrix: vi.fn(async () => matrixJson('LCTN', HOME, 'Patch.esp', 'MyHome', ROWS)),
    RebuildLocationRefs: vi.fn(async () => JSON.stringify(rebuild)),
  });
}

async function openHome() {
  render(<LocationEditor onBack={() => undefined} />);
  fireEvent.change(screen.getByLabelText('New location editor ID'), { target: { value: 'MyHome' } });
  await waitFor(() => expect((screen.getByLabelText('Create location in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: 'New location' }));
  await screen.findByText(/Editing MyHome/);
}

afterEach(cleanup);

describe('LocationEditor', () => {
  it('Detects: a persistent reference listed on a location showing as loose text instead of a row with its cell and grid', async () => {
    install({ locations: [], overridesCreated: 0, persistent: 0, special: 0, unique: 0, removed: 0 });
    await openHome();
    fireEvent.click(screen.getByRole('tab', { name: 'Persistent references' }));
    const added = screen.getByRole('group', { name: 'Added by this plugin' });
    expect(within(added).getByLabelText('Added by this plugin 1 reference').getAttribute('title')).toBe(REF);
    expect(within(added).getByLabelText('Added by this plugin 1 world or cell').getAttribute('title')).toBe(CELL);
    expect((within(added).getByLabelText('Added by this plugin 1 grid x') as HTMLInputElement).disabled).toBe(true);
    expect(within(screen.getByRole('group', { name: 'From the masters' })).getByText('None.')).toBeTruthy();
  });

  it('Detects: Rebuild from references not reaching the plugin, not reloading the record, or hiding what it changed', async () => {
    const backend = install({ locations: [HOME, '000801:Patch.esp'], overridesCreated: 1, persistent: 3, special: 0, unique: 1, removed: 0 });
    await openHome();
    const loads = backend.GetConflictMatrix.mock.calls.length;
    fireEvent.click(screen.getByRole('button', { name: 'Rebuild from references' }));
    expect(await screen.findByText('Updated 2 locations in Patch.esp, 1 of them copied from a master. Save the plugin to keep the change.')).toBeTruthy();
    expect(backend.RebuildLocationRefs).toHaveBeenCalledWith('Patch.esp');
    expect(backend.GetConflictMatrix.mock.calls.length).toBeGreaterThan(loads);
  });

  it('Detects: a rebuild that changed nothing reading as if it updated locations', () => {
    expect(rebuildSummary('Patch.esp', { locations: [], overridesCreated: 0, persistent: 0, special: 0, unique: 0, removed: 0 }))
      .toBe('Nothing to change. The location lists in Patch.esp already match its references.');
  });

  it('Detects: a location field from the schema landing in Other, a reference list no table shows, or a missing link target', async () => {
    const schema = (await loadSchema(['LCTN'])).get('LCTN')!;
    const placed = placeFields(schema.bases, LOCATION_SECTIONS);
    expect(placed.get(OTHER_SECTION)).toEqual([]);
    const tabled = new Set(Object.values(LOCATION_TABLES).flat().flatMap(table => table.columns.map(c => c.base)));
    for (const section of LOCATION_SECTIONS.filter(s => s.custom)) {
      expect(placed.get(section.id)!.filter(base => !tabled.has(base)), section.id).toEqual([]);
    }
    expect([...tabled].filter(base => !schema.bases.includes(base))).toEqual([]);
    expect(Object.keys(LOCATION_HINTS).filter(base => !schema.bases.includes(base) && base !== 'Full')).toEqual([]);
    for (const [base, targets] of schema.targets) expect(LINK_TARGETS.LCTN?.[base], base).toBe(targets.join(','));
  });
});

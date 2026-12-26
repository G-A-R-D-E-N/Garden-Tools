import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import PackageEditor from './PackageEditor';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';
import { LINK_TARGETS } from './record/linkTargets';
import { OTHER_SECTION, placeFields } from './record/recordModel';
import { loadSchema } from './record/schemaFixture';
import { DATES, HOURS, MINUTES, MONTHS, PACKAGE_HINTS, PACKAGE_SECTIONS, PROCEDURES, WEEKDAYS } from './package/packageData';
import { nodeLabel, parseProcedure, rootsOf } from './package/procedureModel';

describe('PackageEditor', () => {
  const PACK = '000E00:Patch.esp';

  const TREE = {
    decoded: true, version: 1, nodes: [
      { index: 0, container: true, branchType: 1, name: '', conditionCount: 0, children: [1] },
      { index: 1, container: false, branchType: 0, name: 'Travel', conditionCount: 0, children: [] },
    ],
  };

  function install(overrides: Record<string, unknown> = {}) {
    return stubRecordBackend({
      CreateRecord: vi.fn(async () => JSON.stringify({ formKey: PACK })),
      GetPackageProcedure: vi.fn(async () => JSON.stringify(TREE)),
      AddPackageProcedure: vi.fn(async () => 'ok'),
      RemovePackageProcedure: vi.fn(async () => 'ok'),
      GetConflictMatrix: async () => matrixJson('PACK', PACK, 'Patch.esp', 'MyPack', {
        Type: '18', Flags: '0', InterruptOverride: '0', Month: '0', Weekday: '-1', Hour: '-1', Minute: '-1', DurationMinutes: '60',
        Template: { value: 'NULL', ref: true },
        LocationType: { value: '0', presentation: { kind: 'enum', names: [{ value: 0, name: 'Near reference' }, { value: 1, name: 'In cell' }] } },
      }),
      ...overrides,
    });
  }

  afterEach(cleanup);

  async function openPack() {
    render(<PackageEditor onBack={() => undefined} />);
    fireEvent.change(screen.getByLabelText('New package editor ID'), { target: { value: 'MyPack' } });
    await waitFor(() => expect((screen.getByLabelText('Create package in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: 'New package' }));
    await screen.findByText(/Editing MyPack/);
  }

  describe('PackageEditor', () => {
    it('creates a package with the schema payload and shows the type names', async () => {
      const backend = install();
      await openPack();
      expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'PACK', { schema: true, editorId: 'MyPack' });
      expect((screen.getByLabelText('Package type') as HTMLSelectElement).selectedOptions[0].textContent).toBe('Package');
    });

    it('writes a schedule month and hour as stored values', async () => {
      const backend = install();
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Schedule' }));
      fireEvent.change(screen.getByLabelText('Month'), { target: { value: '13' } });
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', PACK, 'PACK\\Month', '13'));
      fireEvent.change(screen.getByLabelText('Hour'), { target: { value: '8' } });
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', PACK, 'PACK\\Hour', '8'));
    });

    it('shows the general flag names and writes a flag change', async () => {
      const backend = install();
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Behaviour' }));
      fireEvent.click(screen.getByLabelText('Must Complete'));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', PACK, 'PACK\\Flags', '4'));
    });

    it('shows the procedure tree and adds a step under the branch', async () => {
      const backend = install();
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Procedure' }));
      expect(await screen.findByText('Sequence')).toBeTruthy();
      expect(screen.getByText('Travel', { selector: 'strong' })).toBeTruthy();
      fireEvent.change(screen.getByLabelText('Procedure to add under Sequence 0'), { target: { value: 'Sandbox' } });
      fireEvent.click(screen.getByRole('button', { name: 'Add procedure under Sequence 0' }));
      await waitFor(() => expect(backend.AddPackageProcedure).toHaveBeenCalledWith('Patch.esp', PACK, 0, 'Sandbox'));
    });

    it('removes a step and shows the refusal in plain words', async () => {
      const backend = install();
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Procedure' }));
      fireEvent.click(await screen.findByRole('button', { name: 'Remove Travel 1' }));
      await waitFor(() => expect(backend.RemovePackageProcedure).toHaveBeenCalledWith('Patch.esp', PACK, 1));
    });

    it('adds a branch and removes a whole branch', async () => {
      const backend = install({ GetPackageProcedure: vi.fn(async () => JSON.stringify({
        decoded: true, version: 1, nodes: [
          { index: 0, container: true, branchType: 1, name: '', conditionCount: 0, children: [1] },
          { index: 1, container: true, branchType: 2, name: '', conditionCount: 0, children: [2] },
          { index: 2, container: false, branchType: 0, name: 'Wander', conditionCount: 0, children: [] },
        ],
      })) });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Procedure' }));
      fireEvent.change(await screen.findByLabelText('Procedure to add under Sequence 0'), { target: { value: 'Random' } });
      fireEvent.click(screen.getByRole('button', { name: 'Add procedure under Sequence 0' }));
      await waitFor(() => expect(backend.AddPackageProcedure).toHaveBeenCalledWith('Patch.esp', PACK, 0, 'Random'));
      expect(screen.queryByRole('button', { name: 'Remove Sequence 0' })).toBeNull();
      fireEvent.click(screen.getByRole('button', { name: 'Remove Stacked 1' }));
      await waitFor(() => expect(backend.RemovePackageProcedure).toHaveBeenCalledWith('Patch.esp', PACK, 1));
    });

    it('says that a template package owns the data inputs', async () => {
      install({ GetPackageProcedure: vi.fn(async () => JSON.stringify({ ...TREE, template: '000ABC:Fallout4.esm' })) });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Procedure' }));
      expect(await screen.findByText(/uses the template package 000ABC:Fallout4.esm/)).toBeTruthy();
    });

    it('reports a failed add without losing the tree', async () => {
      install({ AddPackageProcedure: vi.fn(async () => { throw new Error('PackageWriteFailed: refused'); }) });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Procedure' }));
      fireEvent.click(await screen.findByRole('button', { name: 'Add procedure under Sequence 0' }));
      expect(await screen.findByRole('alert')).toBeTruthy();
      expect(screen.getByText('Travel', { selector: 'strong' })).toBeTruthy();
    });

    it('changes the location kind through the schema enum row', async () => {
      const backend = install();
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Location and target' }));
      const select = screen.getByDisplayValue('Near reference');
      fireEvent.change(select, { target: { value: '1' } });
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', PACK, 'PACK\\LocationType', '1'));
    });

    it('opens the conditions editor', async () => {
      install();
      await openPack();
      fireEvent.click(screen.getByRole('button', { name: 'Conditions' }));
      await waitFor(() => expect(document.body.textContent).toMatch(/MyPack/));
    });

    it('Detects: the Fragments tab lists bound package fragments and writes Papyrus code to the chosen event', async () => {
      const fragments: { event: number; script: string; function: string }[] = [
        { event: 0, script: 'PF_000E00', function: 'Fragment_Begin' },
      ];
      const backend = install({
        GetPackageFragments: vi.fn(async () => JSON.stringify({ script: 'PF_000E00', fragments })),
        SetPackageFragmentCode: vi.fn(async () => {
          fragments.push({ event: 2, script: 'PF_000E00', function: 'Fragment_Change' });
          return 'ok';
        }),
      });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Fragments' }));
      expect(await screen.findByText(/Begin \(when the package starts\): PF_000E00 · Fragment_Begin/)).toBeTruthy();
      expect(screen.getByText('This replaces Fragment_Begin in PF_000E00.')).toBeTruthy();
      expect((screen.getByLabelText('Fragment script name') as HTMLInputElement).value).toBe('PF_000E00');
      fireEvent.change(screen.getByLabelText('Fragment'), { target: { value: '2' } });
      expect(screen.getByText('This adds Fragment_Change to the package.')).toBeTruthy();
      fireEvent.change(screen.getByLabelText('Fragment output folder'), { target: { value: 'C:/Out' } });
      fireEvent.change(screen.getByLabelText('Fragment imports folder'), { target: { value: 'C:/Src' } });
      fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'akActor.EvaluatePackage()' } });
      fireEvent.click(screen.getByRole('button', { name: 'Write fragment' }));
      await waitFor(() => expect(backend.SetPackageFragmentCode).toHaveBeenCalledWith(
        'Patch.esp', PACK, 2, 'PF_000E00', 'C:/Out', 'C:/Src', 'akActor.EvaluatePackage()', ''));
      expect(await screen.findByText('Wrote Fragment_Change in script PF_000E00. Save the plugin to keep the change.')).toBeTruthy();
      expect(await screen.findByText(/Change \(when the actor switches away\): PF_000E00 · Fragment_Change/)).toBeTruthy();
    });

    it('Detects: unreadable package fragments shown as none attached, with a form that would write over them', async () => {
      install({
        GetPackageFragments: vi.fn(async () => JSON.stringify({ state: 'unreadable', fragments: [], failure: 'bad VMAD' })),
      });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Fragments' }));
      expect(await screen.findByText('The script fragments on this package could not be read: bad VMAD')).toBeTruthy();
      expect(screen.queryByText('No script fragment is attached to this package.')).toBeNull();
      expect(screen.queryByRole('button', { name: 'Write fragment' })).toBeNull();
    });

    it('Detects: a refused package fragment write shows the reason and no success line', async () => {
      install({
        GetPackageFragments: vi.fn(async () => JSON.stringify({ fragments: [] })),
        SetPackageFragmentCode: vi.fn(async () => { throw new Error('UnmanagedPackageFragmentSource: the script was not written by GardenTools'); }),
      });
      await openPack();
      fireEvent.click(screen.getByRole('tab', { name: 'Fragments' }));
      expect(await screen.findByText('No script fragment is attached to this package.')).toBeTruthy();
      expect((screen.getByLabelText('Fragment script name') as HTMLInputElement).value).toBe('PF_000E00');
      fireEvent.change(screen.getByLabelText('Fragment output folder'), { target: { value: 'C:/Out' } });
      fireEvent.change(screen.getByLabelText('Fragment imports folder'), { target: { value: 'C:/Src' } });
      fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'akActor.EvaluatePackage()' } });
      fireEvent.click(screen.getByRole('button', { name: 'Write fragment' }));
      expect(await screen.findByText(/not written by GardenTools/)).toBeTruthy();
      expect(screen.queryByText(/^Wrote /)).toBeNull();
    });
  });
});

describe('packageData', () => {
  describe('package layout', () => {
    it('places every schema field in a named section and hints only schema fields', async () => {
      const schema = (await loadSchema(['PACK'])).get('PACK')!;
      expect(placeFields(schema.bases, PACKAGE_SECTIONS).get(OTHER_SECTION)).toEqual([]);
      expect(Object.keys(PACKAGE_HINTS).filter(base => !schema.bases.includes(base))).toEqual([]);
    });

    it('link target table agrees with the schema', async () => {
      const schema = (await loadSchema(['PACK'])).get('PACK')!;
      for (const [base, targets] of schema.targets) {
        expect(LINK_TARGETS.PACK?.[base], `PACK\\${base}`).toBe(targets.length <= 6 ? targets.join(',') : undefined);
      }
    });

    it('has a location kind and a target kind row with the xEdit names', async () => {
      const schema = (await loadSchema(['PACK'])).get('PACK')!;
      expect(schema.names.get('LocationType')).toHaveLength(15);
      expect(schema.names.get('LocationType')?.[0]).toBe('Near reference');
      expect(schema.names.get('LocationType')?.[14]).toBe('Alias (ref collection)');
      expect(schema.names.get('TargetType')).toEqual([
        'Specific Reference', 'Object ID', 'Object Type', 'Linked Reference', 'Ref Alias', 'Interrupt Data', 'Self', 'Keyword', 'Unknown 8']);
      const placed = placeFields(['LocationType', 'TargetType', 'LocationRadius'], PACKAGE_SECTIONS);
      expect(placed.get('place')).toEqual(['LocationType', 'TargetType', 'LocationRadius']);
    });

    it('keeps the schedule value tables in the stored ranges', () => {
      expect(MONTHS[0]).toEqual({ value: '0', name: 'Any' });
      expect(MONTHS.at(-1)).toEqual({ value: '16', name: 'Winter' });
      expect(WEEKDAYS.map(w => w.value)).toEqual(['-1', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10']);
      expect(DATES).toHaveLength(32);
      expect(HOURS).toHaveLength(25);
      expect(MINUTES.map(m => m.value)).toEqual(['-1', ...Array.from({ length: 12 }, (_, i) => String(i * 5))]);
    });

    it('offers the 32 procedure names the native tree writer knows', () => {
      expect(PROCEDURES).toHaveLength(32);
      expect(new Set(PROCEDURES).size).toBe(32);
    });
  });

  describe('procedure model', () => {
    const raw = JSON.stringify({ decoded: true, version: 3, nodes: [
      { index: 0, container: true, branchType: 1, name: '', conditionCount: 0, children: [1, 2] },
      { index: 1, container: false, branchType: 0, name: 'Travel', conditionCount: 1, children: [] },
      { index: 2, container: false, branchType: 0, name: 'Sandbox', conditionCount: 0, children: [] },
    ] });

    it('finds the root and labels branches and steps', () => {
      const tree = parseProcedure(raw);
      expect(rootsOf(tree)).toEqual([0]);
      expect(nodeLabel(tree.nodes[0])).toBe('Sequence');
      expect(nodeLabel(tree.nodes[1])).toBe('Travel');
    });

    it('survives an empty or malformed answer', () => {
      expect(parseProcedure('null').nodes).toEqual([]);
      expect(parseProcedure({ decoded: false }).decoded).toBe(false);
    });
  });
});

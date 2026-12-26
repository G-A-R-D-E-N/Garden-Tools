import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import BatchSection, { type EditRunner } from './BatchSection';
import { type CellHost, type CellPlacedReference } from '../../../core/backend';
import CollectionSection from './CollectionSection';
import MarkerSection from './MarkerSection';
import ObjectPaletteSection from './ObjectPaletteSection';
import { PALETTE_STORAGE_KEY } from './objectPalette';
import PrimitiveSection, { SplineSection } from './PrimitiveSection';
import WorkshopSection from './WorkshopSection';

vi.mock('./KeyField', () => ({
  default: ({ label, value, onChange }: { label: string; value: string; onChange: (v: string) => void }) => (
    <input aria-label={label} value={value} onChange={e => onChange(e.target.value)} />
  ),
}));

describe('BatchSection', () => {
  const selected = { formKey: '000100:A.esm', baseFormKey: '000200:A.esm', recordType: 'REFR' } as CellPlacedReference;

  function setup(preview = { matched: 3, cells: 2, limit: 2000, overLimit: false, sample: [] as string[] }) {
    const host = {
      FindPlacedBatchTargets: vi.fn(async () => JSON.stringify(preview)),
      ApplyPlacedBatch: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', matched: 3, changed: 2, skipped: ['000300:A.esm: deleted'] })),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    const log = vi.fn();
    render(<BatchSection host={host} cellKey="000900:A.esm" selected={selected} edit={edit} appendLog={log} />);
    return { host, edit, log };
  }

  afterEach(cleanup);

  describe('BatchSection', () => {
    it('keeps Apply disabled until a preview matches, then sends the request', async () => {
      const { host, log } = setup();
      fireEvent.change(screen.getByLabelText('Replace base'), { target: { value: '000777:A.esm' } });
      const apply = screen.getByText('Apply') as HTMLButtonElement;
      expect(apply.disabled).toBe(true);
      fireEvent.click(screen.getByText('Preview'));
      await screen.findByText('3 references in 2 cells will change.');
      expect(apply.disabled).toBe(false);
      fireEvent.click(apply);
      await waitFor(() => expect(host.ApplyPlacedBatch).toHaveBeenCalledWith('P.esp',
        { scope: 'cell', cell: '000900:A.esm', matchBase: '000200:A.esm', action: { replaceBase: '000777:A.esm' } }));
      expect(log).toHaveBeenCalledWith('• batch changed 2 of 3 references');
      expect(log).toHaveBeenCalledWith('! skipped 000300:A.esm: deleted');
    });

    it('needs a base filter and an explicit confirmation for all loaded cells', async () => {
      const { host } = setup();
      fireEvent.change(screen.getByLabelText('Replace base'), { target: { value: '000777:A.esm' } });
      fireEvent.click(screen.getByLabelText(/All loaded cells/));
      fireEvent.change(screen.getByLabelText('Match base'), { target: { value: '' } });
      fireEvent.click(screen.getByText('Preview'));
      await screen.findByText('Searching every loaded cell needs a base object to match.');
      expect(host.FindPlacedBatchTargets).not.toHaveBeenCalled();
      fireEvent.change(screen.getByLabelText('Match base'), { target: { value: '000200:A.esm' } });
      fireEvent.click(screen.getByText('Preview'));
      const confirm = await screen.findByLabelText(/I understand/);
      const apply = screen.getByText('Apply') as HTMLButtonElement;
      expect(apply.disabled).toBe(true);
      fireEvent.click(confirm);
      expect(apply.disabled).toBe(false);
    });

    it('ignores a preview answer for an older search', async () => {
      const { host } = setup();
      let release: (json: string) => void = () => {};
      vi.mocked(host.FindPlacedBatchTargets!).mockImplementationOnce(() => new Promise<string>(r => { release = r; }));
      fireEvent.change(screen.getByLabelText('Replace base'), { target: { value: '000777:A.esm' } });
      fireEvent.click(screen.getByText('Preview'));
      fireEvent.change(screen.getByLabelText('Match base'), { target: { value: '000300:A.esm' } });
      release(JSON.stringify({ matched: 3, cells: 2, limit: 2000, overLimit: false, sample: [] }));
      await waitFor(() => expect(host.FindPlacedBatchTargets).toHaveBeenCalledTimes(1));
      await new Promise(r => setTimeout(r, 0));
      expect(screen.queryByText('3 references in 2 cells will change.')).toBeNull();
      expect((screen.getByText('Apply') as HTMLButtonElement).disabled).toBe(true);
    });

    it('blocks Apply when the preview is over the limit', async () => {
      setup({ matched: 2001, cells: 9, limit: 2000, overLimit: true, sample: [] });
      fireEvent.change(screen.getByLabelText('Replace base'), { target: { value: '000777:A.esm' } });
      fireEvent.click(screen.getByText('Preview'));
      await screen.findByText(/More than 2000 references/);
      expect((screen.getByText('Apply') as HTMLButtonElement).disabled).toBe(true);
    });
  });
});

describe('CollectionSection', () => {
  const selected = {
    formKey: '000100:A.esm', baseFormKey: '000200:A.esm', recordType: 'REFR', position: { x: 5, y: 6, z: 7 },
  } as CellPlacedReference;

  let rerender: ReturnType<typeof render>['rerender'];

  function setup(refused: string[] = []) {
    const plan = { cell: '000900:A.esm', pivot: { x: 0, y: 0, z: 0 }, members: [{ reference: '000100:A.esm', base: '000200:A.esm', baseType: 'STAT' }], refused, skipped: [] };
    const host = {
      PlanCollection: vi.fn(async () => JSON.stringify(plan)),
      CreateCollection: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', record: '000901:P.esp', cell: '', replacement: '', members: 1, skipped: [] })),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    ({ rerender } = render(<CollectionSection host={host} cellKey="000900:A.esm" selected={selected} edit={edit} appendLog={vi.fn()} />));
    return host;
  }

  afterEach(cleanup);

  describe('CollectionSection', () => {
    it('plans the listed members and creates the record with the chosen id', async () => {
      const host = setup();
      fireEvent.click(screen.getByText('Add selected reference'));
      fireEvent.change(screen.getByLabelText('Collection editor ID'), { target: { value: 'MyScol' } });
      const create = screen.getByText('Create') as HTMLButtonElement;
      expect(create.disabled).toBe(true);
      fireEvent.click(screen.getByText('Check members'));
      await screen.findByText('1 reference will make one static collection.');
      fireEvent.click(create);
      await waitFor(() => expect(host.CreateCollection).toHaveBeenCalledWith('P.esp',
        { kind: 'scol', references: ['000100:A.esm'], editorId: 'MyScol', replaceMembers: false }));
    });

    it('drops the plan when the pivot reference moves', async () => {
      const host = setup();
      fireEvent.click(screen.getByText('Add selected reference'));
      fireEvent.click(screen.getByLabelText('Pivot at the selected reference'));
      fireEvent.change(screen.getByLabelText('Collection editor ID'), { target: { value: 'MyScol' } });
      fireEvent.click(screen.getByText('Check members'));
      await screen.findByText('1 reference will make one static collection.');
      expect((screen.getByText('Create') as HTMLButtonElement).disabled).toBe(false);
      rerender(<CollectionSection host={host} cellKey="000900:A.esm" selected={{ ...selected, position: { x: 9, y: 9, z: 9 } }} edit={vi.fn()} appendLog={vi.fn()} />);
      expect((screen.getByText('Create') as HTMLButtonElement).disabled).toBe(true);
    });

    it('keeps Create disabled while the plan refuses a member', async () => {
      setup(['000100:A.esm: a NPC_ base cannot go in a static collection']);
      fireEvent.click(screen.getByText('Add selected reference'));
      fireEvent.change(screen.getByLabelText('Collection editor ID'), { target: { value: 'MyScol' } });
      fireEvent.click(screen.getByText('Check members'));
      await screen.findByText(/^Refused:/);
      expect((screen.getByText('Create') as HTMLButtonElement).disabled).toBe(true);
    });
  });
});

describe('MarkerSection', () => {
  const selected = {
    formKey: '000100:A.esm', baseFormKey: '000200:A.esm', recordType: 'REFR', position: { x: 5, y: 6, z: 7 },
  } as CellPlacedReference;

  function setup() {
    const host = {
      CreateAuthoredReference: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', reference: '000901:P.esp', base: '000300:A.esm' })),
      ApplyMultibound: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', changed: 1, skipped: [] })),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    render(<MarkerSection cellKey="000900:A.esm" selected={selected} edit={edit} appendLog={vi.fn()} />);
    return host;
  }

  afterEach(cleanup);

  describe('MarkerSection', () => {
    it('creates a room marker at the selected position', async () => {
      const host = setup();
      fireEvent.click(screen.getByText('Use selected position'));
      fireEvent.click(screen.getByText('Create'));
      await waitFor(() => expect(host.CreateAuthoredReference).toHaveBeenCalledWith('P.esp',
        { cell: '000900:A.esm', kind: 'room', transform: { x: 5, y: 6, z: 7, rx: 0, ry: 0, rz: 0 } }));
    });

    it('refuses a portal with the same room on both sides', async () => {
      const host = setup();
      fireEvent.click(screen.getByLabelText(/Portal/));
      fireEvent.click(screen.getByText('Use selected as room A'));
      fireEvent.click(screen.getByText('Use selected as room B'));
      fireEvent.click(screen.getByText('Create'));
      await screen.findByText('A portal needs two different rooms.');
      expect(host.CreateAuthoredReference).not.toHaveBeenCalled();
    });

    it('asks for an occlusion box with its half extents and reports every plane', async () => {
      const host = setup();
      fireEvent.click(screen.getByLabelText(/Occlusion box/));
      fireEvent.change(screen.getByLabelText('Half Z'), { target: { value: '90' } });
      fireEvent.click(screen.getByText('Create'));
      await waitFor(() => expect(host.CreateAuthoredReference).toHaveBeenCalledWith('P.esp',
        { cell: '000900:A.esm', kind: 'occlusionBox', transform: { x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0 }, size: { x: 512, y: 512, z: 90 } }));
    });

    it('refuses an occlusion box with a zero half extent', async () => {
      const host = setup();
      fireEvent.click(screen.getByLabelText(/Occlusion box/));
      fireEvent.change(screen.getByLabelText('Half X'), { target: { value: '0' } });
      fireEvent.click(screen.getByText('Create'));
      await screen.findByText('Sizes must be positive numbers.');
      expect(host.CreateAuthoredReference).not.toHaveBeenCalled();
    });

    it('clears the multibound of the selected reference', async () => {
      const host = setup();
      fireEvent.click(screen.getByText('Clear multibound of selected'));
      await waitFor(() => expect(host.ApplyMultibound).toHaveBeenCalledWith('P.esp', { multibound: null, references: ['000100:A.esm'] }));
    });
  });
});

describe('PrimitiveSection', () => {
  const selected = {
    formKey: '000100:A.esm', baseFormKey: '000200:A.esm', recordType: 'REFR', position: { x: 5, y: 6, z: 7 },
  } as CellPlacedReference;

  function setup() {
    const host = {
      CreateAuthoredReference: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', reference: '000901:P.esp', base: '000300:A.esm' })),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    render(<PrimitiveSection cellKey="000900:A.esm" selected={selected} edit={edit} appendLog={vi.fn()} />);
    return host;
  }

  afterEach(cleanup);

  describe('PrimitiveSection', () => {
    it('creates a sphere with the chosen size and colour', async () => {
      const host = setup();
      fireEvent.click(screen.getByLabelText(/Sphere/));
      fireEvent.change(screen.getByLabelText('Primitive half X'), { target: { value: '64' } });
      fireEvent.change(screen.getByLabelText('Primitive colour'), { target: { value: '#0000ff' } });
      fireEvent.click(screen.getByText('Create primitive'));
      await waitFor(() => expect(host.CreateAuthoredReference).toHaveBeenCalledWith('P.esp', {
        cell: '000900:A.esm', kind: 'primitive', transform: { x: 0, y: 0, z: 0, rx: 0, ry: 0, rz: 0 },
        size: { x: 64, y: 128, z: 128 }, color: [0, 0, 1, 1], primitiveType: 2,
      }));
    });

    it('refuses a size that is not a number', async () => {
      const host = setup();
      fireEvent.change(screen.getByLabelText('Primitive half Y'), { target: { value: 'abc' } });
      fireEvent.click(screen.getByText('Create primitive'));
      await screen.findByText('Sizes must be numbers that are not negative.');
      expect(host.CreateAuthoredReference).not.toHaveBeenCalled();
    });
  });
});

describe('SplineSection', () => {
  const at = (x: number, y: number, z: number, formKey = '000100:A.esm') => ({
    formKey, baseFormKey: '000200:A.esm', recordType: 'REFR', position: { x, y, z },
  } as CellPlacedReference);

  afterEach(cleanup);

  it('places the spline halfway between the picked ends and writes its XBSD', async () => {
    const host = {
      PlaceReferences: vi.fn(async () => JSON.stringify({ plugin: 'P.esp', cellFormKey: '000900:A.esm', created: ['000901:P.esp'] })),
      EditPlacedReference: vi.fn(async () => '{}'),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    const log = vi.fn();
    const view = render(<SplineSection cellKey="000900:A.esm" selected={at(0, 0, 100)} edit={edit} appendLog={log} />);
    fireEvent.click(screen.getByText('Create spline'));
    await screen.findByText('Choose a Bendable Spline base first.');
    fireEvent.change(screen.getByLabelText('Base (BNDS)'), { target: { value: '000500:A.esm' } });
    fireEvent.click(screen.getByText('Use selected as start'));
    fireEvent.click(screen.getByText('Create spline'));
    await screen.findByText('Pick both ends of the spline.');
    fireEvent.click(screen.getByText('Use selected as end'));
    fireEvent.click(screen.getByText('Create spline'));
    await screen.findByText('The two ends are at the same point.');
    view.rerender(<SplineSection cellKey="000900:A.esm" selected={at(200, 0, 60, '000101:A.esm')} edit={edit} appendLog={log} />);
    fireEvent.click(screen.getByText('Use selected as end'));
    fireEvent.change(screen.getByLabelText('Spline thickness'), { target: { value: '0' } });
    fireEvent.click(screen.getByText('Create spline'));
    await screen.findByText('Thickness must be a positive number.');
    fireEvent.change(screen.getByLabelText('Spline thickness'), { target: { value: '4' } });
    fireEvent.change(screen.getByLabelText('Spline slack'), { target: { value: '0.25' } });
    fireEvent.click(screen.getByLabelText(/Wind detached end/));
    fireEvent.click(screen.getByText('Create spline'));
    await screen.findByText('Created 000901:P.esp.');
    expect(host.PlaceReferences).toHaveBeenCalledWith('P.esp', '000900:A.esm', JSON.stringify([
      { baseFormKey: '000500:A.esm', transform: { x: 100, y: 0, z: 80, rx: 0, ry: 0, rz: 0 } },
    ]), {});
    expect(host.EditPlacedReference).toHaveBeenCalledWith('000901:P.esp', 'P.esp',
      { fields: { spline: [['XBSD', 0.25, 4, 100, 0, -20, 1]], splineConnections: [['XPLK', '000100:A.esm', 0], ['XPLK', '000101:A.esm', 0]] } });
    expect(log).toHaveBeenCalledWith('• created spline 000901:P.esp');
  });
});

describe('WorkshopSection', () => {
  const selected = {
    formKey: '000100:A.esm', baseFormKey: '000200:A.esm', recordType: 'REFR', position: { x: 5, y: 6, z: 7 },
  } as CellPlacedReference;

  const broken = {
    issues: [{ code: 'location_missing', message: 'The workbench has no location.', fixable: false, fixed: false }],
    keywords: [{ name: 'WorkshopLinkedPrimitive', required: true, found: false }],
  };

  function setup(report: unknown) {
    const host = {
      ValidateWorkshopSetup: vi.fn(async () => JSON.stringify(report)),
      ApplyWorkshopSetup: vi.fn(async () => JSON.stringify({ ...broken, issues: [], plugin: 'P.esp', changed: true })),
    } as unknown as CellHost;
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    render(<WorkshopSection host={host} selected={selected} edit={edit} appendLog={vi.fn()} />);
    return host;
  }

  afterEach(cleanup);

  describe('WorkshopSection', () => {
    it('needs a workbench before validating', async () => {
      const host = setup(broken);
      fireEvent.click(screen.getByText('Validate'));
      await screen.findByText('Choose the workbench first.');
      expect(host.ValidateWorkshopSetup).not.toHaveBeenCalled();
    });

    it('lists the issues and the missing keyword, and keeps Fix off while nothing is fixable', async () => {
      const host = setup(broken);
      fireEvent.click(screen.getByText('Use selected as workbench'));
      fireEvent.click(screen.getByText('Validate'));
      await screen.findByText('The workbench has no location.');
      expect(screen.getByText('WorkshopLinkedPrimitive: MISSING')).toBeTruthy();
      expect((screen.getByText('Fix what can be fixed') as HTMLButtonElement).disabled).toBe(true);
      expect(host.ValidateWorkshopSetup).toHaveBeenCalledWith({ workbench: '000100:A.esm' });
    });

    it('applies the fix when an issue is fixable', async () => {
      const fixable = { ...broken, issues: [{ ...broken.issues[0], fixable: true }] };
      const host = setup(fixable);
      fireEvent.click(screen.getByText('Use selected as workbench'));
      fireEvent.click(screen.getByText('Validate'));
      await screen.findByText(/can be fixed/);
      fireEvent.click(screen.getByText('Fix what can be fixed'));
      await waitFor(() => expect(host.ApplyWorkshopSetup).toHaveBeenCalledWith('P.esp', { workbench: '000100:A.esm' }));
      await screen.findByText('The workshop setup is valid.');
    });
  });
});

describe('ObjectPaletteSection', () => {
  afterEach(() => { cleanup(); localStorage.clear(); });

  function setup(saved = true) {
    const host = { PlaceReferences: vi.fn<(plugin: string, cell: string, json: string) => Promise<string>>(async () => JSON.stringify({ plugin: 'P.esp', cellFormKey: 'C', created: ['000A01:P.esp', '000A02:P.esp'] })) };
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { if (saved) await act(host as unknown as CellHost, 'P.esp'); return saved; });
    let paint: ((points: { x: number; y: number; z: number }[]) => void) | null = null;
    const api = {
      pointAt: () => null, cursorPoint: () => null, viewCentre: () => ({ x: 1000, y: 2000, z: 50 }), groundAt: () => 80,
      setPaint: vi.fn((stroke: typeof paint) => { paint = stroke; }),
    };
    const log = vi.fn();
    render(<ObjectPaletteSection cellKey="000900:A.esm" edit={edit} appendLog={log} placement={{ current: api }} />);
    return { host, api, log, stroke: (points: { x: number; y: number; z: number }[]) => paint?.(points) };
  }

  const sent = (calls: string[][], call = 0) =>
    JSON.parse(calls[call][2]) as { baseFormKey: string; transform: { x: number; y: number; z: number }; scale: number }[];

  it('saves a palette with its objects and scatters them on the ground around the view centre in one edit', async () => {
    const { host, log } = setup();
    fireEvent.change(screen.getByLabelText('New palette name'), { target: { value: 'Rocks' } });
    fireEvent.click(screen.getByText('Save as new palette'));
    fireEvent.change(screen.getByLabelText('Add object'), { target: { value: '000111:A.esm' } });
    fireEvent.change(screen.getByLabelText('Add object'), { target: { value: '000222:A.esm' } });
    expect(JSON.parse(localStorage.getItem(PALETTE_STORAGE_KEY)!)).toEqual(
      [{ name: 'Rocks', entries: [{ formKey: '000111:A.esm', weight: 1 }, { formKey: '000222:A.esm', weight: 1 }] }]);
    fireEvent.change(screen.getByLabelText('Palette count'), { target: { value: '4' } });
    fireEvent.change(screen.getByLabelText('Palette spacing'), { target: { value: '1' } });
    fireEvent.change(screen.getByLabelText('Palette sink'), { target: { value: '5' } });
    fireEvent.click(screen.getByText('Scatter at view centre'));
    await screen.findByText('Placed 4 objects.');
    expect(host.PlaceReferences).toHaveBeenCalledTimes(1);
    const items = sent(host.PlaceReferences.mock.calls);
    expect(items).toHaveLength(4);
    for (const item of items) {
      expect(['000111:A.esm', '000222:A.esm']).toContain(item.baseFormKey);
      expect(Math.hypot(item.transform.x - 1000, item.transform.y - 2000)).toBeLessThanOrEqual(512);
      expect(item.transform.z).toBe(75);
      expect(item.scale).toBeGreaterThanOrEqual(0.9);
      expect(item.scale).toBeLessThanOrEqual(1.1);
    }
    expect(log).toHaveBeenCalledWith('• palette scatter: placed 2 from palette Rocks');
  });

  it('paints a stroke from the render window and stops listening when painting ends', async () => {
    localStorage.setItem(PALETTE_STORAGE_KEY, JSON.stringify([{ name: 'Fence', entries: [{ formKey: '000333:A.esm', weight: 2 }] }]));
    const { host, api, stroke } = setup();
    fireEvent.change(screen.getByLabelText('Palette spacing'), { target: { value: '100' } });
    fireEvent.change(screen.getByLabelText('Palette radius'), { target: { value: '0' } });
    fireEvent.click(screen.getByText('Paint in render window'));
    stroke([{ x: 0, y: 0, z: 0 }, { x: 250, y: 0, z: 0 }]);
    await screen.findByText('Placed 3 objects.');
    expect(sent(host.PlaceReferences.mock.calls).map(item => item.transform.x)).toEqual([0, 100, 200]);
    fireEvent.click(screen.getByText('Stop painting'));
    expect(api.setPaint).toHaveBeenLastCalledWith(null);
  });

  it('takes a weight typed digit by digit below 1, and replaces the last result when an edit is not saved', async () => {
    localStorage.setItem(PALETTE_STORAGE_KEY, JSON.stringify([{ name: 'Rocks', entries: [{ formKey: '000111:A.esm', weight: 1 }] }]));
    setup(false);
    const weight = screen.getByLabelText('Weight of 000111:A.esm') as HTMLInputElement;
    fireEvent.change(weight, { target: { value: '0' } });
    expect(weight.value).toBe('0');
    fireEvent.change(weight, { target: { value: '0.5' } });
    expect(JSON.parse(localStorage.getItem(PALETTE_STORAGE_KEY)!)[0].entries[0].weight).toBe(0.5);
    fireEvent.click(screen.getByText('Scatter at view centre'));
    await screen.findByText('Nothing placed: the palette scatter was not saved. The log says why.');
  });

  it('refuses to place from an empty palette or with a broken range', async () => {
    localStorage.setItem(PALETTE_STORAGE_KEY, JSON.stringify([{ name: 'Empty', entries: [] }]));
    const { host } = setup();
    fireEvent.click(screen.getByText('Scatter at view centre'));
    await screen.findByText('Add at least one object to the palette.');
    fireEvent.change(screen.getByLabelText('Palette scale max'), { target: { value: '0.5' } });
    fireEvent.click(screen.getByText('Scatter at view centre'));
    await screen.findByText('Scale needs a minimum above 0 and a maximum at least as large.');
    expect(host.PlaceReferences).not.toHaveBeenCalled();
  });
});

import { cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellCleanupResult, CellHost, PrevisImpactResult } from '../../../core/backend';
import CellPatchPicker from '../patch/CellPatchPicker';
import type { EditRunner } from './BatchSection';
import CleanupSection from './CleanupSection';
import { cleanupSummary, excessSummary, parseExcessPlan, previsWarning } from './cleanupModel';
import { usePrevisWarning } from './usePrevisWarning';

const bridge = vi.hoisted(() => ({
  cleanup: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  impact: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
}));

vi.mock('../../../core/backend', () => ({
  getPrevis: () => ({ CellCleanup: bridge.cleanup, Impact: bridge.impact }),
}));

const found: CellCleanupResult = {
  plugin: 'P.esp', apply: false,
  counts: { duplicates: 1, identicalOverrides: 2, deletedReferences: 0 },
  duplicates: [{ cell: '000900:A.esm', entries: [{ formKey: '000101:P.esp', keptFormKey: '000100:P.esp', reason: 'duplicate' }] }],
  identicalOverrides: [{ formKey: '000200:A.esm', type: 'REFR', previousPlugin: 'A.esm' }, { formKey: '000201:A.esm', type: 'ACHR', previousPlugin: 'A.esm' }],
  truncated: false, notes: [],
};

const impact = (cells: PrevisImpactResult['cells']): PrevisImpactResult => ({
  plugin: 'P.esp', cell: '000900:A.esm', summary: { cells: cells.length, loses: 0, may: 0, neighbours: 0 }, cells, truncated: false, notes: [],
});

afterEach(() => { cleanup(); vi.clearAllMocks(); });

describe('previsWarning', () => {
  it('says nothing for a plugin with no previs impact', () => {
    expect(previsWarning(impact([]))).toBeNull();
    expect(previsWarning(null)).toBeNull();
  });

  it('keeps proven loss and possible loss apart, and shortens long lists', () => {
    const cells = [
      { cell: 'A', certainty: 'loses' as const, edited: 1, neighbour: false, reasons: [] },
      { cell: 'B', certainty: 'may' as const, edited: 0, neighbour: true, reasons: [] },
      { cell: 'C', certainty: 'may' as const, edited: 0, neighbour: true, reasons: [] },
      { cell: 'D', certainty: 'may' as const, edited: 0, neighbour: true, reasons: [] },
      { cell: 'E', certainty: 'may' as const, edited: 0, neighbour: true, reasons: [] },
    ];
    expect(previsWarning(impact(cells))).toBe('Previs: this plugin loses previs in A; may lose previs in B, C, D and 1 more.');
  });
});

describe('cleanupSummary', () => {
  it('counts deleted-looking references as report only', () => {
    expect(cleanupSummary({ ...found, counts: { duplicates: 1, identicalOverrides: 1, deletedReferences: 3 } }))
      .toBe('1 duplicate reference, 1 override identical to the master; 3 deleted-looking references (report only).');
  });
});

describe('CleanupSection', () => {
  const setup = (plugin = 'P.esp') => {
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act({} as never, plugin); return true; });
    const log = vi.fn();
    render(<CleanupSection plugin={plugin} cellKey="000900:A.esm" edit={edit} appendLog={log} />);
    return { edit, log };
  };

  it('is a dry run first: Check never sends apply and Remove stays disabled without findings', async () => {
    bridge.cleanup.mockResolvedValue({ ...found, counts: { duplicates: 0, identicalOverrides: 0, deletedReferences: 0 }, duplicates: [], identicalOverrides: [] });
    bridge.impact.mockResolvedValue(impact([]));
    const { edit } = setup();
    fireEvent.click(screen.getByText('Check this cell'));
    await screen.findByText('Previs: no previs impact found for this cell.');
    expect(bridge.cleanup).toHaveBeenCalledWith('P.esp', '000900:A.esm', false);
    expect((screen.getByText('Remove findings') as HTMLButtonElement).disabled).toBe(true);
    expect(edit).not.toHaveBeenCalled();
  });

  it('removes through the edit runner and shows the previs line the edit caused', async () => {
    bridge.cleanup.mockResolvedValueOnce(found).mockResolvedValueOnce({ ...found, apply: true, removed: { duplicates: 1, identicalOverrides: 2 } });
    bridge.impact.mockResolvedValueOnce(impact([])).mockResolvedValueOnce(impact([{ cell: '000900:A.esm', certainty: 'may', edited: 3, neighbour: false, reasons: [] }]));
    const { edit, log } = setup();
    fireEvent.click(screen.getByText('Check this cell'));
    await screen.findByText('1 duplicate reference, 2 overrides identical to the master.');
    fireEvent.click(screen.getByText('Remove findings'));
    await screen.findByText('Previs: this plugin may lose previs in 000900:A.esm.');
    expect(edit).toHaveBeenCalledOnce();
    expect(bridge.cleanup).toHaveBeenLastCalledWith('P.esp', '000900:A.esm', true);
    expect(log).toHaveBeenCalledWith('• removed 1 duplicate references and 2 identical overrides');
  });

  it('asks for a patch plugin instead of calling the bridge', async () => {
    setup('');
    fireEvent.click(screen.getByText('Check this cell'));
    await waitFor(() => expect(screen.getByText('Load a cell and choose the patch plugin first.')).toBeTruthy());
    expect(bridge.cleanup).not.toHaveBeenCalled();
  });

  it('drops the report when the cell changes so a stale report cannot be applied to the new cell', async () => {
    bridge.cleanup.mockResolvedValue(found);
    bridge.impact.mockResolvedValue(impact([]));
    const edit: EditRunner = vi.fn(async () => true);
    const view = render(<CleanupSection plugin="P.esp" cellKey="000900:A.esm" edit={edit} appendLog={vi.fn()} />);
    fireEvent.click(screen.getByText('Check this cell'));
    await screen.findByText('1 duplicate reference, 2 overrides identical to the master.');
    view.rerender(<CleanupSection plugin="P.esp" cellKey="000901:A.esm" edit={edit} appendLog={vi.fn()} />);
    await waitFor(() => expect(screen.queryByText('1 duplicate reference, 2 overrides identical to the master.')).toBeNull());
    expect((screen.getByText('Remove findings') as HTMLButtonElement).disabled).toBe(true);
  });
});

describe('excess references', () => {
  const plan = (keys: string[], removed?: number) => JSON.stringify({
    plugin: 'P.esp', cell: '000900:A.esm', mode: 'excess',
    entries: keys.map(formKey => ({ formKey, keptFormKey: null, reason: 'excess' })),
    counts: { total: keys.length, duplicate: 0, duplicateOfSpecial: 0, excess: keys.length },
    ...(removed === undefined ? {} : { removed }),
  });

  it('summarises the plan and keeps only excess entries', () => {
    const parsed = parseExcessPlan(plan(['000300:P.esp']));
    expect(parsed.counts.excess).toBe(1);
    expect(excessSummary(parsed, 2)).toBe('1 reference past the first 2 would be removed.');
    expect(excessSummary(parseExcessPlan(plan([])), 2)).toBe('No references past the first 2.');
  });

  it('plans with the chosen limit, then removes through the edit runner on the patch plugin', async () => {
    const planCleanup = vi.fn(async () => plan(['000300:P.esp', '000301:P.esp']));
    const applyCleanup = vi.fn(async () => plan(['000300:P.esp', '000301:P.esp'], 2));
    const host = { PlanCellCleanup: planCleanup, ApplyCellCleanup: applyCleanup } as unknown as CellHost;
    bridge.impact.mockResolvedValue(impact([]));
    const edit: EditRunner = vi.fn(async (_l, _f, act) => { await act(host, 'P.esp'); return true; });
    const log = vi.fn();
    render(<CleanupSection cellHost={host} plugin="P.esp" cellKey="000900:A.esm" edit={edit} appendLog={log} />);
    expect((screen.getByText('Remove excess') as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Keep at most'), { target: { value: '2' } });
    fireEvent.click(screen.getByText('Check excess'));
    await screen.findByText('2 references past the first 2 would be removed.');
    expect(planCleanup).toHaveBeenCalledWith('000900:A.esm', 'P.esp', 'excess', 2, false);
    expect(screen.getByText('000301:P.esp')).toBeTruthy();
    expect(edit).not.toHaveBeenCalled();

    fireEvent.click(screen.getByText('Remove excess'));
    await waitFor(() => expect(log).toHaveBeenCalledWith('• removed 2 references past the first 2'));
    expect(applyCleanup).toHaveBeenCalledWith('000900:A.esm', 'P.esp', 'excess', 2, false);
    await waitFor(() => expect(screen.queryByText('2 references past the first 2 would be removed.')).toBeNull());
  });

  it('refuses a limit that is not a whole number and drops the plan when the limit changes', async () => {
    const planCleanup = vi.fn(async () => plan(['000300:P.esp']));
    const host = { PlanCellCleanup: planCleanup } as unknown as CellHost;
    bridge.impact.mockResolvedValue(impact([]));
    render(<CleanupSection cellHost={host} plugin="P.esp" cellKey="000900:A.esm" edit={vi.fn(async () => true)} appendLog={vi.fn()} />);
    fireEvent.change(screen.getByLabelText('Keep at most'), { target: { value: '1.5' } });
    expect((screen.getByText('Check excess') as HTMLButtonElement).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Keep at most'), { target: { value: '1' } });
    fireEvent.click(screen.getByText('Check excess'));
    await screen.findByText('1 reference past the first 1 would be removed.');
    fireEvent.change(screen.getByLabelText('Keep at most'), { target: { value: '3' } });
    expect(screen.queryByText('1 reference past the first 1 would be removed.')).toBeNull();
    expect((screen.getByText('Remove excess') as HTMLButtonElement).disabled).toBe(true);
  });
});

describe('live previs warning', () => {
  it('checks again after every edit revision and keeps a stale answer out', async () => {
    let release: (value: PrevisImpactResult) => void = () => {};
    bridge.impact
      .mockImplementationOnce(() => new Promise(resolve => { release = resolve as typeof release; }))
      .mockResolvedValueOnce(impact([{ cell: '000900:A.esm', certainty: 'loses', edited: 1, neighbour: false, reasons: [] }]));
    const view = renderHook(({ revision }) => usePrevisWarning('P.esp', '000900:A.esm', revision), { initialProps: { revision: 0 } });
    view.rerender({ revision: 1 });
    await waitFor(() => expect(view.result.current).toBe('Previs: this plugin loses previs in 000900:A.esm.'));
    release(impact([]));
    await Promise.resolve();
    expect(view.result.current).toBe('Previs: this plugin loses previs in 000900:A.esm.');
    expect(bridge.impact).toHaveBeenCalledTimes(2);
    expect(bridge.impact).toHaveBeenLastCalledWith('P.esp', '000900:A.esm');
  });

  it('asks nothing without a patch plugin and shows the warning beside the patch picker', () => {
    const view = renderHook(() => usePrevisWarning(undefined, '000900:A.esm', 3));
    expect(view.result.current).toBeNull();
    expect(bridge.impact).not.toHaveBeenCalled();
    render(<CellPatchPicker patch="P.esp" warning="Previs: this plugin may lose previs in A." onChoose={vi.fn()} />);
    expect(screen.getByRole('status').textContent).toBe('Previs: this plugin may lose previs in A.');
  });
});

import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../../core/backend';
import { DialogProvider } from '../../core/dialogs';
import DetailRail from '../../shell/DetailRail';
import RecordView from './RecordViewHarness';
import { jumpToRecordTarget, toggleHiddenPlugin } from './inspectorBus';
import { emitPluginChanged } from '../plugin/pluginChangedBus';

const pickPlugin = vi.hoisted(() => vi.fn());
vi.mock('../../core/useDialogs', async importOriginal => {
  const original = await importOriginal<typeof import('../../core/useDialogs')>();
  return { ...original, useDialogs: () => ({ ...original.useDialogs(), pickPlugin }) };
});

const row = (Field: string, Values: string[], extra: Partial<ConflictFieldRow> = {}): ConflictFieldRow => ({
  Field, Group: 'Semantic', DisplayLabel: Field, GroupLabel: '', Level: 0, Values,
  Differs: Values.some(v => v !== Values[0]), Statuses: [], Severity: 'conflict', Kind: 'Value',
  IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
  Editable: [false, true], ...extra,
});

const matrix: ConflictMatrix = {
  FormKey: '000800:Master.esm', EditorID: 'TestRaider', Type: 'NPC_', Winner: 'Patch.esp',
  Plugins: ['Master.esm', 'Patch.esp'], Level: 'conflict', Rows: [
    row('NPC_\\Full', ['Raider', 'Raider Boss']),
    row('NPC_\\ShortName', ['Bandit', ''], { Editable: [false, false] }),
    row('NPC_\\CalcMinLevel', ['1', '5']),
    row('NPC_\\Description', ['<opaque/localized>', '<opaque/localized>']),
    row('NPC_\\Keywords\\Count', ['2', '2']),
    row('NPC_\\AttackDamage', ['0', '0']),
    row('NPC_\\AttackSpeed', ['0', '0']),
    row('Authoring\\DATA', ['present', 'present']),
  ],
};

const SetField = vi.fn(async () => 'Saved');
const CopyAsOverride = vi.fn(async () => 'Copied');
let backend: Record<string, ReturnType<typeof vi.fn>>;

beforeEach(() => {
  vi.clearAllMocks();
  pickPlugin.mockResolvedValue({ target: 'Fix.esp', extra: '' });
  backend = {
    SetField, CopyAsOverride,
    GetProblems: vi.fn(async () => JSON.stringify([{ Severity: 'error', Description: 'Missing race' }])),
    GetHistory: vi.fn(async () => '[]'),
    GetReferencedBy: vi.fn(async () => '[]'),
    GetDependencies: vi.fn(async () => '[]'),
    GetContainmentPath: vi.fn(async () => '[]'),
    GetEditablePlugins: vi.fn(async () => '["Fix.esp"]'),
    GetRecordDetails: vi.fn(async () => '{}'),
    GetRecordPluginMatrix: vi.fn(async () => '[]'),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend } } });
});

afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

const renderView = (onReload = vi.fn(async () => {})) =>
  render(<DialogProvider><RecordView matrix={matrix} plugin="Patch.esp" onReload={onReload} /></DialogProvider>);
const rowOf = (text: string) => screen.getByText(text).closest('tr') as HTMLElement;
const bar = () => screen.getByRole('group', { name: 'Record status' });

describe('grouped diff view', () => {
  it('shows pretty labels in semantic sections and folds all-empty sections', () => {
    renderView();
    expect(screen.getByText('Identity & Flags')).toBeTruthy();
    expect(screen.getByText('Calc Min Level')).toBeTruthy();
    expect(screen.getByText('Full Name')).toBeTruthy();
    expect(screen.queryByText('present')).toBeNull();
    expect(screen.getByText('Attacks (2 fields · all 0)')).toBeTruthy();
    expect(screen.queryByText('Attack Damage')).toBeNull();
    expect(screen.getByRole('button', { name: 'Hide empty (2)' }).getAttribute('aria-pressed')).toBe('true');
    expect(bar().textContent).toContain('2 Empty Rows Hidden');

    fireEvent.click(screen.getByRole('button', { name: 'Hide empty (2)' }));
    expect(screen.getByText('Attack Damage')).toBeTruthy();
    expect(bar().textContent).toContain('0 Empty Rows Hidden');

    fireEvent.click(screen.getByRole('button', { name: 'Grouped' }));
    expect(screen.queryByText('Identity & Flags')).toBeNull();
    expect(screen.getAllByText('present')).toHaveLength(2);
  });

  it('filters by the pretty label and reveals hidden empty rows while filtering', () => {
    renderView();
    fireEvent.change(screen.getByLabelText('Filter fields'), { target: { value: 'attack speed' } });
    expect(screen.getByText('Attack Speed')).toBeTruthy();
    expect(screen.queryByText('Full Name')).toBeNull();
  });

  it('labels the base and winning columns and locks the read-only one', () => {
    const view = renderView();
    const heads = [...view.container.querySelectorAll('thead th')];
    const master = heads.find(th => th.textContent?.includes('Master.esm'))!;
    const patch = heads.find(th => th.textContent?.includes('Patch.esp'))!;
    expect(master.textContent).toContain('Base');
    expect(master.getAttribute('title')).toBe('Master.esm is read-only');
    expect(patch.textContent).toContain('WINNER');
  });
});

describe('blank override and merge gutter', () => {
  it('marks a winning blank and restores the earlier value through SetField', async () => {
    const onReload = vi.fn(async () => {});
    renderView(onReload);
    const cells = within(rowOf('Short Name'));
    expect(cells.getByText('Cleared (Blank Override)')).toBeTruthy();
    expect(bar().textContent).toContain('1 Blank Override');
    fireEvent.click(cells.getByTitle('Restore "Bandit" from Master.esm'));
    await waitFor(() => expect(SetField).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\ShortName', 'Bandit'));
    expect(onReload).toHaveBeenCalledOnce();
  });

  it('copies across the gutter into a writable column only', async () => {
    renderView();
    const level = within(rowOf('Calc Min Level'));
    const intoMaster = level.getByRole('button', { name: 'Copy Patch.esp value into Master.esm' }) as HTMLButtonElement;
    expect(intoMaster.disabled).toBe(true);
    expect(intoMaster.title).toContain('Master.esm is read-only');
    fireEvent.click(level.getByRole('button', { name: 'Copy Master.esm value into Patch.esp' }));
    await waitFor(() => expect(SetField).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\CalcMinLevel', '1'));
  });
});

describe('read-only cells', () => {
  it('explains localized and count rows in the cell tooltip', () => {
    const view = renderView();
    const cell = (label: string) => rowOf(label).querySelectorAll('td.rv-cell')[1] as HTMLElement;
    expect(cell('Description').title).toContain('Localized string');
    expect(cell('Keywords / Count').title).toContain('Derived count');
    expect(view.container.querySelectorAll('.rv-ro .rv-lock').length).toBeGreaterThan(0);
  });

  it('shows a non-blocking notice with a copy as override action for a read-only plugin', async () => {
    renderView();
    fireEvent.doubleClick(screen.getByText('Raider'));
    expect(screen.queryByDisplayValue('Raider')).toBeNull();
    const notice = screen.getByRole('alert');
    expect(notice.textContent).toContain('Master.esm is read-only');
    fireEvent.click(within(notice).getByRole('button', { name: 'Copy as override into patch' }));
    await waitFor(() => expect(CopyAsOverride).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'Fix.esp', false));
    expect(screen.queryByText('Master.esm is read-only', { exact: false })).toBeNull();
  });

  it('edits a writable cell with F2', async () => {
    renderView();
    fireEvent.keyDown(screen.getByText('Raider Boss').closest('td')!, { key: 'F2' });
    const input = screen.getByDisplayValue('Raider Boss');
    fireEvent.change(input, { target: { value: 'Raider Chief' } });
    fireEvent.keyDown(input, { key: 'Enter' });
    await waitFor(() => expect(SetField).toHaveBeenCalledWith('Patch.esp', matrix.FormKey, 'NPC_\\Full', 'Raider Chief'));
  });
});

describe('status bar and lazy tabs', () => {
  it('shows a history scan failure instead of an empty override chain', async () => {
    backend.GetHistory.mockRejectedValue(new Error('history unavailable'));
    renderView();
    fireEvent.click(screen.getByRole('button', { name: /History/ }));
    expect(await screen.findByText(/history unavailable/)).toBeTruthy();
    expect(screen.queryByText('No plugin carries this record.')).toBeNull();
  });

  it('shows a failed dependency scan as unknown, not as a record with no references', async () => {
    backend.GetDependencies.mockRejectedValue(new Error('dependencies unavailable'));
    renderView();
    fireEvent.click(screen.getByRole('button', { name: /Deps/ }));
    expect(await screen.findByText(/dependencies unavailable/)).toBeTruthy();
    expect(screen.getByText(/no answer rather than an empty one/)).toBeTruthy();
    expect(screen.queryByText('This record does not reference anything.')).toBeNull();
  });

  it('refreshes lazy scans after a record switch and an external plugin change', async () => {
    const view = (key: string) => <DialogProvider><RecordView matrix={{ ...matrix, FormKey: key }} plugin="Patch.esp" onReload={async () => {}} /></DialogProvider>;
    const { rerender } = render(view(matrix.FormKey));
    fireEvent.click(screen.getByRole('button', { name: /References/ }));
    await waitFor(() => expect(backend.GetReferencedBy).toHaveBeenCalledTimes(1));
    fireEvent.click(screen.getByRole('button', { name: /Deps/ }));
    await waitFor(() => expect(backend.GetDependencies).toHaveBeenCalledTimes(1));
    rerender(view('000801:Master.esm'));
    rerender(view(matrix.FormKey));
    await waitFor(() => expect(backend.GetDependencies).toHaveBeenCalledTimes(3));
    fireEvent.click(screen.getByRole('button', { name: /References/ }));
    await waitFor(() => expect(backend.GetReferencedBy).toHaveBeenCalledTimes(2));
    act(() => emitPluginChanged({ Type: 'PluginChanged', Target: '', Method: 'write', Plugin: 'Patch.esp' }));
    await waitFor(() => expect(backend.GetReferencedBy).toHaveBeenCalledTimes(3));
    fireEvent.click(screen.getByRole('button', { name: /Deps/ }));
    await waitFor(() => expect(backend.GetDependencies).toHaveBeenCalledTimes(4));
  });
  it('counts conflicts consistently and toggles the problems drawer', async () => {
    renderView();
    expect(screen.getByRole('button', { name: /^Conflicts/ }).textContent).toBe('Conflicts2');
    expect(bar().textContent).toContain('2 Conflicts');
    const errors = await screen.findByRole('button', { name: /1 Error/ });
    expect(screen.queryByText('Missing race')).toBeNull();
    fireEvent.click(errors);
    expect(errors.getAttribute('aria-expanded')).toBe('true');
    expect(await screen.findByText('Missing race')).toBeTruthy();
  });

  it('loads references and dependencies only when their tab opens and caches them', async () => {
    backend.GetReferencedBy.mockResolvedValue(JSON.stringify([{ FormKey: '000900:Master.esm', EditorID: 'RaiderCamp', Type: 'CELL', Plugin: 'Master.esm' }]));
    renderView();
    await waitFor(() => expect(backend.GetHistory).toHaveBeenCalledWith(matrix.FormKey));
    expect(backend.GetProblems).toHaveBeenCalledWith(matrix.FormKey);
    expect(backend.GetReferencedBy).not.toHaveBeenCalled();
    expect(backend.GetDependencies).not.toHaveBeenCalled();

    fireEvent.click(screen.getByRole('button', { name: /References/ }));
    expect(await screen.findByText('RaiderCamp', { exact: false })).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Diff View' }));
    fireEvent.click(screen.getByRole('button', { name: /References/ }));
    await screen.findByText('RaiderCamp', { exact: false });
    expect(backend.GetReferencedBy).toHaveBeenCalledTimes(1);
    expect(backend.GetDependencies).not.toHaveBeenCalled();

    fireEvent.click(screen.getByRole('button', { name: /Deps/ }));
    await waitFor(() => expect(backend.GetDependencies).toHaveBeenCalledTimes(1));
  });
});

describe('record inspector bus', () => {
  it('jumps to a field inside a folded section and flashes it', () => {
    renderView();
    expect(screen.queryByText('Attack Speed')).toBeNull();
    act(() => jumpToRecordTarget('field:NPC_\\AttackSpeed'));
    expect(rowOf('Attack Speed').className).toContain('rv-row-flash');
  });

  it('jumps to a field under a folded parent row', () => {
    const nested = { ...matrix, Rows: [
      row('NPC_\\Items', ['', ''], { HasChildren: true, IsSummary: true, Differs: false }),
      row('NPC_\\Items\\Quantity', ['1', '4'], { Level: 1 }),
    ] };
    render(<DialogProvider><RecordView matrix={nested} plugin="Patch.esp" onReload={async () => {}} /></DialogProvider>);
    expect(screen.queryByText('Items / Quantity')).toBeNull();
    act(() => jumpToRecordTarget('field:NPC_\\Items\\Quantity'));
    expect(rowOf('Items / Quantity').className).toContain('rv-row-flash');
  });

  it('keeps writes on the real plugin index when a middle column is hidden, per record', async () => {
    const three = { ...matrix, Winner: 'Fix.esp', Plugins: ['Master.esm', 'Patch.esp', 'Fix.esp'], Rows: [
      row('NPC_\\CalcMinLevel', ['1', '5', '9'], { Editable: [false, true, true] }),
    ] };
    const view = (m: ConflictMatrix) =>
      <DialogProvider><RecordView matrix={m} plugin="Fix.esp" onReload={async () => {}} /></DialogProvider>;
    const { container, rerender } = render(view(three));
    act(() => toggleHiddenPlugin(three.FormKey, 'Master.esm'));
    expect(container.querySelector('thead')?.textContent).not.toContain('Master.esm');
    fireEvent.click(within(rowOf('Calc Min Level')).getByRole('button', { name: 'Copy Fix.esp value into Patch.esp' }));
    await waitFor(() => expect(SetField).toHaveBeenCalledWith('Patch.esp', three.FormKey, 'NPC_\\CalcMinLevel', '9'));
    rerender(view({ ...three, FormKey: '000801:Master.esm' }));
    expect(container.querySelector('thead')?.textContent).toContain('Master.esm');
    act(() => toggleHiddenPlugin(three.FormKey, 'Master.esm'));
  });

  it('reports the same conflict count as the inspector in Raw / Advanced view', async () => {
    const withRaw = { ...matrix, Rows: [...matrix.Rows, row('DATA', ['00 01', '00 02'], { Group: 'Raw' })] };
    render(<DialogProvider>
      <RecordView matrix={withRaw} plugin="Patch.esp" onReload={async () => {}} />
      <DetailRail matrix={withRaw} />
    </DialogProvider>);
    fireEvent.click(screen.getByRole('button', { name: 'Raw / Advanced' }));
    expect(screen.getByRole('button', { name: /^Conflicts/ }).textContent).toBe('Conflicts2');
    expect((await screen.findByRole('button', { name: /Conflicts:/ })).textContent).toBe('2 Conflicts: 2 Values · 0 FormIDs');
  });
});

it('drops a reference scan that resolves after a write and fetches again', async () => {
  let resolveStale!: (raw: string) => void;
  backend.GetReferencedBy
    .mockImplementationOnce(() => new Promise<string>(r => { resolveStale = r; }))
    .mockResolvedValue(JSON.stringify([{ FormKey: '000902:Master.esm', EditorID: 'FreshRef', Type: 'CELL', Plugin: 'Master.esm' }]));
  renderView();
  fireEvent.click(screen.getByRole('button', { name: /References/ }));
  await waitFor(() => expect(backend.GetReferencedBy).toHaveBeenCalledTimes(1));
  fireEvent.click(screen.getByRole('button', { name: 'Diff View' }));
  fireEvent.click(within(rowOf('Short Name')).getByTitle('Restore "Bandit" from Master.esm'));
  await waitFor(() => expect(SetField).toHaveBeenCalled());
  await act(async () => resolveStale(JSON.stringify([{ FormKey: '000901:Master.esm', EditorID: 'StaleRef', Type: 'CELL', Plugin: 'Master.esm' }])));
  fireEvent.click(screen.getByRole('button', { name: /References/ }));
  expect(await screen.findByText('FreshRef', { exact: false })).toBeTruthy();
  expect(screen.queryByText('StaleRef', { exact: false })).toBeNull();
  expect(backend.GetReferencedBy).toHaveBeenCalledTimes(2);
});

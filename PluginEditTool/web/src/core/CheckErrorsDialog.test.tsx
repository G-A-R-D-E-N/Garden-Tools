import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import CheckErrorsDialog from './CheckErrorsDialog';
import { formatCheckRows, type CheckRow } from './checkErrors';

afterEach(cleanup);

const row = (extra: Partial<CheckRow>): CheckRow => ({
  Code: 'unresolved_link', Detail: '', Severity: 'error', Plugin: 'Patch.esp', FormKey: '000800:Patch.esp',
  Subrecord: 'KWDA', Target: '', Message: 'missing keyword', ...extra,
});

const rows = [
  row({}),
  row({ Code: 'perk_rank_exceeds', Severity: 'warning', FormKey: '000801:Patch.esp', Subrecord: 'PRKE', Message: 'Rank 3 is greater than Num Ranks [2]' }),
  row({ Code: 'results_truncated', Severity: 'warning', FormKey: '', Subrecord: '', Message: 'finding limit 2 reached; results truncated' }),
];

describe('CheckErrorsDialog', () => {
  it('lists every finding with counts, filters by severity and text, and shows the truncation notice', async () => {
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => rows }} />);
    expect(await screen.findByText(/1 error\(s\), 1 warning\(s\)\./)).toBeTruthy();
    expect(screen.getByText(/results truncated/)).toBeTruthy();
    expect(screen.getAllByRole('listitem')).toHaveLength(2);

    fireEvent.change(screen.getByLabelText('Severity'), { target: { value: 'warning' } });
    expect(screen.getAllByRole('listitem')).toHaveLength(1);
    expect(screen.getByText(/Rank 3 is greater/)).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Severity'), { target: { value: 'all' } });
    fireEvent.change(screen.getByLabelText('Filter findings'), { target: { value: 'keyword' } });
    expect(screen.getAllByRole('listitem')).toHaveLength(1);
    expect(screen.getByText(/missing keyword/)).toBeTruthy();
  });

  it('says so when nothing is found', async () => {
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => [] }} />);
    expect(await screen.findByText('No errors found.')).toBeTruthy();
  });

  it('runs again for the record and for the record type when the scope changes', async () => {
    const run = vi.fn(async () => rows);
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', record: { formKey: '000800:Patch.esp', type: 'KYWD' }, run }} />);
    await waitFor(() => expect(run).toHaveBeenLastCalledWith({}));
    fireEvent.change(screen.getByLabelText('Scope'), { target: { value: 'record' } });
    await waitFor(() => expect(run).toHaveBeenLastCalledWith({ formKey: '000800:Patch.esp' }));
    fireEvent.change(screen.getByLabelText('Scope'), { target: { value: 'group' } });
    await waitFor(() => expect(run).toHaveBeenLastCalledWith({ signature: 'KYWD' }));
  });

  it('opens the record of a finding and reports a failed check', async () => {
    const onOpenRecord = vi.fn();
    const { unmount } = render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => rows, onOpenRecord }} />);
    fireEvent.click(await screen.findByText('000801:Patch.esp'));
    expect(onOpenRecord).toHaveBeenCalledWith('000801:Patch.esp', 'Patch.esp');
    unmount();
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => { throw new Error('plugin not loaded'); } }} />);
    expect(await screen.findByText(/Check failed: plugin not loaded/)).toBeTruthy();
  });

  it('marks the shown non-persistent targets persistent once each and checks again', async () => {
    const stale = [
      row({ Code: 'non_persistent_target', Subrecord: 'XLKR', Target: '000900:Base.esm', Message: 'XLKR target 000900:Base.esm is not persistent' }),
      row({ Code: 'non_persistent_target', FormKey: '000801:Patch.esp', Subrecord: 'XESP', Target: '000900:Base.esm', Message: 'XESP target 000900:Base.esm is not persistent' }),
      row({ Code: 'non_persistent_target', FormKey: '000802:Patch.esp', Subrecord: 'XTEL', Target: '000901:Base.esm', Message: 'XTEL target 000901:Base.esm is not persistent' }),
    ];
    const run = vi.fn().mockResolvedValueOnce(stale).mockResolvedValue([]);
    const makePersistent = vi.fn(async () => '2 reference(s) marked Persistent in Patch.esp.');
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run, makePersistent }} />);
    fireEvent.click(await screen.findByText('Make 2 target(s) persistent'));
    expect(makePersistent).toHaveBeenCalledWith(['000900:Base.esm', '000901:Base.esm']);
    expect(await screen.findByText('2 reference(s) marked Persistent in Patch.esp.')).toBeTruthy();
    expect(await screen.findByText('No errors found.')).toBeTruthy();
    expect(run).toHaveBeenCalledTimes(2);
    expect(screen.queryByText(/target\(s\) persistent/)).toBeNull();
  });

  it('limits the fix to the findings the filter shows and reports a failed fix', async () => {
    const stale = [
      row({ Code: 'non_persistent_target', Subrecord: 'XLKR', Target: '000900:Base.esm', Message: 'XLKR target is not persistent' }),
      row({ Code: 'non_persistent_target', Subrecord: 'XTEL', Target: '000901:Base.esm', Message: 'XTEL target is not persistent' }),
    ];
    const makePersistent = vi.fn(async () => { throw new Error('PlacedReferenceDeleted'); });
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => stale, makePersistent }} />);
    await screen.findByText('Make 2 target(s) persistent');
    fireEvent.change(screen.getByLabelText('Filter findings'), { target: { value: 'XTEL' } });
    fireEvent.click(screen.getByText('Make 1 target(s) persistent'));
    expect(makePersistent).toHaveBeenCalledWith(['000901:Base.esm']);
    expect(await screen.findByText('Make persistent failed: PlacedReferenceDeleted')).toBeTruthy();
  });

  it('offers no fix without a fixer or without non-persistent targets', async () => {
    const stale = [row({ Code: 'non_persistent_target', Target: '000900:Base.esm' })];
    const { unmount } = render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Base.esm', run: async () => stale }} />);
    await screen.findByText(/1 error\(s\)/);
    expect(screen.queryByText(/target\(s\) persistent/)).toBeNull();
    unmount();
    render(<CheckErrorsDialog onClose={() => {}} req={{ plugin: 'Patch.esp', run: async () => rows, makePersistent: vi.fn() }} />);
    await screen.findByText(/1 error\(s\)/);
    expect(screen.queryByText(/target\(s\) persistent/)).toBeNull();
  });

  it('formats rows like xEdit: the record, then an indented subrecord and message', () => {
    expect(formatCheckRows([row({}), row({ Detail: 'd' })])).toBe(
      '000800:Patch.esp\n    KWDA -> error unresolved_link: missing keyword\n    KWDA -> error unresolved_link (d): missing keyword');
  });
});

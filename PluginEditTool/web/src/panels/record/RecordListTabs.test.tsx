import { cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import { type RefByEntry } from '../../core/backend';
import { ReferencesTab } from './RecordListTabs';
import { groupUseInfo, refCount } from './useInfoGroups';

describe('RecordListTabs', () => {
  afterEach(cleanup);

  const entry = (patch: Partial<RefByEntry>): RefByEntry => ({
    Plugin: 'Mod.esp', FormKey: '000800:Mod.esp', EditorID: 'Thing', Type: 'MISC', ...patch,
  });

  describe('ReferencesTab (Use Info)', () => {
    it('groups references by kind with counts and shows how many placed refs each cell holds', () => {
      render(<ReferencesTab onOpenRecord={undefined} error={undefined} refBy={[
        entry({ Kind: 'Cell', Type: 'CELL', EditorID: 'GoodneighborMain', Refs: 4 }),
        entry({ Kind: 'Quest', Type: 'QUST', EditorID: 'MQ101' }),
        entry({ Kind: 'LeveledList', Type: 'LVLI', EditorID: 'LL_Loot' }),
        entry({ Kind: 'Script', Type: 'NPC_', EditorID: 'Codsworth' }),
      ]} />);
      expect(screen.getByText('7 references in 4 records')).toBeTruthy();
      const cells = screen.getByRole('region', { name: 'Cells' });
      expect(within(cells).getByText('Cells (4)')).toBeTruthy();
      expect(within(cells).getByText('4 refs')).toBeTruthy();
      for (const label of ['Quests', 'Leveled lists', 'Scripts']) expect(screen.getByRole('region', { name: label })).toBeTruthy();
      expect(screen.queryByRole('region', { name: 'Other records' })).toBeNull();
    });

    it('opens the clicked record in its own plugin', () => {
      const open = vi.fn();
      render(<ReferencesTab error={undefined} onOpenRecord={open} refBy={[
        entry({ Kind: 'Quest', Type: 'QUST', EditorID: 'MQ101', FormKey: '000801:Quests.esm', Plugin: 'Quests.esm' }),
      ]} />);
      fireEvent.click(screen.getByText('MQ101'));
      expect(open).toHaveBeenCalledWith('000801:Quests.esm', 'Quests.esm');
    });

    it('keeps listing every reference under Other when the host sends no kind', () => {
      render(<ReferencesTab onOpenRecord={undefined} error={undefined} refBy={[entry({}), entry({ FormKey: '000802:Mod.esp', EditorID: 'Second' })]} />);
      expect(screen.getByText('Other records (2)')).toBeTruthy();
      expect(screen.getByText('2 references in 2 records')).toBeTruthy();
    });

    it('still says nothing references the record, and refuses to call a failed scan empty', () => {
      const { rerender } = render(<ReferencesTab refBy={[]} error={undefined} onOpenRecord={undefined} />);
      expect(screen.getByText('Nothing in the load order references this record.')).toBeTruthy();
      rerender(<ReferencesTab refBy={[]} error="boom" onOpenRecord={undefined} />);
      expect(screen.getByText(/no answer at all/)).toBeTruthy();
    });
  });
});

describe('useInfoGroups', () => {
  const row = (patch: Partial<RefByEntry>): RefByEntry => ({ Plugin: 'A.esp', FormKey: '000800:A.esp', EditorID: '', Type: 'MISC', ...patch });

  describe('groupUseInfo', () => {
    it('orders groups Cells, Quests, Leveled lists, Scripts, Other and drops empty ones', () => {
      const groups = groupUseInfo([
        row({ Kind: 'Other' }), row({ Kind: 'Script' }), row({ Kind: 'Cell', Refs: 3 }), row({ Kind: 'Quest' }),
      ]);
      expect(groups.map(g => g.label)).toEqual(['Cells', 'Quests', 'Scripts', 'Other records']);
    });

    it('sums reference counts per group and counts a row without Refs as one', () => {
      const [cells] = groupUseInfo([row({ Kind: 'Cell', Refs: 3 }), row({ Kind: 'Cell', Refs: 2 })]);
      expect(cells.total).toBe(5);
      expect(refCount(row({}))).toBe(1);
    });

    it('puts rows from a host that sends no Kind under Other so nothing disappears', () => {
      const groups = groupUseInfo([row({}), row({ FormKey: '000801:A.esp' })]);
      expect(groups).toHaveLength(1);
      expect(groups[0].kind).toBe('Other');
      expect(groups[0].entries).toHaveLength(2);
    });
  });
});

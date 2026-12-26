import { describe, expect, it } from 'vitest';
import { countLabel } from '../panels/cell/cellBrowserModel';
import { adaptCellList } from './rpcCompatCells';

const reply = (matchedCount: number) => ({
  totalCount: 9,
  matchedCount,
  cells: [{ plugin: 'Fallout4.esm', formId: '0000DD6B', editorId: 'Vault111', isInterior: true }],
  worldspaces: [],
});

describe('cell list counts', () => {
  it('marks a list the row limit cut short, so counts are labelled as floors', () => {
    expect(JSON.parse(adaptCellList(reply(9), null)!).partial).toBe(true);
    expect(JSON.parse(adaptCellList(reply(1), null)!).partial).toBe(false);
    expect(countLabel(3, true)).toBe(' (3+)');
    expect(countLabel(0, true)).toBe('');
    expect(countLabel(0, false)).toBe(' (0)');
  });
});

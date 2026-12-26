import { beforeEach, describe, expect, it } from 'vitest';
import {
  NAV_CAP, emptyHistory, forget, ownerPlugin, readBookmarks, step, visit, writeBookmark, type NavEntry,
} from './recordNav';

const e = (n: number): NavEntry => ({ formKey: `${String(n).padStart(6, '0')}:Fallout4.esm`, title: `R${n}`, plugin: 'Fallout4.esm' });

beforeEach(() => localStorage.clear());

describe('record history', () => {
  it('forgets a missing record and keeps the cursor on the record still shown', () => {
    const h = { ...visit(visit(visit(emptyHistory, e(1)), e(2)), e(3)), index: 1 };
    const next = forget(h, e(2).formKey, e(3).formKey);
    expect(next.entries.map(x => x.title)).toEqual(['R1', 'R3']);
    expect(next.index).toBe(1);
    expect(forget(h, e(9).formKey, e(2).formKey).entries).toHaveLength(3);
  });

  it('pushes new records and ignores a repeat of the current one', () => {
    let h = visit(emptyHistory, e(1));
    h = visit(h, e(2));
    expect(visit(h, e(2))).toBe(h);
    expect(h.entries.map(x => x.title)).toEqual(['R1', 'R2']);
    expect(h.index).toBe(1);
  });

  it('steps back and forward and stops at both ends', () => {
    let h = visit(visit(emptyHistory, e(1)), e(2));
    expect(step(h, 1)).toBeNull();
    h = step(h, -1)!;
    expect(h.index).toBe(0);
    expect(step(h, -1)).toBeNull();
    expect(step(h, 1)!.index).toBe(1);
  });

  it('drops the forward list when a new record is visited after going back', () => {
    let h = visit(visit(visit(emptyHistory, e(1)), e(2)), e(3));
    h = step(step(h, -1)!, -1)!;
    h = visit(h, e(9));
    expect(h.entries.map(x => x.title)).toEqual(['R1', 'R9']);
    expect(h.index).toBe(1);
  });

  it('caps the list and keeps the newest entries (regression: unbounded history)', () => {
    let h = emptyHistory;
    for (let i = 1; i <= NAV_CAP + 10; i++) h = visit(h, e(i));
    expect(h.entries).toHaveLength(NAV_CAP);
    expect(h.entries[h.index].title).toBe(`R${NAV_CAP + 10}`);
    expect(h.entries[0].title).toBe('R11');
  });
});

describe('bookmarks', () => {
  it('reads five empty slots by default', () => {
    expect(readBookmarks('p')).toEqual([null, null, null, null, null]);
  });

  it('keeps slots per profile', () => {
    writeBookmark('A', 2, e(1));
    writeBookmark('B', 2, e(2));
    expect(readBookmarks('A')[2]).toEqual(e(1));
    expect(readBookmarks('B')[2]).toEqual(e(2));
    expect(readBookmarks(undefined)[2]).toBeNull();
  });

  it('treats corrupt storage as empty', () => {
    localStorage.setItem('fo4ide.bookmarks.p', '{not json');
    expect(readBookmarks('p')).toEqual([null, null, null, null, null]);
    localStorage.setItem('fo4ide.bookmarks.p', JSON.stringify([{ formKey: 5 }, e(1)]));
    expect(readBookmarks('p')).toEqual([null, e(1), null, null, null]);
  });

  it('reads the owning plugin from a form key', () => {
    expect(ownerPlugin('000ABC:Fallout4.esm')).toBe('Fallout4.esm');
  });
});

it('keeps a second override of the same record as its own history step', () => {
  const first: NavEntry = { formKey: '000001:Fallout4.esm', title: 'R', plugin: 'Fallout4.esm' };
  const h = visit(visit(emptyHistory, first), { ...first, plugin: 'Patch.esp' });
  expect(h.entries.map(e => e.plugin)).toEqual(['Fallout4.esm', 'Patch.esp']);
  expect(visit(h, { ...first, plugin: 'patch.esp' })).toBe(h);
});

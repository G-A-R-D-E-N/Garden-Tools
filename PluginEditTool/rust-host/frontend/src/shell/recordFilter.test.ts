import { describe, expect, it } from 'vitest';
import {
  cleaningFilter, conflictsOnlyFilter, emptyFilter, filterArgs, isFilterEmpty, parseFilterSpec, parseSignatures,
  signaturesValid, toggled,
} from './recordFilter';

describe('recordFilter', () => {
  it('treats the default filter as empty and any criterion as non-empty', () => {
    expect(isFilterEmpty(emptyFilter())).toBe(true);
    expect(isFilterEmpty({ ...emptyFilter(), text: '  ' })).toBe(true);
    for (const patch of [{ text: 'a' }, { signatures: 'NPC_' }, { plugin: 'A.esp' }, { categories: ['conflict'] },
      { roles: ['wins'] }, { deleted: true }, { itm: true }, { flags: ['injected'] }, { bases: 'STAT' }]) {
      expect(isFilterEmpty({ ...emptyFilter(), ...patch })).toBe(false);
    }
  });

  it('splits and upper-cases signatures and flags tokens that are not four characters', () => {
    expect(parseSignatures(' npc_, weap  MISC ')).toEqual(['NPC_', 'WEAP', 'MISC']);
    expect(signaturesValid('')).toBe(true);
    expect(signaturesValid('npc_,weap')).toBe(true);
    expect(signaturesValid('NPC')).toBe(false);
  });

  it('builds the positional SearchRecords arguments', () => {
    const args = filterArgs({ signatures: 'npc_, weap', text: ' bow ', plugin: 'A.esp', categories: ['conflict', 'critical'],
      roles: ['wins', 'loses'], deleted: true, itm: false, flags: ['persistent', 'injected'], bases: 'stat door' }, 500);
    expect(args).toEqual(['bow', 'NPC_,WEAP', '', '', '', '', '', 'conflict,critical', 500, 'en', false, 'wins,loses',
      'A.esp', true, false, 500, 'persistent,injected', 'STAT,DOOR']);
  });

  it('passes the chosen strings language instead of English', () => {
    localStorage.setItem('localization.language', 'de');
    expect(filterArgs(emptyFilter())[9]).toBe('de');
    localStorage.removeItem('localization.language');
  });

  it('presets match the xEdit conflict and cleaning filters', () => {
    expect(conflictsOnlyFilter().roles).toEqual(['identical_to_master_wins', 'wins', 'loses']);
    expect(cleaningFilter()).toMatchObject({ deleted: true, itm: true, roles: [], categories: [] });
  });

  it('toggles list membership', () => {
    expect(toggled(['a'], 'b')).toEqual(['a', 'b']);
    expect(toggled(['a', 'b'], 'a')).toEqual(['b']);
  });

  describe('parseFilterSpec', () => {
    it('reads every criterion, as the command line spells them', () => {
      const { filter } = parseFilterSpec('signature=npc_, weap; text= Raider ;plugin=A.esp;category=Conflict,critical;role=wins;deleted;itm=false');
      expect(filter).toEqual({
        signatures: 'NPC_, WEAP', text: 'Raider', plugin: 'A.esp', categories: ['conflict', 'critical'], roles: ['wins'],
        deleted: true, itm: false, flags: [], bases: '',
      });
      expect(filterArgs(filter!)[1]).toBe('NPC_,WEAP');
    });

    it('expands the presets and appends repeated lists', () => {
      expect(parseFilterSpec('preset=conflicts').filter).toEqual(conflictsOnlyFilter());
      expect(parseFilterSpec('preset=cleaning').filter).toEqual(cleaningFilter());
      expect(parseFilterSpec('sig=CELL;sig=REFR;role=loses;role=wins').filter)
        .toMatchObject({ signatures: 'CELL, REFR', roles: ['loses', 'wins'] });
      expect(parseFilterSpec('base=stat;flag=Injected,persistent;base=DOOR').filter)
        .toMatchObject({ bases: 'STAT, DOOR', flags: ['injected', 'persistent'], signatures: '' });
    });

    it.each(['', ' ; ', 'signature=NPC', 'color=red', 'category=nope', 'role=winner', 'preset=all', 'deleted=maybe', 'NPC_',
      'flag=glowing', 'base=STA'])(
      'rejects %j', spec => {
        const result = parseFilterSpec(spec);
        expect(result.filter).toBeUndefined();
        expect(result.error).toMatch(/^InvalidFilter/);
      });
  });
});

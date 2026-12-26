import { describe, expect, it } from 'vitest';
import { pluginNameOf } from '../core/pluginNames';

describe('plugin name lookup from host entries', () => {
  it('reads the Key property of host plugin objects', () => {
    expect(pluginNameOf({ Key: 'Fallout4.esm', Extra: 1 })).toBe('Fallout4.esm');
    expect(pluginNameOf({ Key: 'Patch.esp' })).toBe('Patch.esp');
    expect(pluginNameOf({ Key: 42 })).toBe('42');
  });

  it('accepts bare strings and treats missing keys as an empty name', () => {
    expect(pluginNameOf('Mod.esp')).toBe('Mod.esp');
    expect(pluginNameOf({ Value: 'other' })).toBe('');
    expect(pluginNameOf({})).toBe('');
    expect(pluginNameOf(null)).toBe('');
    expect(pluginNameOf(undefined)).toBe('');
  });

  it('maps a mixed host plugin list without dropping bare string names', () => {
    const entries: unknown[] = ['Fallout4.esm', { Key: 'DLC.esm' }, {}, 'Mod.esp'];
    const names = entries.map(pluginNameOf);
    expect(names).toEqual(['Fallout4.esm', 'DLC.esm', '', 'Mod.esp']);
    expect(names).toHaveLength(4);
    expect(names[3]).toBe('Mod.esp');
  });
});

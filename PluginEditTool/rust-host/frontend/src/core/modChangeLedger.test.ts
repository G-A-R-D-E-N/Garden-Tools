import { afterEach, describe, expect, it } from 'vitest';
import {
  clearModChanges,
  getModChanges,
  inferChangeCategory,
  inferRelativeDataPath,
  markPluginSavedInLedger,
  recordModChange,
  removeModChange,
  setModChangeIncluded,
} from './modChangeLedger';

afterEach(() => {
  clearModChanges();
  localStorage.clear();
});

describe('modChangeLedger', () => {
  it('infers clean Fallout 4 Data-relative paths and categories', () => {
    expect(inferRelativeDataPath('E:\\MO2\\mods\\MyMod\\Data\\Meshes\\Actors\\Character\\Behaviors\\Test.hkx'))
      .toBe('Meshes\\Actors\\Character\\Behaviors\\Test.hkx');
    expect(inferRelativeDataPath('C:\\Work\\Textures\\MyMod\\Armor_d.dds'))
      .toBe('Textures\\MyMod\\Armor_d.dds');
    expect(inferChangeCategory('Test.hkx')).toBe('animation');
    expect(inferChangeCategory('Armor_d.dds')).toBe('texture');
    expect(inferChangeCategory('Quest.psc')).toBe('script');
    expect(inferChangeCategory('MyMod.esp')).toBe('plugin');
  });

  it('tracks, deduplicates, toggles, saves, and removes changes', () => {
    const first = recordModChange({
      category: 'plugin',
      label: 'MyMod.esp',
      pluginName: 'MyMod.esp',
      sourcePath: 'E:\\Mods\\MyMod.esp',
      detail: 'Edited 3 records',
      needsSave: true,
    });
    recordModChange({
      category: 'animation',
      label: 'WeaponBehavior.hkx',
      sourcePath: 'E:\\Mods\\Meshes\\Actors\\Character\\Behaviors\\WeaponBehavior.hkx',
      detail: 'Added blend node',
    });
    expect(getModChanges()).toHaveLength(2);

    setModChangeIncluded(first.id, false);
    expect(getModChanges().find(e => e.id === first.id)?.included).toBe(false);

    markPluginSavedInLedger('MyMod.esp');
    expect(getModChanges().find(e => e.id === first.id)?.needsSave).toBe(false);

    removeModChange(first.id);
    expect(getModChanges()).toHaveLength(1);
  });
});

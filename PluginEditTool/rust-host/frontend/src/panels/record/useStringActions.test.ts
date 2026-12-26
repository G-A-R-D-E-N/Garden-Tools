import { describe, expect, it, vi } from 'vitest';
import type { StringsHost } from '../../core/backend';
import { saveStringTables } from './useStringActions';

const conflict = new Error('strings.SaveStringTables: StagedStringsSessionConflict: Unsaved staged string tables remain');

function host(first: Error) {
  const SaveStringTables = vi.fn(async () => '{"ok":true}').mockRejectedValueOnce(first);
  return { strings: { SaveStringTables } as unknown as StringsHost, SaveStringTables };
}

describe('saveStringTables', () => {
  it('saves edits made before a reload with recover after confirmation', async () => {
    const { strings, SaveStringTables } = host(conflict);
    await saveStringTables(strings, 'Mod.esp', 'en', vi.fn(async () => true));
    expect(SaveStringTables.mock.calls).toEqual([['Mod.esp', 'en'], ['Mod.esp', 'en', false, true]]);
  });

  it('does not retry when the confirmation is declined', async () => {
    const { strings, SaveStringTables } = host(conflict);
    await expect(saveStringTables(strings, 'Mod.esp', 'en', vi.fn(async () => false))).rejects.toBe(conflict);
    expect(SaveStringTables).toHaveBeenCalledTimes(1);
  });

  it('overwrites tables changed on disk after confirmation', async () => {
    const changed = new Error('strings.SaveStringTables: StringTablesChangedOnDisk: changed');
    const { strings, SaveStringTables } = host(changed);
    await saveStringTables(strings, 'Mod.esp', 'en', vi.fn(async () => true));
    expect(SaveStringTables.mock.calls).toEqual([['Mod.esp', 'en'], ['Mod.esp', 'en', true, false]]);
  });

  it('passes other errors through without asking', async () => {
    const other = new Error('strings.SaveStringTables: StringSaveProtected: official plugin');
    const confirm = vi.fn(async () => true);
    await expect(saveStringTables(host(other).strings, 'Mod.esp', 'en', confirm)).rejects.toBe(other);
    expect(confirm).not.toHaveBeenCalled();
  });
});

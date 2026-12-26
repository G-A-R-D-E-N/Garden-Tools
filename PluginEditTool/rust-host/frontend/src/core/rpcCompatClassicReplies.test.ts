import { describe, expect, it } from 'vitest';
import { normalizeRpcResult, resolveCompatCall } from './rpcCompat';

const reply = (target: string, method: string, value: unknown, args?: unknown[]) =>
  String(normalizeRpcResult(target, method, value, target, method, args));

describe('classic replies', () => {
  it.each(['CheckEslEligibility', 'FindUnreachable', 'CheckCircularLeveledLists', 'ScanLoadOrderHealth'])(
    'sends backend.%s to the diagnostics target', (method) => {
      expect(resolveCompatCall('backend', method, ['Mod.esp'])).toMatchObject({ target: 'diagnostics', method });
    });

  it('words the ESL verdict the way the flag toggle reads it', () => {
    const info = { plugin: 'Mod.esp', nativeRecords: 3, outOfRange: 0, capacity: 4094 };
    expect(reply('diagnostics', 'CheckEslEligibility', { ...info, eligible: true })).toMatch(/already ESL-compatible/);
    expect(reply('diagnostics', 'CheckEslEligibility', { ...info, eligible: false, outOfRange: 2 }))
      .not.toMatch(/already ESL-compatible/);
  });

  it('counts unreachable records by signature and keeps only the asked number of rows', () => {
    const records = [
      { form_key: '000800:Mod.esp', signature: 'MISC' },
      { form_key: '000801:Mod.esp', signature: 'MISC' },
    ];
    expect(JSON.parse(reply('diagnostics', 'FindUnreachable', { records }, ['Mod.esp', 1]))).toEqual({
      Total: 2, BySignature: { MISC: 2 }, Records: [{ FormKey: '000800:Mod.esp', Signature: 'MISC' }],
    });
  });

  it('words the inspection reports so a problem is never read as clean', () => {
    const clean = reply('backend', 'RuntimeHazards', { plugin: 'Mod.esp', rows: [], warnings: ['skipped'] });
    expect(clean).toBe('No runtime hazards found in Mod.esp.\nWarning: skipped');
    const rows = Array.from({ length: 41 }, (_, i) => ({ code: 'C', formKey: `${i}`, editorId: 'e', message: 'm' }));
    expect(reply('backend', 'RuntimeHazards', { plugin: 'Mod.esp', rows }))
      .toMatch(/^41 runtime hazard[\s\S]*\.\.\.and 1 more line/);
    const quest = { formKey: '000800:Mod.esp', editorId: 'Q', start: 'unwired', seq: 'missing' };
    const quests = [{ ...quest, issues: ['SEQ_MISSING'], details: ['not listed'] }, { ...quest, issues: [], details: [] }];
    expect(reply('backend', 'QuestStatus', { plugin: 'Mod.esp', rows: quests }))
      .toMatch(/2 quest\(s\) checked in Mod.esp, 1 with issues[\s\S]*SEQ_MISSING: not listed/);
    const record = { formKey: '000800:Mod.esp', signature: 'WEAP', editorId: 'W', plugin: 'Mod.esp' };
    const links = [{ kind: 'asset', depth: 0, path: 'meshes\\a.nif', status: 'missing' }];
    expect(reply('backend', 'ExplainRecord', { record, rows: links, truncated: true }))
      .toBe('000800:Mod.esp WEAP W [Mod.esp]\nThe list was cut off.\nasset meshes\\a.nif: missing');
  });

  it('lists leveled list cycles as text', () => {
    expect(reply('diagnostics', 'CheckCircularLeveledLists', { cycles: [] })).toMatch(/^No circular/);
    expect(reply('diagnostics', 'CheckCircularLeveledLists', { cycles: [['A', 'B']] })).toContain('A -> B');
  });

  it('opens a material folder through the shell RPC and leaves the material dialogs alone', () => {
    expect(resolveCompatCall('material', 'OpenFolder', ['C:\\out']))
      .toMatchObject({ target: 'papyrus', method: 'OpenFolder', args: ['C:\\out'] });
    expect(resolveCompatCall('material', 'BrowseForFolder', ['Pick']))
      .toMatchObject({ target: 'material', method: 'BrowseForFolder' });
  });

  it('returns the load order scan as a JSON string', () => {
    const scan = { Plugins: [], Totals: {} };
    expect(JSON.parse(reply('diagnostics', 'ScanLoadOrderHealth', scan))).toEqual(scan);
  });

  it('words an ESL flag change the way the flag toggle reads it', () => {
    expect(reply('masters', 'SetLight', { plugin: 'Mod.esp', light: true })).toMatch(/^Set the ESL/);
    expect(reply('masters', 'SetLight', { plugin: 'Mod.esp', light: false })).toMatch(/^Cleared the ESL/);
  });

  it('words an ESM flag change and warns when the name still makes it a master', () => {
    expect(reply('masters', 'SetMaster', { plugin: 'Mod.esp', master: true })).toMatch(/^Set the ESM/);
    expect(reply('masters', 'SetMaster', { plugin: 'Mod.esm', master: false }))
      .toMatch(/^Cleared the ESM.*\.esm, so the game/);
    expect(reply('masters', 'SetMaster', { plugin: 'Mod.esp', master: false })).not.toMatch(/so the game/);
  });

  it('warns when clearing a flag that the .esl name keeps on', () => {
    expect(reply('masters', 'SetLight', { plugin: 'Mod.ESL', light: false }))
      .toMatch(/^Cleared the ESL.*\.esl, so the game still loads it as a light plugin/);
    expect(reply('masters', 'SetMaster', { plugin: 'Mod.esl', master: false }))
      .toMatch(/^Cleared the ESM.*\.esl, so the game still loads it as a master/);
    expect(reply('masters', 'SetLight', { plugin: 'Mod.esm', light: false })).not.toMatch(/so the game/);
    expect(reply('masters', 'SetLight', { plugin: 'Mod.esl', light: true })).not.toMatch(/so the game/);
  });

  it('turns a compaction result into the status line the record view shows', () => {
    const compact = (compactStatus: string, remapped = 0, dirty = false) =>
      normalizeRpcResult('backend', 'CompactToEsl', { plugin: 'Mod.esp', compactStatus, remapped, dirty, ok: true },
        'backend', 'CompactToEsl', ['Mod.esp']);
    expect(compact('compacted', 3))
      .toBe("Compacted 'Mod.esp' to ESL (3 FormID(s) renumbered). SavePlugin to persist it.");
    expect(compact('alreadyCompatible')).toBe("'Mod.esp' is already ESL-compatible.");
    expect(compact('alreadyCompatible', 0, true)).toMatch(/SavePlugin to persist unsaved changes/);
    expect(compact('capacityExceeded')).toBe("'Mod.esp' was not compacted: capacityExceeded.");
  });

  it('words a Localized flag change the way the flag toggle reads it', () => {
    expect(reply('backend', 'SetLocalizedFlag', { plugin: 'Mod.esp', localized: true })).toMatch(/^Set the Localized/);
    expect(reply('backend', 'SetLocalizedFlag', { plugin: 'Mod.esp', localized: false }))
      .toMatch(/^Cleared the Localized/);
  });

  it('words a master reorder the way the masters panel reads it', () => {
    expect(reply('masters', 'Reorder', { plugin: 'Mod.esp', masters: ['A.esm'] })).toMatch(/^(Reordered|Wrote) /);
  });

  it('hands destructible replies to the panel as JSON text', () => {
    const group = { dirty: true, error: null };
    expect(JSON.parse(reply('destructible', 'ReadGroup', group))).toEqual(group);
  });

  it('words a material save the way the material editor reads it', () => {
    expect(reply('material', 'SetFields', { ok: true, outputPath: 'D:\\Rock.bgsm', applied: ['Alpha'], bytes: 8 }))
      .toBe('Set 1 field(s) in D:\\Rock.bgsm');
  });
});

describe('workspace replies', () => {
  const normal = (method: string, value: unknown) => normalizeRpcResult('backend', method, value, 'backend', method, []);

  it('words record delete, renumber and copy-as-new as sentences', () => {
    const plugin = 'Mod.esp';
    expect(normal('DeleteRecord', { ok: true, plugin, deleted: '000800:Mod.esp' }))
      .toBe("Deleted 000800:Mod.esp from 'Mod.esp'. SavePlugin to persist it.");
    expect(normal('RenumberFormId', { ok: true, plugin, formKey: '000801:Mod.esp' }))
      .toBe("Renumbered to 000801:Mod.esp in 'Mod.esp'. SavePlugin to persist it.");
    expect(normal('CopyAsNewRecord', { ok: true, plugin, formKey: '000802:Mod.esp' }))
      .toBe("Copied as new record 000802:Mod.esp into 'Mod.esp'. SavePlugin to persist it.");
  });

  it('hands SavePlugin, CreateRecord and OpenPlugin over as JSON text', () => {
    expect(JSON.parse(normal('SavePlugin', { ok: true, plugin: 'Mod.esp' }) as string)).toEqual({ ok: true, plugin: 'Mod.esp' });
    expect(JSON.parse(normal('CreateRecord', { formKey: '000800:Mod.esp' }) as string)).toEqual({ formKey: '000800:Mod.esp' });
    expect(JSON.parse(normal('OpenPlugin', { name: 'Mod.esp', sessionId: 3 }) as string))
      .toEqual({ name: 'Mod.esp', plugin: 'Mod.esp', sessionId: 3 });
  });
});

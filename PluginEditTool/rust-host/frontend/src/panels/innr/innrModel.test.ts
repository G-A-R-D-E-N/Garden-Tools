import { describe, expect, it } from 'vitest';
import { innrExportFileName, parseInnrExport, parseInnrReply, previewKey } from './innrModel';

describe('parseInnrReply', () => {
  it('reads the record count and skip lines of a dry run (catches applying a preview that would write nothing)', () => {
    const reply = parseInnrReply([
      'DRY RUN: would merge 2 INNR record(s) into Patch.esp (1 held by one plugin left alone).',
      '  000800:Base.esm WeaponName: 3 rule(s), +1 added, 0 replaced by a later plugin',
      '  skipped 000801:Base.esm (B.esp) - localized plugin',
      'Re-run with apply=true to write.',
    ].join('\n'));
    expect(reply.dryRun).toBe(true);
    expect(reply.count).toBe(2);
    expect(reply.skipped).toBe(1);
    expect(reply.details).toHaveLength(3);
  });

  it('treats a written reply as not a dry run (catches leaving Merge enabled after it was applied)', () => {
    const reply = parseInnrReply('Merged 1 INNR record(s) into Patch.esp (0 held by one plugin left alone).\nSavePlugin to persist Patch.esp.');
    expect(reply.dryRun).toBe(false);
    expect(reply.count).toBe(1);
  });

  it('survives an empty reply (catches a thrown error on a blank bridge answer)', () => {
    expect(parseInnrReply('')).toMatchObject({ headline: '', count: 0, dryRun: false, skipped: 0 });
  });
});

describe('parseInnrExport', () => {
  it('accepts the parsed document and a stringified one alike (catches the desktop bridge returning text)', () => {
    const reply = { records: 1, skipped: ['skipped x - y'], json: { format: 'innr', version: 1, records: [] } };
    const fromObject = parseInnrExport(reply);
    const fromText = parseInnrExport(JSON.stringify(reply));
    expect(fromObject.text).toBe(fromText.text);
    expect(JSON.parse(fromObject.text)).toEqual(reply.json);
    expect(fromObject.skipped).toEqual(['skipped x - y']);
  });

  it('refuses a reply without a document (catches saving an empty file as a successful export)', () => {
    expect(() => parseInnrExport({ records: 0, skipped: [] } as never)).toThrow(/no INNR document/);
  });
});

describe('innrExportFileName and previewKey', () => {
  it('names a single-plugin export after the plugin (catches every export being called the same)', () => {
    expect(innrExportFileName(['A.esp'])).toBe('A.esp-innr.json');
    expect(innrExportFileName(['A.esp', 'B.esp'])).toBe('innr-innr.json');
  });

  it('changes the preview key when the order, patch or payload changes (catches applying a stale preview)', () => {
    const base = previewKey('merge', ['A.esp', 'B.esp'], 'P.esp');
    expect(previewKey('merge', ['B.esp', 'A.esp'], 'P.esp')).not.toBe(base);
    expect(previewKey('merge', ['A.esp', 'B.esp'], 'Q.esp')).not.toBe(base);
    expect(previewKey('import', ['A.esp', 'B.esp'], 'P.esp')).not.toBe(base);
    expect(previewKey('import', [], 'P.esp', '{}')).not.toBe(previewKey('import', [], 'P.esp', '[]'));
  });
});

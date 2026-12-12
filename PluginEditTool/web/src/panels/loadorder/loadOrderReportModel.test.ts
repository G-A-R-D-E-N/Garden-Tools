import { describe, expect, it } from 'vitest';
import { limitFromText, meterPercent, meterState, parseLoadOrderReport, rowMatches } from './loadOrderReportModel';

const reply = {
  counts: { fullPlugins: 3, lightPlugins: 1, ba2Archives: 2 },
  limits: { fullPlugins: 254, lightPlugins: 4096, ba2Archives: 0 },
  errors: 1, warnings: 1, infos: 0, skippedArchives: 0,
  rows: [
    { severity: 'error', code: 'MISSING_MASTER', plugin: 'A.esp', message: 'gone', count: 1, examples: ['B.esp'] },
    { severity: 'warning', code: 'ASSET_MISSING', plugin: 'A.esp', message: 'missing', count: 2, examples: ['meshes/x.nif'] },
  ],
};

describe('load order report model', () => {
  // Invariant: fails when a malformed or partial reply rendering as an empty healthy report.
  it('parses a reply and rejects replies without counts or with an unknown severity', () => {
    expect(parseLoadOrderReport(JSON.stringify(reply)).rows).toHaveLength(2);
    expect(() => parseLoadOrderReport(JSON.stringify({ rows: [] }))).toThrow(/counts/);
    expect(() => parseLoadOrderReport(JSON.stringify({ ...reply, rows: [{ ...reply.rows[0], severity: 'fatal' }] })))
      .toThrow(/severity/);
  });

  // Invariant: fails when an unset limit (0) drawing a full or over meter instead of making no claim.
  it('treats a limit of 0 as unset and flags full and over', () => {
    expect(meterState(5, 0)).toBe('unset');
    expect(meterPercent(5, 0)).toBe(0);
    expect(meterState(9, 10)).toBe('ok');
    expect(meterState(10, 10)).toBe('full');
    expect(meterState(11, 10)).toBe('over');
    expect(meterPercent(20, 10)).toBe(100);
  });

  // Invariant: fails when a blank or negative limit field sending NaN or a negative number to the host.
  it('falls back to the default for bad limit text', () => {
    expect(limitFromText('300', 254)).toBe(300);
    expect(limitFromText('', 254)).toBe(254);
    expect(limitFromText('-4', 254)).toBe(254);
  });

  // Invariant: fails when the filter ignoring example paths.
  it('filters rows by plugin, code, message and examples', () => {
    const rows = parseLoadOrderReport(JSON.stringify(reply)).rows;
    expect(rows.filter(row => rowMatches(row, 'x.nif'))).toHaveLength(1);
    expect(rows.filter(row => rowMatches(row, ''))).toHaveLength(2);
  });
});

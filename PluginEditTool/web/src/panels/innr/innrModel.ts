import type { InnrExportReply } from '../../core/backend';

export interface InnrReply {
  headline: string;
  details: string[];
  dryRun: boolean;
  count: number;
  skipped: number;
}

const COUNT = /(\d+) INNR record/;

export function parseInnrReply(text: string): InnrReply {
  const lines = text.split('\n').map(line => line.trimEnd()).filter(line => line !== '');
  const headline = lines[0] ?? '';
  const details = lines.slice(1);
  return {
    headline,
    details,
    dryRun: headline.startsWith('DRY RUN:'),
    count: Number(COUNT.exec(headline)?.[1] ?? 0),
    skipped: details.filter(line => line.trimStart().startsWith('skipped ')).length,
  };
}

export interface InnrExportDocument {
  records: number;
  skipped: string[];
  text: string;
}

export function parseInnrExport(raw: InnrExportReply | string): InnrExportDocument {
  const reply = typeof raw === 'string' ? JSON.parse(raw) as InnrExportReply : raw;
  if (typeof reply.records !== 'number' || reply.json === undefined || reply.json === null) {
    throw new Error('The export reply has no INNR document.');
  }
  return {
    records: reply.records,
    skipped: Array.isArray(reply.skipped) ? reply.skipped.map(String) : [],
    text: JSON.stringify(reply.json, null, 2),
  };
}

export const innrExportFileName = (plugins: readonly string[]): string =>
  `${plugins.length === 1 ? plugins[0] : 'innr'}-innr.json`;

export const previewKey = (op: 'merge' | 'import', plugins: readonly string[], patch: string, payload = ''): string =>
  JSON.stringify([op, plugins, patch, payload]);

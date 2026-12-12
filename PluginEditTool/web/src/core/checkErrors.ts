export interface CheckRow {
  Code: string;
  Detail: string;
  Severity: string;
  Plugin: string;
  FormKey: string;
  Subrecord: string;
  Target: string;
  Message: string;
}

export type CheckScope = 'plugin' | 'record' | 'group';

export interface CheckErrorsRequest {
  plugin: string;
  record?: { formKey: string; type: string };
  run: (scope: { formKey?: string; signature?: string }) => Promise<CheckRow[]>;
  onOpenRecord?: (formKey: string, plugin: string) => void;
  makePersistent?: (targets: string[]) => Promise<string>;
}

export const NON_PERSISTENT_TARGET = 'non_persistent_target';

export const nonPersistentTargets = (rows: CheckRow[]): string[] =>
  [...new Set(rows.filter(row => row.Code === NON_PERSISTENT_TARGET && row.Target).map(row => row.Target))];

export const TRUNCATED = 'results_truncated';

export const formatCheckRows = (rows: CheckRow[]): string => {
  const lines: string[] = [];
  let last = '';
  for (const row of rows) {
    if (row.FormKey !== last) { lines.push(row.FormKey || row.Plugin); last = row.FormKey; }
    const detail = row.Detail ? ` (${row.Detail})` : '';
    lines.push(`    ${row.Subrecord ? row.Subrecord + ' -> ' : ''}${row.Severity} ${row.Code}${detail}: ${row.Message}`);
  }
  return lines.join('\n');
};

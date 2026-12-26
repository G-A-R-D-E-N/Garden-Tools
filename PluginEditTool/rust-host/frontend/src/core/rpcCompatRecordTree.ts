import { adaptConflictMatrix } from './rpcCompatRecords';
import type { CompatResolution } from './rpcCompatRoutes';
import { text } from './rpcCompatPick';

type MatrixRow = {
  Field?: string; DisplayLabel?: string; Values?: string[]; EditKind?: string;
  EnumOptions?: unknown; IsSummary?: boolean;
};

export function recordTreeRoute(args: unknown[]): CompatResolution {
  if (!text(args[0]) || !text(args[1])) return { kind: 'local', value: '[]' };
  return { kind: 'call', target: 'backend', method: 'GetConflictMatrix', args: [args[1]] };
}

export function adaptRecordTree(value: unknown, args?: unknown[]): string {
  const plugin = text(args?.[0]);
  const matrix = JSON.parse(adaptConflictMatrix(value, args?.[1]) ?? '{}') as { Plugins?: string[]; Rows?: MatrixRow[] };
  const column = (matrix.Plugins ?? []).findIndex(name => name.toLowerCase() === plugin.toLowerCase());
  if (column < 0) throw new Error(`Record does not have a version in ${plugin}`);
  return JSON.stringify((matrix.Rows ?? []).map(row => ({
    key: row.Field ?? '',
    label: row.DisplayLabel ?? row.Field ?? '',
    value: row.Values?.[column] ?? '',
    values: {},
    editKind: row.EditKind ?? 'Text',
    enumOptions: row.EnumOptions ?? null,
    isSummary: row.IsSummary ?? false,
    hasChildren: false,
    children: [],
  })));
}

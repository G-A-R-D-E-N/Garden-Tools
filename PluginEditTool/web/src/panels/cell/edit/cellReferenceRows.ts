import type { CellPlacedReference } from '../../../core/backend';

export type RefColumn = 'formId' | 'editorId' | 'base' | 'type' | 'status' | 'layer';
export type SortDir = 'asc' | 'desc';

export const REF_COLUMNS: { key: RefColumn; label: string }[] = [
  { key: 'formId', label: 'FormID' },
  { key: 'editorId', label: 'EditorID' },
  { key: 'base', label: 'Base' },
  { key: 'type', label: 'Type' },
  { key: 'status', label: 'Status' },
  { key: 'layer', label: 'Layer' },
];

export const statusText = (ref: CellPlacedReference): string => {
  const parts: string[] = [];
  if (ref.persistent) parts.push('Persistent');
  if (ref.initiallyDisabled) parts.push('Initially disabled');
  return parts.join(', ');
};

const localId = (formKey: string): number => parseInt(formKey.split(':')[0], 16) || 0;

const textOf = (ref: CellPlacedReference, column: RefColumn): string => {
  switch (column) {
    case 'formId': return ref.formKey;
    case 'editorId': return ref.editorId ?? '';
    case 'base': return ref.baseEditorId || ref.baseFormKey;
    case 'type': return ref.recordType;
    case 'status': return statusText(ref);
    case 'layer': return ref.layerEditorId || ref.layer || '';
  }
};

export function sortReferences(
  refs: readonly CellPlacedReference[], column: RefColumn, dir: SortDir,
): CellPlacedReference[] {
  const sign = dir === 'asc' ? 1 : -1;
  const byId = (a: CellPlacedReference, b: CellPlacedReference): number => localId(a.formKey) - localId(b.formKey);
  const compare = (a: CellPlacedReference, b: CellPlacedReference): number => {
    if (column === 'formId') return sign * byId(a, b);
    const [x, y] = [textOf(a, column), textOf(b, column)];
    if (x === '' || y === '') return x === y ? sign * byId(a, b) : x === '' ? 1 : -1;
    return sign * (x.localeCompare(y, undefined, { sensitivity: 'base' }) || byId(a, b));
  };
  return [...refs].sort(compare);
}

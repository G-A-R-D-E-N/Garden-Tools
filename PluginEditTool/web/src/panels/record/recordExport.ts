import type { Backend } from '../../core/backend';
import type { MastersHost, MastersListResult } from '../../core/hosts/masters';

export interface RecordRef { plugin: string; formKey: string; editorId?: string; type?: string; kind?: string }

interface TreeNode { key?: string; label?: string; value?: string }
interface WorklistPage { Total?: number; Counts?: Record<string, number>; Rows?: Array<{ FormKey: string; EditorID?: string; Type?: string; Kind?: string }> }

export interface RecordExportDoc {
  kind: 'FO4IDE-RECORDS';
  version: 1;
  mode: 'plugin' | 'selection';
  plugin?: string;
  counts?: Record<string, number>;
  masters?: string[];
  records: Array<Omit<RecordRef, 'editorId' | 'type' | 'kind'> & {
    editorId: string; type: string; kind?: string; fields: Array<{ key: string; label: string; value: string }>;
  }>;
}

type Progress = (done: number, total: number) => void;

const PAGE = 5000;

async function readRecords(backend: Backend, refs: RecordRef[], onProgress?: Progress): Promise<RecordExportDoc['records']> {
  const out: RecordExportDoc['records'] = [];
  for (const ref of refs) {
    const nodes = JSON.parse(await backend.GetRecordTree(ref.plugin, ref.formKey)) as TreeNode[];
    if (!Array.isArray(nodes)) throw new Error(`Could not read ${ref.formKey} in ${ref.plugin}: unexpected reply.`);
    const fields = nodes.map(n => ({ key: n.key ?? '', label: n.label ?? n.key ?? '', value: n.value ?? '' }));
    const edid = fields.find(f => f.key === 'EDID')?.value;
    out.push({
      plugin: ref.plugin, formKey: ref.formKey, editorId: ref.editorId || edid || '', type: ref.type ?? '',
      ...(ref.kind ? { kind: ref.kind } : {}), fields,
    });
    onProgress?.(out.length, refs.length);
  }
  return out;
}

export async function exportPluginRecords(
  backend: Backend, masters: MastersHost | undefined, plugin: string, onProgress?: Progress,
): Promise<RecordExportDoc> {
  const refs: RecordRef[] = [];
  let counts: Record<string, number> | undefined;
  for (let total = Infinity; refs.length < total;) {
    const page = JSON.parse(await backend.GetPluginWorklist(plugin, 'all', '', PAGE, refs.length)) as WorklistPage;
    const rows = page.Rows ?? [];
    total = page.Total ?? 0;
    counts ??= page.Counts;
    if (rows.length === 0 && refs.length < total) throw new Error(`The record list for ${plugin} ended early.`);
    for (const r of rows) refs.push({ plugin, formKey: r.FormKey, editorId: r.EditorID, type: r.Type, kind: r.Kind });
  }
  if (!masters) throw new Error(`Cannot export ${plugin}: the masters list is not available.`);
  const listed = JSON.parse(await masters.List(plugin)) as MastersListResult;
  if (listed.error) throw new Error(listed.error);
  return {
    kind: 'FO4IDE-RECORDS', version: 1, mode: 'plugin', plugin, counts,
    masters: (listed.masters ?? []).map(m => m.name),
    records: await readRecords(backend, refs, onProgress),
  };
}

export async function exportSelectedRecords(backend: Backend, refs: RecordRef[], onProgress?: Progress): Promise<RecordExportDoc> {
  return { kind: 'FO4IDE-RECORDS', version: 1, mode: 'selection', records: await readRecords(backend, refs, onProgress) };
}

export function saveRecordExport(fileName: string, doc: RecordExportDoc): void {
  const url = URL.createObjectURL(new Blob([JSON.stringify(doc, null, 2)], { type: 'application/json' }));
  const link = document.createElement('a');
  link.href = url;
  link.download = fileName;
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

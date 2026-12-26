import type { PapyrusHost, PapyrusRenameEdit, PapyrusRenameResult } from '../../core/backend';
import type { DialogApi } from '../../core/useDialogs';
import { applyByteEdits, byteOffset, samePath } from './papyrusOffsets';
import { baseName } from './papyrusPanelHelpers';
import type { PapyrusDocument } from './usePapyrusDocument';

export interface RenameContext {
  papyrus: PapyrusHost;
  doc: PapyrusDocument;
  dialogs: DialogApi;
  imports: string;
}

function splitEdits(edits: PapyrusRenameEdit[], bufferPath: string) {
  const here: PapyrusRenameEdit[] = [];
  const elsewhere = new Map<string, PapyrusRenameEdit[]>();
  for (const edit of edits) {
    if (!edit.file || (bufferPath && samePath(edit.file, bufferPath))) here.push(edit);
    else elsewhere.set(edit.file, [...(elsewhere.get(edit.file) ?? []), edit]);
  }
  return { here, elsewhere };
}

async function readSnapshots(papyrus: PapyrusHost, files: Iterable<string>) {
  const snapshots = new Map<string, string>();
  for (const file of files) {
    const source = await papyrus.ReadScript(file);
    if (source.startsWith('ERR:')) return { snapshots, error: source.slice(4) };
    snapshots.set(file, source);
  }
  return { snapshots, error: null };
}

async function firstChanged(papyrus: PapyrusHost, snapshots: Map<string, string>) {
  for (const [file, source] of snapshots) {
    if (await papyrus.ReadScript(file) !== source) return file;
  }
  return null;
}

async function writeEdits(papyrus: PapyrusHost, elsewhere: Map<string, PapyrusRenameEdit[]>, snapshots: Map<string, string>) {
  const problems: string[] = [];
  for (const [file, edits] of elsewhere) {
    const source = snapshots.get(file)!;
    const err = (await papyrus.WriteScript(file, applyByteEdits(source, edits))).replace(/^ERR:/, '');
    if (err) problems.push(`${baseName(file)}: ${err}`);
  }
  return problems;
}

async function applyRename(context: RenameContext, text: string, revision: number, newName: string, reply: PapyrusRenameResult) {
  const { papyrus, doc, dialogs } = context;
  const { here, elsewhere } = splitEdits(reply.edits!, doc.bufferPath);
  const { snapshots, error } = await readSnapshots(papyrus, elsewhere.keys());
  if (error !== null) { doc.setNote('Rename not applied: ' + error); return; }
  const names = [...elsewhere.keys()].map(baseName);
  if (names.length && !await dialogs.confirm({
    title: 'Rename across files?', confirmLabel: 'Rename',
    message: `The rename also rewrites ${names.join(', ')} on disk. Nothing is written unless you confirm.`,
  })) return;

  const changed = await firstChanged(papyrus, snapshots);
  if (changed !== null) {
    doc.setNote('Rename not applied: ' + baseName(changed) + ' changed. Run it again.');
    return;
  }
  if (doc.revision() !== revision) {
    doc.setNote('Rename not applied: the open file changed. Run it again.');
    return;
  }
  if (here.length) { doc.setBuffer(applyByteEdits(text, here)); doc.setDirty(true); }
  const problems = await writeEdits(papyrus, elsewhere, snapshots);
  doc.dropReferences();
  const moved = reply.fileRename
    ? ` Rename ${baseName(reply.fileRename.from)} to ${baseName(reply.fileRename.to)} yourself; the panel does not rename files.`
    : '';
  doc.setNote(`Renamed to ${newName}.${moved}${problems.length ? ' Not written: ' + problems.join('; ') + '.' : ''}`);
}

export async function renameSymbol(context: RenameContext, el: HTMLTextAreaElement, currentText: () => string | undefined) {
  const { papyrus, doc, dialogs, imports } = context;
  const requested = await dialogs.prompt({
    title: 'Rename symbol', label: 'New name', confirmLabel: 'Rename',
    validate: value => /^[A-Za-z_]\w*$/.test(value.trim()) ? null : 'Use letters, digits and underscores, not starting with a digit.',
  });
  const newName = requested?.trim();
  if (!newName) return;
  const text = el.value;
  const revision = doc.revision();
  const reply = JSON.parse(await papyrus.Rename(text, doc.bufferPath, byteOffset(text, el.selectionStart), newName, imports)) as PapyrusRenameResult;
  if (currentText() !== text) {
    doc.setNote('Rename not applied: the text changed while it was being checked. Run it again.');
    return;
  }
  if (!reply.ok || !reply.edits) {
    doc.setNote('Rename refused: ' + (reply.reason ?? reply.error ?? 'no result'));
    return;
  }
  await applyRename(context, text, revision, newName, reply);
}

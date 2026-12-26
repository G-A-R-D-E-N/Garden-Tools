import type { Backend, CellHost } from '../../core/backend';
import { saveFailureText } from '../../core/errors';
import { parseCellGridCoordinate } from '../../util/cellGrid';
import { NEW_PATCH_NAME, preparePatchPlugin, envRefreshWarning } from './patch/cellPatchTarget';

export interface CreateExteriorCellParams {
  backend: Backend;
  cell: CellHost;
  worldspace: string;
  gridX: string;
  gridY: string;
  resolveWorldspaceFormKey: (ws: string) => Promise<string | null>;
  askForTarget: (opts: {
    title: string;
    description: string;
    confirmLabel: string;
    defaultTarget: string;
    defaultNewName?: string;
    extraField?: { label: string; defaultValue: string; placeholder: string };
  }) => Promise<{ target: string; extra: string } | null>;
  defaultTarget: string;
  setBusy: (busy: boolean) => void;
  setStatus: (status: string) => void;
  appendLog: (line: string) => void;
  onCreated: (target: string, worldspaceFormKey: string) => Promise<void>;
}

function parseReply(raw: unknown): Record<string, unknown> {
  let parsed: unknown = raw;
  if (typeof raw === 'string') {
    try {
      parsed = JSON.parse(raw);
    } catch {
      throw new Error(raw);
    }
  }
  if (!parsed || typeof parsed !== 'object' || Array.isArray(parsed)) {
    throw new Error(typeof raw === 'string' ? raw : JSON.stringify(raw));
  }
  const reply = parsed as Record<string, unknown>;
  if (typeof reply.error === 'string' && reply.error.trim() !== '') throw new Error(reply.error);
  return reply;
}

async function assertExteriorCell(cell: CellHost, created: Record<string, unknown>, x: number, y: number) {
  if (typeof cell.GetCellProperties !== 'function') return;
  let props: Record<string, unknown> | null = null;
  try {
    props = parseReply(await cell.GetCellProperties(String(created.formKey)));
  } catch (e) {
    if (created.signature === 'CELL') throw e;
  }
  if (props && ('gridX' in props || 'gridY' in props) && (props.gridX !== x || props.gridY !== y)) {
    throw new Error(`The host created ${created.formKey} but not an exterior CELL at (${x}, ${y}).`);
  }
}

export async function createExteriorCellOp(p: CreateExteriorCellParams): Promise<void> {
  const formKey = await p.resolveWorldspaceFormKey(p.worldspace.trim());
  const x = parseCellGridCoordinate(p.gridX);
  const y = parseCellGridCoordinate(p.gridY);
  if (!formKey || x === null || y === null) {
    const msg = !formKey
      ? 'Pick a worldspace from the list (Create Record needs its FormKey).'
      : 'Grid X and Y must be integers.';
    p.setStatus(msg);
    p.appendLog('✗ ' + msg);
    return;
  }
  const picked = await p.askForTarget({
    title: 'Create exterior CELL into',
    description: `New exterior CELL at (${x}, ${y}) in ${formKey}.`,
    confirmLabel: 'Create',
    defaultTarget: p.defaultTarget,
    defaultNewName: NEW_PATCH_NAME,
    extraField: { label: 'EditorID (optional)', defaultValue: '', placeholder: 'MyNewCell' },
  });
  if (!picked) {
    p.appendLog('x create cancelled -- no target plugin chosen.');
    return;
  }
  p.setBusy(true);
  p.setStatus('Creating exterior CELL…');
  try {
    const payload: Record<string, unknown> = { worldspace: formKey, x, y };
    if (picked.extra) payload.editorId = picked.extra;
    const failure = await preparePatchPlugin(p.backend, picked.target);
    if (failure) throw new Error(failure);
    const raw = await p.backend.CreateRecord(picked.target, 'CELL', payload);
    const created = parseReply(raw);
    if (!created.formKey) throw new Error(typeof raw === 'string' ? raw : JSON.stringify(raw));
    await assertExteriorCell(p.cell, created, x, y);
    const saveMsg = await p.backend.SavePlugin(picked.target, '');
    const saveError = saveFailureText(saveMsg);
    if (saveError) throw new Error('Save failed: ' + saveError);
    const warning = envRefreshWarning(saveMsg);
    if (warning) p.appendLog('✗ data reload after save: ' + warning);
    p.appendLog(`• created exterior CELL ${created.formKey} at (${x}, ${y}) -> ${picked.target}`);
    p.setStatus(`Created ${created.formKey} at (${x}, ${y}).`);
    await p.onCreated(picked.target, formKey);
  } catch (e) {
    const msg = e instanceof Error ? e.message : String(e);
    p.setStatus('Create failed: ' + msg);
    p.appendLog('✗ create exterior CELL: ' + msg);
  } finally {
    p.setBusy(false);
  }
}

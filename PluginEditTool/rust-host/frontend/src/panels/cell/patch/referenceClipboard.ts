import type { CellPasteItem, CellPlacedReference } from '../../../core/hosts/cell';
import type { Point3 } from '../../../assetBrowser/placement/placement';

export type ClipboardKey = 'copy' | 'paste' | 'paste-in-place';

export interface CopiedReference {
  formKey: string;
  label: string;
  position: Point3;
  rotation: Point3;
}

let clipboard: CopiedReference[] = [];

export function copiedReferences(): CopiedReference[] {
  return clipboard;
}

export function copyReferences(references: readonly CellPlacedReference[], keys: readonly string[]): CopiedReference[] {
  const wanted = new Set(keys);
  const copied = references.filter(r => wanted.has(r.formKey)).map(r => ({
    formKey: r.formKey,
    label: r.editorId || r.baseEditorId || r.formKey,
    position: { ...r.position },
    rotation: { ...r.rotation },
  }));
  if (copied.length > 0) clipboard = copied;
  return copied;
}

export function clearCopiedReferences(): void {
  clipboard = [];
}

export function clipboardKey(e: Pick<KeyboardEvent, 'key' | 'ctrlKey' | 'metaKey' | 'altKey' | 'shiftKey' | 'repeat'>): ClipboardKey | null {
  if (e.altKey || e.repeat || !(e.ctrlKey || e.metaKey)) return null;
  const k = e.key.toLowerCase();
  if (k === 'c' && !e.shiftKey) return 'copy';
  if (k === 'v') return e.shiftKey ? 'paste-in-place' : 'paste';
  return null;
}

// Constraint: a paste at a point moves the copied group so its centre lands on the point and keeps every offset and rotation; a paste in place keeps the source coordinates.
export function pasteItems(copied: readonly CopiedReference[], where: Point3 | null): CellPasteItem[] {
  if (copied.length === 0) return [];
  let dx = 0, dy = 0, dz = 0;
  if (where) {
    const centre = copied.reduce((sum, r) => ({ x: sum.x + r.position.x, y: sum.y + r.position.y, z: sum.z + r.position.z }), { x: 0, y: 0, z: 0 });
    dx = where.x - centre.x / copied.length;
    dy = where.y - centre.y / copied.length;
    dz = where.z - centre.z / copied.length;
  }
  return copied.map(r => ({
    formKey: r.formKey,
    x: r.position.x + dx, y: r.position.y + dy, z: r.position.z + dz,
    rx: r.rotation.x, ry: r.rotation.y, rz: r.rotation.z,
  }));
}

export function parsePasteReply(reply: string): string[] {
  const parsed = JSON.parse(reply) as { pasted?: { newFormKey?: string }[] };
  return (parsed.pasted ?? []).map(p => p.newFormKey).filter((k): k is string => typeof k === 'string');
}

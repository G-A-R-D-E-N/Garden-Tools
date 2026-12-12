import { useCallback, useLayoutEffect, useRef, type Dispatch, type MutableRefObject, type SetStateAction } from 'react';
import type { CellHost, CellPlacedReference, CellReferencesResult } from '../../../core/backend';
import { recordModChange } from '../../../core/modChangeLedger';
import { errorText } from '../../../core/errors';

type SaveHost = { SavePlugin(plugin: string, path: string): Promise<string> };

export interface TransformCommitDeps {
  getCell: () => CellHost | null | undefined;
  getBackend: () => SaveHost | null | undefined;
  activeCellKey: MutableRefObject<string | undefined>;
  loadSeq: MutableRefObject<number>;
  activeResult: MutableRefObject<CellReferencesResult | null>;
  busyRef: MutableRefObject<boolean>;
  appendLog: (line: string) => void;
  exclusive: (run: () => Promise<boolean>, label?: string) => Promise<boolean>;
  ensurePatch: () => Promise<string | null>;
  refreshEditCounts: (patch: string) => Promise<unknown>;
  setResult: Dispatch<SetStateAction<CellReferencesResult | null>>;
  setSelected: Dispatch<SetStateAction<CellPlacedReference | null>>;
  setRefRevision: Dispatch<SetStateAction<number>>;
  reloadReferences?: () => Promise<unknown>;
}

const FAILURE_TEXT = /error|fail|invalid|could not|choose/i;

export function transformOf(r: CellPlacedReference) {
  return { x: r.position.x, y: r.position.y, z: r.position.z, rx: r.rotation.x, ry: r.rotation.y, rz: r.rotation.z };
}

export function scaleChange(next: number, previous: number): { scale: number | null } | null {
  return next === previous ? null : { scale: next === 1 ? null : next };
}

async function writePose(c: CellHost, patch: string, ref: CellPlacedReference, scale: { scale: number | null } | null) {
  const t = transformOf(ref);
  if (scale) {
    const reply = await c.EditPlacedReference(ref.formKey, patch, { transform: t, scale: scale.scale });
    if (/^\s*\{\s*"error"/.test(reply)) throw new Error(reply);
    return;
  }
  const msg = await c.SetPlacedReferenceTransform(ref.formKey, patch, t.x, t.y, t.z, t.rx, t.ry, t.rz);
  if (FAILURE_TEXT.test(msg)) throw new Error(msg);
}

export function followsMove(references: CellPlacedReference[], moved: ReadonlyMap<string, unknown>): boolean {
  const byKey = new Map(references.map(r => [r.formKey, r]));
  return references.some(r => moved.has(r.formKey) && (r.splineConnections ?? []).some(target => {
    const other = byKey.get(target);
    return other === undefined || !!other.spline;
  }));
}

export default function useCellTransformCommit(deps: TransformCommitDeps) {
  const depsRef = useRef(deps);
  useLayoutEffect(() => { depsRef.current = deps; });

  return useCallback(async (refs: CellPlacedReference[]) => {
    const d = depsRef.current;
    const c = d.getCell();
    const backend = d.getBackend();
    if (!c || !backend) return;
    const cellKey = d.activeCellKey.current;
    const version = d.loadSeq.current;
    const pairs = refs.flatMap(ref => {
      const original = d.activeResult.current?.references?.find(item => item.formKey === ref.formKey);
      return original ? [{ ref, original }] : [];
    });
    if (pairs.length === 0) return;
    if (d.busyRef.current) { d.appendLog('x move not saved -- another edit is running.'); return; }
    const name = pairs.length === 1 ? (pairs[0].ref.editorId || pairs[0].ref.formKey) : `${pairs.length} references`;
    const moved = await d.exclusive(async () => {
      const patch = await d.ensurePatch();
      if (!patch) { d.appendLog('x move not saved -- no patch plugin chosen.'); return false; }
      if (d.activeCellKey.current !== cellKey || d.loadSeq.current !== version) return false;
      const written: typeof pairs = [];
      try {
        for (const pair of pairs) {
          await writePose(c, patch, pair.ref, scaleChange(pair.ref.scale, pair.original.scale));
          written.push(pair);
        }
        const saveMsg = await backend.SavePlugin(patch, '');
        d.appendLog(`• moved ${name} -> ${patch}`);
        if (/error|fail/i.test(saveMsg)) throw new Error(saveMsg);
        const cellName = d.activeResult.current?.cellEditorId || cellKey || 'Cell';
        recordModChange({
          category: 'cell',
          label: `${patch} (${cellName})`,
          detail: `Moved ${name}`,
          pluginName: patch,
          relativePath: patch,
          needsSave: false,
        });
      } catch (e) {
        d.appendLog('✗ move failed: ' + errorText(e));
        try {
          for (const { ref, original } of written.reverse()) {
            await writePose(c, patch, original, scaleChange(original.scale, ref.scale));
          }
        } catch (restoreError) {
          d.appendLog('✗ Could not restore the unsaved move. Reload or discard the patch before continuing: ' + errorText(restoreError));
        }
        return false;
      } finally {
        await d.refreshEditCounts(patch).catch(e => d.appendLog('✗ edit counts: ' + errorText(e)));
      }
      return true;
    });
    if (!moved || d.activeCellKey.current !== cellKey || d.loadSeq.current !== version) return;

    const byKey = new Map(pairs.map(p => [p.ref.formKey, p.ref]));
    const apply = (item: CellPlacedReference): CellPlacedReference => {
      const next = byKey.get(item.formKey);
      return next ? { ...item, position: { ...next.position }, rotation: { ...next.rotation }, scale: next.scale } : item;
    };
    d.setResult(prev => prev && prev.cellFormKey === cellKey ? { ...prev, references: prev.references?.map(apply) } : prev);
    d.setSelected(prev => prev && byKey.has(prev.formKey) ? apply(prev) : prev);
    d.setRefRevision(r => r + 1);
    if (d.reloadReferences && followsMove(d.activeResult.current?.references ?? [], byKey)) {
      await d.reloadReferences().catch(e => d.appendLog('✗ reload failed: ' + errorText(e)));
    }
  }, []);
}

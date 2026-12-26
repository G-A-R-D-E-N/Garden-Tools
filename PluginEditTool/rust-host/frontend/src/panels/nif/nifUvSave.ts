import { uvSplitPlan } from '../../util/uvHost';
import type { UvEditorProps } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';
import type { UvEdits } from './nifUvEdits';

export function uvSplitter({ geo, nif, nifPath, onSaved, appendLog }: UvEditorProps, s: UvState, d: UvDerived, { refuseWhileGesture }: UvEdits) {
  const { blk, saving, setSaving, setSaveError, seams, setSeams, uvs, channel, doc } = s;
  const { vc, tris, dirtyBlocks } = d;
  const splitSeams = async () => {
    if (blk === undefined || saving || refuseWhileGesture('splitting seams')) return;
    setSaving(true);
    try {
      const plan = await uvSplitPlan(nif, vc, tris, seams);
      if (!plan.sources.length) { appendLog('✗ no seam edges to split'); return; }
      const grown = uvs.slice();
      for (const src of plan.sources) grown.push(uvs[2 * src], uvs[2 * src + 1]);
      const edits: { id: number; cat: string; key: string; value: number[] }[] = [];
      for (const b of dirtyBlocks) if (b !== blk) edits.push({ id: b, cat: 'shape', key: channel === 1 ? 'uvs2' : 'uvs', value: doc.cur[b] });
      edits.push({ id: blk, cat: 'shape', key: 'split', value: [plan.sources.length, ...plan.sources, ...plan.tris] });
      edits.push({ id: blk, cat: 'shape', key: channel === 1 ? 'uvs2' : 'uvs', value: grown });
      const res = await nif.ApplyEdits(nifPath, JSON.stringify(edits), '', geo.source ?? '');
      const ok = /set OK/.test(res);
      appendLog(ok ? `✓ split ${plan.sources.length} seam vert(s)` : `✗ split failed -- ${res}`);
      setSaveError(ok ? '' : res);
      if (ok) { setSeams(new Set<number>()); await onSaved(res); }
    } catch (e) {
      const msg = e instanceof Error ? e.message : String(e);
      appendLog('✗ split failed -- ' + msg);
      setSaveError(msg);
    } finally {
      setSaving(false);
    }
  };
  return splitSeams;
}

export function uvSaver({ geo, nif, nifPath, onSaved, appendLog }: UvEditorProps, s: UvState, d: UvDerived, { refuseWhileGesture }: UvEdits) {
  const { saving, setSaving, setSaveError, channel, doc } = s;
  const { dirty, dirtyBlocks } = d;
  const save = async () => {
    if (!dirty || saving || refuseWhileGesture('saving')) return;
    const edits = dirtyBlocks.map(b => ({ id: b, cat: 'shape', key: channel === 1 ? 'uvs2' : 'uvs', value: doc.cur[b] }));
    setSaving(true);
    try {
      const res = await nif.ApplyEdits(nifPath, JSON.stringify(edits), '', geo.source ?? '');
      const ok = /set OK/.test(res);
      appendLog(ok ? `✓ saved UVs for ${dirtyBlocks.length} shape(s)` : `✗ UV save failed -- ${res}`);
      setSaveError(ok ? '' : res);
      if (ok) await onSaved(res);
    } catch (e) {
      const msg = e instanceof Error ? e.message : String(e);
      appendLog('✗ UV save failed -- ' + msg);
      setSaveError(msg);
    } finally { setSaving(false); }
  };
  return save;
}

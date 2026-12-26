import type { RefObject } from 'react';
import type { NifHost } from '../../core/backend';
import { allVerts } from '../../util/uvMath';
import { uvOverlap, uvSeams, uvSnapPixels, uvUnwrap } from '../../util/uvHost';
import type { UvShape } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';
import type { UvEdits } from './nifUvEdits';

export interface UvToolContext {
  nif: NifHost;
  s: UvState;
  d: UvDerived;
  edits: UvEdits;
  shapeRef: RefObject<UvShape>;
  appendLog: (line: string) => void;
}

export function uvClipboardOps({ nif, s, d, edits, shapeRef, appendLog }: UvToolContext) {
  const { sel, setSel, saving, setModal, uvs, hidden, shape, clipRef, setClipCount, texelCentre } = s;
  const { tris, vis } = d;
  const { applyUvs, run, applyRemote } = edits;
  const snapToPixels = (t: HTMLImageElement) =>
    applyRemote('snap pixels', u => uvSnapPixels(nif, u, sel, t.naturalWidth, t.naturalHeight, texelCentre));
  const selectOverlap = () => {
    if (saving) return;
    setModal(null);
    const at = shape;
    void run('select overlap', async () => {
      const verts = new Set<number>();
      for (const f of await uvOverlap(nif, uvs, tris, hidden)) {
        for (let k = 0; k < 3; k++) if (vis.has(tris[3 * f + k])) verts.add(tris[3 * f + k]);
      }
      if (shapeRef.current !== at) return;
      setSel(verts);
      if (!verts.size) appendLog('✗ no overlapping faces');
    });
  };
  const copyUvs = () => { setModal(null); clipRef.current = uvs.slice(); setClipCount(uvs.length); };
  const pasteUvs = () => {
    const clip = clipRef.current;
    if (!clip || clip.length !== uvs.length) return;
    const targets = sel.size ? sel : allVerts(uvs);
    applyUvs(u => {
      const out = u.slice();
      for (const i of targets) { out[2 * i] = clip[2 * i]; out[2 * i + 1] = clip[2 * i + 1]; }
      return out;
    }, true);
  };

  return { snapToPixels, selectOverlap, copyUvs, pasteUvs };
}

export function uvPinOps({ nif, s, d, edits, shapeRef, appendLog }: UvToolContext) {
  const { sel, saving, setModal, uvs, hidden, shape, setSeams, pins, setPins } = s;
  const { tris, vis } = d;
  const { run, applyRemote } = edits;
  const markSeams = () => {
    if (saving) return;
    const at = shape;
    void run('mark seams', async () => {
      const marked = await uvSeams(nif, tris, sel, hidden);
      if (shapeRef.current !== at) return;
      setSeams(s => new Set([...s, ...marked]));
    });
  };
  const clearSeams = () => { if (!saving) setSeams(new Set<number>()); };
  const pinSel = () => { setModal(null); setPins(new Set([...pins, ...sel])); };
  const unpinSel = () => {
    setModal(null);
    if (!sel.size) { setPins(new Set<number>()); return; }
    const next = new Set(pins);
    for (const i of sel) next.delete(i);
    setPins(next);
  };
  const unwrap = () => {
    const pinned = new Map<number, [number, number]>();
    for (const i of pins) if (2 * i + 1 < uvs.length) pinned.set(i, [uvs[2 * i], uvs[2 * i + 1]]);
    if (pinned.size < 2) { appendLog('✗ unwrap needs at least two pins'); return; }
    applyRemote('unwrap', async u => {
      const info = await uvUnwrap(nif, u, shape.verts, tris, sel.size ? sel : new Set(vis), pinned);
      if (!info.unwrapped) { appendLog('✗ unwrap did not converge or its pins sit at the same UV -- nothing changed'); return null; }
      if (info.skipped) appendLog(`• unwrap skipped ${info.skipped} island(s) or region(s) without two pins`);
      return info.uvs;
    }, true);
  };

  return { markSeams, clearSeams, pinSel, unpinSel, unwrap };
}

export function exportUvPng(canvasRef: RefObject<HTMLCanvasElement | null>, blk: number | undefined, appendLog: (line: string) => void) {
  try {
    const c = canvasRef.current;
    if (!c) { appendLog('✗ export failed -- no canvas'); return; }
    const url = c.toDataURL('image/png');
    if (!url || url === 'data:,' || url.length < 32) { appendLog('✗ export failed -- the canvas has no image'); return; }
    const name = `uv-layout-${blk ?? 'shape'}.png`;
    const a = document.createElement('a');
    a.href = url;
    a.download = name;
    a.click();
    appendLog(`✓ exported ${name}`);
  } catch (e) {
    appendLog('✗ export failed -- ' + (e instanceof Error ? e.message : String(e)));
  }
}

import { uvAverage, uvPack, uvRelax, uvSmartProject, uvStitch } from '../../util/uvHost';
import type { NifHost } from '../../core/backend';
import { allOf, type UvMap, type UvShape } from './nifUvModel';
import type { UvDerived, UvState } from './useUvState';
import type { UvEdits } from './nifUvEdits';

function mergeShapes(shapes: UvShape[], from: UvMap) {
  const uvsAll: number[] = [];
  const trisAll: number[] = [];
  const spans = new Map<number, [number, number]>();
  for (const s of shapes) {
    const u = from[s.block] ?? [];
    if (!u.length) continue;
    const off = uvsAll.length >> 1;
    spans.set(s.block, [uvsAll.length, u.length]);
    for (const x of u) uvsAll.push(x);
    for (let t = 0; t + 2 < s.tris.length; t += 3) {
      if ([0, 1, 2].every(k => s.tris[t + k] < u.length >> 1)) for (let k = 0; k < 3; k++) trisAll.push(s.tris[t + k] + off);
    }
  }
  return { uvsAll, trisAll, spans };
}

function packOps(nif: NifHost, s: UvState, d: UvDerived, edits: UvEdits, appendLog: (line: string) => void) {
  const { shapes, sel, shape } = s;
  const { tris } = d;
  const { applyRemote, applyAllRemote } = edits;
  const reportNoFit = (what: string, margin: number) =>
    appendLog(`✗ ${what}: islands do not fit the tile at margin ${margin} -- nothing changed`);
  const packSel = (m: number) => applyRemote('pack', async u => {
    const next = await uvPack(nif, u, tris, sel, m);
    if (!next) reportNoFit('pack', m);
    return next;
  });
  const packAll = (m: number) => applyAllRemote('pack', async from => {
    const { uvsAll, trisAll, spans } = mergeShapes(shapes, from);
    const packed = await uvPack(nif, uvsAll, trisAll, allOf(uvsAll), m);
    if (!packed) { reportNoFit('pack', m); return null; }
    const out = new Map<number, number[]>();
    for (const [block, [at, n]] of spans) out.set(block, packed.slice(at, at + n));
    return out;
  });
  const smartSel = (margin: number) => applyRemote('smart project', async u => {
    const info = await uvSmartProject(nif, u, shape.verts, tris, sel, margin);
    if (!info.fits) { reportNoFit('smart project', margin); return null; }
    if (info.projected === 0) { appendLog('✗ smart project: no projectable islands'); return null; }
    if (info.skipped) appendLog(`• smart project skipped ${info.skipped} island(s) with cancelling normals`);
    return info.uvs;
  });
  const smartAll = (margin: number) => applyAllRemote('smart project', async from => {
    const projected = new Map<number, number[]>();
    const notes: string[] = [];
    let total = 0;
    for (const s of shapes) {
      const u = from[s.block] ?? [];
      if (!u.length) continue;
      const info = await uvSmartProject(nif, u, s.verts, s.tris, allOf(u), margin);
      if (!info.fits) { reportNoFit('smart project', margin); return null; }
      projected.set(s.block, info.uvs);
      total += info.projected;
      if (info.skipped) notes.push(`• smart project skipped ${info.skipped} island(s) with cancelling normals on ${s.name}`);
    }
    if (!total) { appendLog('✗ smart project: no shape has a projectable island -- nothing changed'); return null; }
    for (const note of notes) appendLog(note);
    return projected;
  });

  return { packSel, packAll, smartSel, smartAll };
}

export function layoutActions(nif: NifHost, s: UvState, d: UvDerived, edits: UvEdits, appendLog: (line: string) => void) {
  const { allShapes, sel, shape } = s;
  const { tris } = d;
  const { applyRemote, applyAllRemote, eachShape } = edits;
  const { packSel, packAll, smartSel, smartAll } = packOps(nif, s, d, edits, appendLog);
  return {
    onPack: (m: number) => allShapes ? packAll(m) : packSel(m),
    onAverage: () => allShapes
      ? applyAllRemote('average scale', eachShape((sh, u) => uvAverage(nif, u, sh.verts, sh.tris, allOf(u))))
      : applyRemote('average scale', u => uvAverage(nif, u, shape.verts, tris, sel)),
    onSmart: (margin: number) => allShapes ? smartAll(margin) : smartSel(margin),
    onRelax: (n: number) => allShapes
      ? applyAllRemote('relax', eachShape((sh, u) => uvRelax(nif, u, sh.tris, allOf(u), n)))
      : applyRemote('relax', u => uvRelax(nif, u, tris, sel, n)),
    onStitch: (eps: number) => allShapes
      ? applyAllRemote('stitch', eachShape((sh, u) => uvStitch(nif, u, sh.verts, sh.tris, allOf(u), eps)))
      : applyRemote('stitch', u => uvStitch(nif, u, shape.verts, tris, sel, eps))
  };
}

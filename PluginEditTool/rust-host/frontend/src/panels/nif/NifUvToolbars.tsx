import { RotateCcw, RotateCw, Save, Undo2 } from 'lucide-react';
import type { NifHost } from '../../core/backend';
import type { PivotMode } from '../../util/uvMath';
import type { Align, SelectMode } from '../../util/uvOps';
import { uvAlign, uvClamp, uvMergeCentre, uvSnapGrid, uvWeld } from '../../util/uvHost';
import { numOf } from '../../util/numInput';
import type { UvDerived, UvState } from './useUvState';
import type { UvEdits } from './nifUvEdits';
import type { UvSelection, UvTransforms } from './nifUvSelection';

export function UvShapeBar({ s, d, edits, transforms, onFrame }: {
  s: UvState;
  d: UvDerived;
  edits: UvEdits;
  transforms: UvTransforms;
  onFrame: () => void;
}) {
  const { shapes, shape, channel, sel, selectMode, setSelectMode, pickShape, doc } = s;
  const { hasUv2 } = d;
  const { pickChannel, undo, redo } = edits;
  const { startGesture, flip } = transforms;
  return (
    <div className="nif-uv-toolbar">
      <label className="nif-uv-field">Shape
        <select value={shape.block} onChange={e => pickShape(Number(e.target.value))}>
          {shapes.map(s => <option key={s.block} value={s.block}>{s.name || `shape ${s.block}`}</option>)}
        </select>
      </label>
      {hasUv2 && (
        <label className="nif-uv-field">Channel
          <select aria-label="UV channel" value={channel} onChange={e => pickChannel(Number(e.target.value))}>
            <option value={0}>UV0</option>
            <option value={1}>UV2</option>
          </select>
        </label>
      )}
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => startGesture('G')} title="Move (G)">Move</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => startGesture('S')} title="Scale (S)">Scale</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => startGesture('R')} title="Rotate (R)"><RotateCw size={13} /> Rotate</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => flip('u')} title="Flip U about 0.5">Flip U</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => flip('v')} title="Flip V about 0.5">Flip V</button>
      <button className="sidebar-action-btn" onClick={onFrame} title="Frame all (Home)">Frame</button>
      <select aria-label="Select mode" value={selectMode} onChange={e => setSelectMode(e.target.value as SelectMode)}>
        <option value="vertex">Vertex</option>
        <option value="edge">Edge</option>
        <option value="face">Face</option>
        <option value="island">Island</option>
      </select>
      <button className="sidebar-action-btn" disabled={!doc.hist.undo.length} onClick={undo} title="Undo (Ctrl+Z)"><Undo2 size={13} /> Undo</button>
      <button className="sidebar-action-btn" disabled={!doc.hist.redo.length} onClick={redo} title="Redo (Ctrl+Y)">Redo</button>
    </div>
  );
}

export function UvNumericBar({ s, transforms }: { s: UvState; transforms: UvTransforms }) {
  const { sel, xf, setXf, lock, setLock, pivotMode, setPivotMode } = s;
  const { setScale, applyNumeric } = transforms;
  return (
    <div className="nif-uv-toolbar">
      <span className="nif-uv-label">Move</span>
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Move U" value={xf.du} onChange={e => setXf({ ...xf, du: numOf(e) })} />
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Move V" value={xf.dv} onChange={e => setXf({ ...xf, dv: numOf(e) })} />
      <span className="nif-uv-label">Scale</span>
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Scale U" value={xf.sx} onChange={e => setScale('sx', numOf(e))} />
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Scale V" value={xf.sy} onChange={e => setScale('sy', numOf(e))} />
      <label className="nif-uv-check"><input type="checkbox" checked={lock} onChange={e => setLock(e.target.checked)} /> Lock</label>
      <span className="nif-uv-label">Rotate</span>
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Rotate degrees" value={xf.deg} onChange={e => setXf({ ...xf, deg: numOf(e) })} />
      <select aria-label="Pivot" value={pivotMode} onChange={e => setPivotMode(e.target.value as PivotMode)}>
        <option value="centre">Selection centre</option>
        <option value="median">Median</option>
        <option value="tile">0.5, 0.5</option>
      </select>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={applyNumeric}>Apply</button>
    </div>
  );
}

export function UvEditBar({ nif, s, d, edits, transforms, picks, snapToPixels }: {
  nif: NifHost;
  s: UvState;
  d: UvDerived;
  edits: UvEdits;
  transforms: UvTransforms;
  picks: UvSelection;
  snapToPixels: (t: HTMLImageElement) => void;
}) {
  const { sel, hidden, setHidden, weld, setWeld, alignTo, setAlignTo, snapStep, setSnapStep, texelCentre, setTexelCentre } = s;
  const { hideable, tex } = d;
  const { applyRemote } = edits;
  const { mirror } = transforms;
  const { hideSel, invertSel, linkSel } = picks;
  return (
    <div className="nif-uv-toolbar">
      <button className="sidebar-action-btn" disabled={!hideable} onClick={hideSel} title="Hide selected faces (H); select whole faces first">Hide</button>
      <button className="sidebar-action-btn" disabled={!hidden.size} onClick={() => setHidden(new Set<number>())} title="Reveal hidden faces (Alt+H)">Reveal</button>
      <button className="sidebar-action-btn" onClick={invertSel} title="Invert selection (Ctrl+I)">Invert</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={linkSel} title="Select linked (Ctrl+L)">Linked</button>
      <span className="nif-uv-label">Merge</span>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('merge', u => uvMergeCentre(nif, u, sel))}>Merge centre</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('weld', u => uvWeld(nif, u, sel, weld))}>Weld</button>
      <input className="nif-in nif-uv-num" type="number" step="any" aria-label="Weld distance" value={weld} onChange={e => setWeld(Math.max(0, numOf(e)))} />
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => mirror('u')} title="Mirror U about the selection pivot">Mirror U</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => mirror('v')} title="Mirror V about the selection pivot">Mirror V</button>
      <span className="nif-uv-label">Align</span>
      <select aria-label="Align to" value={alignTo} onChange={e => setAlignTo(e.target.value as Align)}>
        <option value="min">Min</option>
        <option value="centre">Centre</option>
        <option value="max">Max</option>
      </select>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('align', u => uvAlign(nif, u, sel, 'u', alignTo))}>Align U</button>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('align', u => uvAlign(nif, u, sel, 'v', alignTo))}>Align V</button>
      <span className="nif-uv-label">Snap</span>
      <select aria-label="Snap step" value={snapStep} onChange={e => setSnapStep(Number(e.target.value))}>
        <option value={0.125}>1/8</option>
        <option value={0.0625}>1/16</option>
        <option value={0.03125}>1/32</option>
        <option value={0.015625}>1/64</option>
        <option value={0.0078125}>1/128</option>
      </select>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('snap', u => uvSnapGrid(nif, u, sel, snapStep))}>Snap grid</button>
      <button className="sidebar-action-btn" disabled={!tex || !sel.size} onClick={() => { if (tex) snapToPixels(tex); }}>Snap pixels</button>
      <label className="nif-uv-check"><input type="checkbox" checked={texelCentre} onChange={e => setTexelCentre(e.target.checked)} /> Texel centre</label>
      <button className="sidebar-action-btn" disabled={!sel.size} onClick={() => applyRemote('clamp', u => uvClamp(nif, u, sel))}>Clamp 0-1</button>
    </div>
  );
}

export function UvFooter({ s, d, islandCount, onRevert, onSave }: {
  s: UvState;
  d: UvDerived;
  islandCount: number;
  onRevert: () => void;
  onSave: () => void;
}) {
  const { shape, uvs, sel, hidden, stretch, saveError, saving, modal, saveBusy } = s;
  const { dirty, dirtyBlocks } = d;
  return (
    <div className="nif-uv-footer">
      <span className={`nif-dirty-count ${dirty ? 'on' : ''}`}>
        {dirty ? `${dirtyBlocks.length} shape${dirtyBlocks.length > 1 ? 's' : ''} changed` : 'No changes'}
      </span>
      <span className="nif-geo-info">{`${(uvs.length >> 1).toLocaleString()} verts · ${(shape.tris.length / 3).toLocaleString()} tris · ${islandCount} island(s) · ${sel.size} selected${hidden.size ? `, ${hidden.size} hidden` : ''}`}</span>
      {stretch && <span className="nif-uv-label">Stretch: green = even texel density, red = stretched</span>}
      {saveError && <span className="papyrus-warn" title={saveError}>{`Save failed -- ${saveError.split('\n')[0]}`}</span>}
      <div className="nif-uv-actions">
        <button className="sidebar-action-btn" disabled={!dirty || saving} onClick={onRevert}><RotateCcw size={13} /> Revert</button>
        <button className="papyrus-run nif-save-btn" disabled={!dirty || saving || modal !== null} onClick={onSave}>
          <Save size={14} /> {saveBusy ? 'Saving…' : 'Save'}
        </button>
      </div>
    </div>
  );
}

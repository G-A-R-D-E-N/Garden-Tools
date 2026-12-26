import UvLayoutTools from './UvLayoutTools';
import { UvEditBar, UvFooter, UvNumericBar, UvShapeBar } from './NifUvToolbars';
import { deriveUv, useUvState } from './useUvState';
import { useUvCanvas, useUvQueries, useUvReporting } from './useUvEffects';
import { uvEdits } from './nifUvEdits';
import { uvSelection, uvTransforms } from './nifUvSelection';
import { layoutActions } from './nifUvLayout';
import { exportUvPng, uvClipboardOps, uvPinOps } from './nifUvTools';
import { uvSaver, uvSplitter } from './nifUvSave';
import { uvKeys, useUvPointer } from './nifUvInput';
import type { UvEditorProps } from './nifUvModel';

export default function NifUvEditor(props: UvEditorProps) {
  const { geo, nif, onSavingChange, appendLog } = props;
  const s = useUvState(geo, onSavingChange);
  const d = deriveUv(s);
  const q = useUvQueries(nif, s, d.tris, appendLog);
  useUvReporting(s, d.pending, props);
  const canvas = useUvCanvas(props, s, d, q);
  const { canvasRef, frameAll } = canvas;
  const edits = uvEdits(s, d, appendLog);
  const transforms = uvTransforms(s, edits, canvas);
  const picks = uvSelection(s, d, q.ids);
  const pointer = useUvPointer(s, canvas, picks, transforms.commitModal);
  const onKeyDown = uvKeys({ s, d, canvas, edits, picks, transforms });
  const tools = { nif, s, d, edits, shapeRef: q.shapeRef, appendLog };
  const clipboard = uvClipboardOps(tools);
  const pinOps = uvPinOps(tools);
  const actions = layoutActions(nif, s, d, edits, appendLog);
  const splitSeams = uvSplitter(props, s, d, edits);
  const save = uvSaver(props, s, d, edits);
  const { shape, blk, saving, sel, stretch, setStretch, allShapes, setAllShapes, seams, pins } = s;

  if (!shape) return <div className="nif-view-empty">No shapes with UVs and a block id in this NIF.</div>;

  return (
    <div className="nif-uv">
      <fieldset className="nif-uv-body" disabled={saving}>
      <UvShapeBar s={s} d={d} edits={edits} transforms={transforms} onFrame={frameAll} />
      <UvNumericBar s={s} transforms={transforms} />
      <UvEditBar nif={nif} s={s} d={d} edits={edits} transforms={transforms} picks={picks} snapToPixels={clipboard.snapToPixels} />
      <UvLayoutTools hasSel={sel.size > 0} canAverage={q.selIslandCount > 1} canPaste={d.canPaste} stretch={stretch} onStretch={setStretch}
        allShapes={allShapes} onAllShapes={setAllShapes} {...actions}
        onSelectOverlap={clipboard.selectOverlap} onCopy={clipboard.copyUvs} onPaste={clipboard.pasteUvs}
        seamCount={seams.size} onMarkSeam={pinOps.markSeams} onClearSeams={pinOps.clearSeams} onSplitSeam={splitSeams}
        pinCount={pins.size} onPin={pinOps.pinSel} onUnpin={pinOps.unpinSel} canUnwrap={pins.size > 1} onUnwrap={pinOps.unwrap}
        onExportPng={() => exportUvPng(canvasRef, blk, appendLog)} />
      <canvas ref={canvasRef} className="nif-uv-canvas" tabIndex={0}
        {...pointer} onKeyDown={onKeyDown} />
      </fieldset>
      <UvFooter s={s} d={d} islandCount={q.islandCount} onRevert={edits.revert} onSave={save} />
    </div>
  );
}

import { useEffect, useState } from 'react';
import { Shirt, X } from 'lucide-react';
import { holdUnsaved } from '../../core/unsavedWork';
import { useDialogs } from '../../core/useDialogs';
import { errorText } from '../nif/nifPanelText';
import ClothCanvas, { type BrushMode } from './ClothCanvas';
import ClothGenerateTools from './ClothGenerateTools';
import ClothLinkTools from './ClothLinkTools';
import ClothParticleTools from './ClothParticleTools';
import ClothPreviewTools from './ClothPreviewTools';
import ClothShapeTools from './ClothShapeTools';
import ClothTemplateTools from './ClothTemplateTools';
import { describeOp } from './clothClient';
import { useCloth } from './useCloth';
import { usePlayback } from './useClothPlayback';
import '../papyrus/PapyrusPanel.css';
import '../nif/NifPanel.css';
import './ClothPanel.css';

export default function ClothPanel({ onClose }: { onClose: () => void }) {
  const state = useCloth();
  const { confirm } = useDialogs();
  const { nif, view, cloth, ops, busy, error, notice } = state;
  const [pathText, setPathText] = useState('');
  const [outNif, setOutNif] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const [mode, setMode] = useState<BrushMode>('select');
  const [brushRadius, setBrushRadius] = useState(24);
  const playback = usePlayback(state.preview);

  const hasUnsaved = ops.length > 0;
  useEffect(() => (hasUnsaved ? holdUnsaved('cloth', 'cloth edits') : undefined), [hasUnsaved]);
  const effectiveMode: BrushMode = !cloth?.canPin && (mode === 'pin' || mode === 'unpin') ? 'select' : mode;

  const confirmDiscard = async (action: string) => {
    if (!ops.length) return true;
    return confirm({
      title: 'Discard pending cloth edits?',
      danger: true,
      confirmLabel: 'Discard',
      message: `${action} discards ${ops.length} pending cloth change(s).`,
    });
  };

  const handleClose = async () => {
    if (!await confirmDiscard('Closing Cloth')) return;
    onClose();
  };

  const browse = async (pick: () => Promise<string>, apply: (path: string) => void) => {
    try {
      const picked = await pick();
      if (picked) apply(picked);
    } catch (e) {
      state.setError(errorText(e));
    }
  };
  const open = async (path: string) => {
    if (!await confirmDiscard('Opening another NIF')) return;
    setPathText(path);
    await state.load(path, 0);
  };

  const stroke = (indices: number[]) => {
    if (busy) return;
    if (effectiveMode === 'pin' || effectiveMode === 'unpin') {
      if (!cloth?.canPin) return;
      void state.addOps([{ op: 'pin', cloth: state.clothIndex, indices: indices.sort((a, b) => a - b), pinned: effectiveMode === 'pin' }]);
      return;
    }
    const next = new Set(state.selected);
    for (const index of indices) {
      if (effectiveMode === 'select') next.add(index);
      else next.delete(index);
    }
    state.setSelected(next);
  };

  return (
    <div className="papyrus-overlay">
      <div className="papyrus-modal glass-panel cloth-panel">
        <div className="papyrus-header">
          <span className="papyrus-title"><Shirt size={16} /> Cloth</span>
          <button className="papyrus-close" onClick={() => void handleClose()} title="Close"><X size={16} /></button>
        </div>
        {!nif ? <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div> : null}
        <div className="cloth-bar">
          <input className="nif-in" aria-label="NIF path" placeholder="NIF with cloth" value={pathText}
                 onChange={event => setPathText(event.target.value)} />
          <button className="sidebar-action-btn" disabled={!nif || busy}
                  onClick={() => nif && void browse(() => nif.BrowseForFile('Select a NIF with cloth', 'NIF mesh (*.nif)|*.nif|All files|*.*'), p => void open(p))}>Browse</button>
          <button className="sidebar-action-btn" disabled={!nif || busy || !pathText.trim()} onClick={() => void open(pathText.trim())}>Open</button>
          {view && view.blocks > 1 ? (
            <select className="nif-in nif-num" aria-label="Cloth block" value={state.block} disabled={busy || ops.length > 0}
                    onChange={event => void state.load(state.path, Number(event.target.value))}>
              {Array.from({ length: view.blocks }, (_, i) => <option key={i} value={i}>Block {i + 1}</option>)}
            </select>
          ) : null}
          {view && view.cloths.length > 1 ? (
            <select className="nif-in nif-num" aria-label="Sim cloth" value={state.clothIndex} disabled={busy}
                    onChange={event => state.chooseCloth(Number(event.target.value))}>
              {view.cloths.map((c, i) => <option key={i} value={i}>{c.name || `Cloth ${i + 1}`}</option>)}
            </select>
          ) : null}
        </div>
        {view && view.blocks === 0 ? (
          <div className="papyrus-warn">
            This NIF has no cloth data. Cloth can be copied from a NIF built on the same cloth bones.
            <button className="sidebar-action-btn" disabled={busy}
                    onClick={() => void state.attach(outNif.trim(), overwrite)}>Add cloth from a NIF</button>
          </div>
        ) : null}
        {view && view.blocks === 0 ? (
          <ClothGenerateTools key={state.path} state={state} outNif={outNif.trim()} overwrite={overwrite} />
        ) : null}
        {cloth && view ? (
          <div className="cloth-body">
            <ClothCanvas cloth={cloth} collidables={view.collidables} frame={playback.frame} selected={state.selected}
                         mode={effectiveMode} brushRadius={brushRadius} disabled={busy} onStroke={stroke} />
            <div className="cloth-tools">
              <ClothParticleTools state={state} cloth={cloth} mode={effectiveMode} brushRadius={brushRadius}
                                  onMode={setMode} onBrushRadius={setBrushRadius} />
              <ClothLinkTools state={state} cloth={cloth} />
              <ClothShapeTools state={state} cloth={cloth} />
              <ClothTemplateTools state={state} cloth={cloth} />
              <ClothPreviewTools state={state} index={playback.index} />
            </div>
          </div>
        ) : null}
        <div className="cloth-footer">
          {view && view.blocks > 0 ? (
            <details>
              <summary>{ops.length} pending change(s)</summary>
              <ol aria-label="Pending changes">{ops.map((op, i) => <li key={i}>{describeOp(op)}</li>)}</ol>
            </details>
          ) : null}
          {view ? (
            <div className="cloth-bar">
              {view.blocks > 0 ? (
                <button className="sidebar-action-btn" disabled={busy || !ops.length} onClick={() => void state.undo()}>Undo</button>
              ) : null}
              <input className="nif-in" aria-label="Output NIF" placeholder="Output NIF (empty saves in place)" value={outNif}
                     onChange={event => setOutNif(event.target.value)} />
              <button className="sidebar-action-btn" disabled={busy}
                      onClick={() => nif && void browse(() => nif.BrowseForSave('Save NIF as', 'NIF mesh (*.nif)|*.nif'), setOutNif)}>Save as</button>
              <label className="cloth-field">
                <input type="checkbox" checked={overwrite} onChange={event => setOverwrite(event.target.checked)} />
                Overwrite
              </label>
              {view.blocks > 0 ? (
                <button className="sidebar-action-btn" disabled={busy || !ops.length}
                        onClick={() => void state.save(outNif.trim(), overwrite)}>Save</button>
              ) : null}
            </div>
          ) : null}
          {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
          {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
        </div>
      </div>
    </div>
  );
}

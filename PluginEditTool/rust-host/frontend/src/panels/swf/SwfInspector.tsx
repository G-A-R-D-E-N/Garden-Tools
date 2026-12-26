import { AlertTriangle, Box, Image, Type } from 'lucide-react';
export interface SwfActionTag { tagIndex: number; code: number; insideSprite: boolean }

function UnitField({ label, value, unit, onChange }: { label: string; value: string; unit?: string; onChange: (value: string) => void }) {
  return (
    <label className="swf-field">
      <span>{label}</span>
      <span className="swf-unit">
        <input aria-label={label} value={value} onChange={event => onChange(event.target.value)} />
        {unit && <em>{unit}</em>}
      </span>
    </label>
  );
}

export interface SwfInspectorProps {
  editTag: number | null;
  placementTag: number | null;
  editText: { text: string; color: string; x0: number; x1: number; y0: number; y1: number };
  setEditText: React.Dispatch<React.SetStateAction<{ text: string; color: string; x0: number; x1: number; y0: number; y1: number }>>;
  boundsDraft: { x0: string; x1: string; y0: string; y1: string };
  setBoundsDraft: (next: { x0: string; x1: string; y0: string; y1: string }) => void;
  applyEditText: () => Promise<void>;
  placementDepth: number;
  setPlacementDepth: (next: number) => void;
  applyDepth: () => Promise<void>;
  matrixDraft: { x: string; y: string; scaleX: string; scaleY: string; rotate0: string; rotate1: string };
  setMatrixDraft: (next: { x: string; y: string; scaleX: string; scaleY: string; rotate0: string; rotate1: string }) => void;
  applyTransform: () => Promise<void>;
  insertKeyframe: () => Promise<void>;
  frame: number;
  shapeSvg: string;
  bitmapSrc: string;
  footer?: React.ReactNode;
}

export function SwfInspector({
  editTag,
  placementTag,
  editText,
  setEditText,
  boundsDraft,
  setBoundsDraft,
  applyEditText,
  placementDepth,
  setPlacementDepth,
  applyDepth,
  matrixDraft,
  setMatrixDraft,
  applyTransform,
  insertKeyframe,
  frame,
  shapeSvg,
  bitmapSrc,
  footer,
}: SwfInspectorProps) {
  return (
    <aside className="swf-inspector" aria-label="Properties">
      <h4>Properties</h4>
      {editTag === null && placementTag === null && (
        <p className="swf-hint">Pick a text field in the library, or click an object on the stage or in the list, to edit it here.</p>
      )}
      {editTag !== null && (
        <section className="swf-card">
          <header><Type size={14} /><h5>Text field</h5><span className="swf-muted">tag {editTag}</span></header>
          <div className="swf-field swf-field-wide">
            <label htmlFor="swf-edit-text">Text</label>
            <textarea id="swf-edit-text" rows={3} value={editText.text} onChange={event => setEditText({ ...editText, text: event.target.value })} />
          </div>
          <UnitField label="Colour" value={editText.color} onChange={color => setEditText({ ...editText, color })} />
          <div className="swf-grid">
            <UnitField label="Left" unit="px" value={boundsDraft.x0} onChange={x0 => setBoundsDraft({ ...boundsDraft, x0 })} />
            <UnitField label="Right" unit="px" value={boundsDraft.x1} onChange={x1 => setBoundsDraft({ ...boundsDraft, x1 })} />
            <UnitField label="Top" unit="px" value={boundsDraft.y0} onChange={y0 => setBoundsDraft({ ...boundsDraft, y0 })} />
            <UnitField label="Bottom" unit="px" value={boundsDraft.y1} onChange={y1 => setBoundsDraft({ ...boundsDraft, y1 })} />
          </div>
          <div className="swf-row"><button type="button" className="button button-primary" onClick={() => void applyEditText()}>Apply</button></div>
        </section>
      )}
      {placementTag !== null && (
        <section className="swf-card">
          <header><Box size={14} /><h5>Placed object</h5><span className="swf-muted">tag {placementTag}</span></header>
          <div className="swf-row">
            <div className="swf-field">
              <label htmlFor="swf-depth">Depth</label>
              <input id="swf-depth" type="number" min={0} value={placementDepth} onChange={event => setPlacementDepth(Number(event.target.value))} />
            </div>
            <button type="button" className="button" onClick={() => void applyDepth()}>Apply depth</button>
          </div>
          <div className="swf-grid">
            <UnitField label="X" unit="px" value={matrixDraft.x} onChange={x => setMatrixDraft({ ...matrixDraft, x })} />
            <UnitField label="Y" unit="px" value={matrixDraft.y} onChange={y => setMatrixDraft({ ...matrixDraft, y })} />
            <UnitField label="Scale X" unit="×" value={matrixDraft.scaleX} onChange={scaleX => setMatrixDraft({ ...matrixDraft, scaleX })} />
            <UnitField label="Scale Y" unit="×" value={matrixDraft.scaleY} onChange={scaleY => setMatrixDraft({ ...matrixDraft, scaleY })} />
            <UnitField label="Rotate/skew 0" value={matrixDraft.rotate0} onChange={rotate0 => setMatrixDraft({ ...matrixDraft, rotate0 })} />
            <UnitField label="Rotate/skew 1" value={matrixDraft.rotate1} onChange={rotate1 => setMatrixDraft({ ...matrixDraft, rotate1 })} />
          </div>
          <div className="swf-row">
            <button type="button" className="button button-primary" onClick={() => void applyTransform()}>Apply transform</button>
            <button type="button" className="button" onClick={() => void insertKeyframe()}>Keyframe at frame {frame}</button>
          </div>
        </section>
      )}
      {(shapeSvg || bitmapSrc) && (
        <section className="swf-card">
          <header><Image size={14} /><h5>Character preview</h5></header>
          <div className="swf-checker">
            {shapeSvg && <img className="swf-shape" alt="Shape preview" src={`data:image/svg+xml;utf8,${encodeURIComponent(shapeSvg)}`} />}
            {bitmapSrc && <img className="swf-bitmap" alt="Bitmap preview" src={bitmapSrc} />}
          </div>
        </section>
      )}
      {footer}
    </aside>
  );
}

export interface SwfReportPageProps {
  opened: boolean;
  active: boolean;
  inspectError: string;
  inspectText: string;
  actionTags: SwfActionTag[];
  avm1: { tagIndex: number; text: string } | null;
  avm1Error: string;
  pickActionTag: (item: SwfActionTag) => Promise<void>;
}

export function SwfReportPage({
  opened,
  active,
  inspectError,
  inspectText,
  actionTags,
  avm1,
  avm1Error,
  pickActionTag,
}: SwfReportPageProps) {
  return (
    <div className="swf-page swf-report" hidden={!opened || !active}>
      <section className="swf-report-main" aria-label="Inspect">
        <h4>Movie report</h4>
        {inspectError && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {inspectError}</div>}
        <pre aria-label="inspect text">{inspectText}</pre>
      </section>
      <section className="swf-report-side" aria-label="AVM1 actions">
        <h4>ActionScript 2 actions</h4>
        {!inspectError && actionTags.length === 0 && <p className="swf-hint">This movie has no ActionScript 2 (DoAction or DoInitAction) tags.</p>}
        <ul className="swf-list">
          {actionTags.map(item => (
            <li key={item.tagIndex}>
              <button type="button" className="swf-item" aria-pressed={avm1?.tagIndex === item.tagIndex} onClick={() => void pickActionTag(item)}>
                <span>{item.code === 59 ? 'DoInitAction' : 'DoAction'} @{item.tagIndex}{item.insideSprite ? ' in sprite' : ''}</span>
              </button>
            </li>
          ))}
        </ul>
        {avm1Error && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {avm1Error}</div>}
        {avm1 && (
          <>
            <h5>Tag {avm1.tagIndex}</h5>
            <pre aria-label="avm1 disassembly">{avm1.text}</pre>
          </>
        )}
      </section>
    </div>
  );
}

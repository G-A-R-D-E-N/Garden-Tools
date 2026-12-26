import { NOT_GAME_CHECKED } from '../../../nifmodes/segmentsModel';
import { boneOptions } from '../skinToolsShared';
import { PAINT_TOOLS, isMaskTool, segmentColour, type PaintDisplay, type PaintFalloff } from './paintModel';
import type { PaintSession } from './usePaintSession';

const cssColour = (colour: number[]) => `rgb(${colour.map(c => Math.round(c * 255)).join(',')})`;

function NumberField({ label, value, step, min, max, onChange }: {
  label: string; value: number; step: number; min: number; max?: number; onChange: (value: number) => void;
}) {
  return (
    <label className="paint-field">
      <span>{label}</span>
      <input type="number" aria-label={label} value={Number.isFinite(value) ? value : ''} step={step} min={min} max={max}
        onChange={e => onChange(e.target.value === '' ? NaN : Number(e.target.value))} />
    </label>
  );
}

function SegmentControls({ session }: { session: PaintSession }) {
  const { table, settings, change } = session;
  if (!table?.segments.length) return <p className="paint-note">This shape has no dismemberment segments.</p>;
  const subs = table.segments[settings.segment]?.subSegments ?? [];
  return (
    <>
      <label className="paint-field">
        <span>Segment</span>
        <select aria-label="Segment" value={settings.segment} onChange={e => change({ segment: Number(e.target.value) })}>
          {table.segments.map((segment, i) => <option key={i} value={i}>Segment {i} ({segment.primitives} tris)</option>)}
        </select>
      </label>
      {subs.length > 0 && (
        <label className="paint-field">
          <span>Sub-segment</span>
          <select aria-label="Sub-segment" value={settings.subSegment ?? 0} onChange={e => change({ subSegment: Number(e.target.value) })}>
            {subs.map((sub, i) => <option key={i} value={i}>Sub-segment {i} ({sub.primitives} tris)</option>)}
          </select>
        </label>
      )}
      <div className="paint-legend">
        {table.segments.map((_, i) => (
          <span key={i}><i style={{ background: cssColour(segmentColour(i, -1)) }} />{i}</span>
        ))}
      </div>
      <p className="paint-note">{NOT_GAME_CHECKED}</p>
    </>
  );
}

function WeightControls({ session }: { session: PaintSession }) {
  const { settings, change, shape } = session;
  const bones = shape?.skin?.bones.map(b => b.name) ?? [];
  const tool = settings.tool;
  const toggleLock = (bone: number, on: boolean) =>
    change({ locked: on ? [...settings.locked, bone] : settings.locked.filter(b => b !== bone) });
  return (
    <>
      <label className="paint-field">
        <span>Bone</span>
        <select aria-label="Bone" value={settings.bone} onChange={e => change({ bone: Number(e.target.value) })}>
          {boneOptions(bones)}
        </select>
      </label>
      {!isMaskTool(tool) && (<>
        <NumberField label="Strength" value={settings.strength} step={0.05} min={0} max={1} onChange={strength => change({ strength })} />
        {(tool === 'replace' || tool === 'gradient' || tool === 'flood') && (
          <NumberField label={tool === 'gradient' ? 'End weight' : 'Target weight'} value={settings.target} step={0.05} min={0} max={1}
            onChange={target => change({ target })} />
        )}
        {tool === 'gradient' && (
          <NumberField label="Start weight" value={settings.start} step={0.05} min={0} max={1} onChange={start => change({ start })} />
        )}
        {tool !== 'flood' && (
          <label className="paint-field">
            <span>Falloff</span>
            <select aria-label="Falloff" value={settings.falloff} onChange={e => change({ falloff: e.target.value as PaintFalloff })}>
              <option value="smoothstep">Smoothstep</option>
              <option value="linear">Linear</option>
              <option value="constant">Constant</option>
            </select>
          </label>
        )}
      </>)}
      <fieldset className="paint-locks">
        <legend>Locked bones</legend>
        {bones.map((name, i) => (
          <label key={i}>
            <input type="checkbox" checked={settings.locked.includes(i)} onChange={e => toggleLock(i, e.target.checked)} />
            {name || `bone ${i}`}
          </label>
        ))}
      </fieldset>
    </>
  );
}

export default function PaintControls({ session }: { session: PaintSession }) {
  const {
    loaded, block, settings, change, display, setDisplay, wireframe, setWireframe, reference, setReference, masked, clearMask,
    busy, loadReference, pickShape,
  } = session;
  if (!loaded) return null;
  const hint = PAINT_TOOLS.find(t => t.id === settings.tool)?.hint;
  return (
    <div className="paint-controls">
      <label className="paint-field">
        <span>Shape</span>
        <select aria-label="Shape" value={block} disabled={busy} onChange={e => void pickShape(Number(e.target.value))}>
          {loaded.geo.shapes.filter(s => s.block !== undefined).map(s => (
            <option key={s.block} value={s.block}>{s.name || `block ${s.block}`}</option>
          ))}
        </select>
      </label>
      <div className="paint-tools" role="group" aria-label="Paint tool">
        {PAINT_TOOLS.map(tool => (
          <button key={tool.id} type="button" className={`sidebar-action-btn ${settings.tool === tool.id ? 'active' : ''}`}
            aria-pressed={settings.tool === tool.id} title={tool.hint} onClick={() => change({ tool: tool.id })}>{tool.label}</button>
        ))}
      </div>
      <p className="paint-note">{hint}</p>
      <NumberField label="Radius" value={settings.radius} step={Math.max(settings.radius / 10, 0.001)} min={0}
        onChange={radius => change({ radius })} />
      {settings.tool === 'segment' ? <SegmentControls session={session} /> : <WeightControls session={session} />}
      <div className="paint-row">
        <span>{masked?.size ?? 0} masked</span>
        <button type="button" className="sidebar-action-btn" onClick={clearMask} disabled={!masked?.size}>Clear mask</button>
      </div>
      <label className="paint-field">
        <span>Display</span>
        <select aria-label="Display" value={display} onChange={e => setDisplay(e.target.value as PaintDisplay)}>
          <option value="weights">Weight heatmap</option>
          <option value="segments">Segments</option>
          <option value="plain">Plain</option>
        </select>
      </label>
      <label className="paint-check">
        <input type="checkbox" checked={wireframe} onChange={e => setWireframe(e.target.checked)} /> Wireframe
      </label>
      <div className="paint-row">
        <button type="button" className="sidebar-action-btn" onClick={() => void loadReference()} disabled={busy}>Reference body…</button>
        {reference && <button type="button" className="sidebar-action-btn" onClick={() => setReference(null)}>Hide</button>}
      </div>
      <p className="paint-note">
        The NIF file changes only on Save. Drag on the mesh to paint, drag beside it or Alt-drag to orbit, [ and ] to
        resize.
      </p>
    </div>
  );
}

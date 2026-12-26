import { useState } from 'react';
import RecordPicker from '../../record/RecordPicker';
import { TOOLS, type Brush, type LandTool } from './landBrush';
import { TEXTURE_LIMIT, type LandscapeTexture, type QuadrantSlots } from './landModel';
import './LandscapePanel.css';

function BrushSlider({ label, min, max, step, value, onValue, text }: {
  label: string; min: number; max: number; step: number; value: number; onValue: (v: number) => void; text: string;
}) {
  return (
    <label>
      <span>{label}</span>
      <input type="range" aria-label={label} min={min} max={max} step={step} value={value} onChange={e => onValue(Number(e.target.value))} />
      <span>{text}</span>
    </label>
  );
}

function BrushSliders({ brush, onBrush }: { brush: Brush; onBrush: (brush: Brush) => void }) {
  return (
    <div className="landscape-row">
      <BrushSlider label="Radius" min={64} max={4096} step={32} value={brush.radius}
        onValue={radius => onBrush({ ...brush, radius })} text={`${brush.radius}`} />
      <BrushSlider label="Falloff" min={0} max={100} step={1} value={Math.round(brush.falloff * 100)}
        onValue={v => onBrush({ ...brush, falloff: v / 100 })} text={`${Math.round(brush.falloff * 100)}%`} />
      <BrushSlider label="Strength" min={1} max={100} step={1} value={Math.round(brush.strength * 100)}
        onValue={v => onBrush({ ...brush, strength: v / 100 })} text={`${Math.round(brush.strength * 100)}%`} />
    </div>
  );
}

function QuadrantSlotList({ slots, texture, onTexture }: {
  slots: QuadrantSlots[];
  texture: LandscapeTexture | null;
  onTexture: (texture: LandscapeTexture) => void;
}) {
  return (
    <div className="landscape-slots" aria-label="Quadrant texture slots">
      {slots.map(slot => (
        <div key={slot.quadrant} className={`landscape-slot${slot.over ? ' over' : slot.full ? ' full' : ''}`}>
          <strong>{slot.name}</strong>
          <span className="landscape-count" title={slot.over ? 'Over the limit already in the plugin; no more can be added.' : undefined}>
            {slot.used}/{TEXTURE_LIMIT}
          </span>
          {slot.textures.map(item => (
            <button type="button" key={item.texture}
              className={`landscape-chip${texture?.key === item.texture ? ' selected' : ''}`}
              title={item.base ? 'Base texture' : 'Blended layer'}
              onClick={() => onTexture({ key: item.texture, name: item.name })}>
              {item.name || item.texture}{item.base ? ' (base)' : ''}
            </button>
          ))}
        </div>
      ))}
    </div>
  );
}

export default function LandscapePanel({
  active, onToggle, tool, onTool, brush, onBrush, color, onColor, texture, onTexture, slots, hasPaint, notice,
}: {
  active: boolean;
  onToggle: () => void;
  tool: LandTool;
  onTool: (tool: LandTool) => void;
  brush: Brush;
  onBrush: (brush: Brush) => void;
  color: string;
  onColor: (hex: string) => void;
  texture: LandscapeTexture | null;
  onTexture: (texture: LandscapeTexture) => void;
  slots: QuadrantSlots[];
  hasPaint: boolean;
  notice: string | null;
}) {
  const [picking, setPicking] = useState(false);
  const painting = tool === 'texture' || tool === 'color';

  return (
    <div className="cell-edit cell-edit-stacked landscape-panel">
      <div className="cell-layers-head"><span>Landscape</span></div>
      <div className="landscape-row">
        <button type="button" aria-pressed={active} className={active ? 'active' : ''} onClick={onToggle}>
          {active ? 'Landscape mode on' : 'Landscape mode off'} (H)
        </button>
        <span className="landscape-note">Left drag on the terrain edits it; hold Alt to orbit.</span>
      </div>
      <div className="landscape-tools" role="group" aria-label="Landscape tool">
        {TOOLS.map(item => (
          <button type="button" key={item.id} aria-pressed={tool === item.id} className={tool === item.id ? 'active' : ''}
            disabled={(item.id === 'texture' || item.id === 'color') && !hasPaint} onClick={() => onTool(item.id)}>
            {item.label}
          </button>
        ))}
      </div>
      <BrushSliders brush={brush} onBrush={onBrush} />
      {painting && (
        <div className="landscape-row">
          {tool === 'color' && <label><span>Colour</span><input type="color" aria-label="Vertex colour" value={color} onChange={e => onColor(e.target.value)} /></label>}
          {tool === 'texture' && (
            <>
              <span>{texture ? `Texture: ${texture.name || texture.key}` : 'No texture picked'}</span>
              <button type="button" onClick={() => setPicking(true)}>Pick texture</button>
            </>
          )}
        </div>
      )}
      {!hasPaint && <div className="landscape-note">This cell has no readable texture or colour data, so only the height tools work.</div>}
      {hasPaint && <QuadrantSlotList slots={slots} texture={texture} onTexture={onTexture} />}
      {notice && <div className="papyrus-warn">{notice}</div>}
      {picking && (
        <RecordPicker
          title="Landscape texture" refType="LTEX" refTypes="LTEX"
          onPick={(formKey) => { setPicking(false); onTexture({ key: formKey, name: '' }); }}
          onClose={() => setPicking(false)}
        />
      )}
    </div>
  );
}

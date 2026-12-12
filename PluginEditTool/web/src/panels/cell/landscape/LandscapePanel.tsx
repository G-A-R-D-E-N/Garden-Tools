import { useState } from 'react';
import RecordPicker from '../../record/RecordPicker';
import { TOOLS, type Brush, type LandTool } from './landBrush';
import { TEXTURE_LIMIT, type LandscapeTexture, type QuadrantSlots } from './landModel';
import './LandscapePanel.css';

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
  const slider = (label: string, min: number, max: number, step: number, value: number, set: (v: number) => void, text: string) => (
    <label>
      <span>{label}</span>
      <input type="range" aria-label={label} min={min} max={max} step={step} value={value} onChange={e => set(Number(e.target.value))} />
      <span>{text}</span>
    </label>
  );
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
      <div className="landscape-row">
        {slider('Radius', 64, 4096, 32, brush.radius, radius => onBrush({ ...brush, radius }), `${brush.radius}`)}
        {slider('Falloff', 0, 100, 1, Math.round(brush.falloff * 100), v => onBrush({ ...brush, falloff: v / 100 }), `${Math.round(brush.falloff * 100)}%`)}
        {slider('Strength', 1, 100, 1, Math.round(brush.strength * 100), v => onBrush({ ...brush, strength: v / 100 }), `${Math.round(brush.strength * 100)}%`)}
      </div>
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
      {hasPaint && (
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
      )}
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

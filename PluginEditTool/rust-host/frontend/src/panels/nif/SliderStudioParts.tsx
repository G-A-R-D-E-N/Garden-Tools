import { RotateCcw } from 'lucide-react';
import {
  formatBox, type BatchReport, type PresetSize, type StudioReport, type StudioSlider,
} from './sliderStudioClient';
import { PERCENT, SIZE_LABEL, batchKey, changedFromDefault, valueOf, type ValueMap } from './sliderStudioModel';

export function PreviewTable({ report, title }: { report: StudioReport | null; title: string }) {
  if (report === null) return null;
  return (
    <table className="slider-studio-table" aria-label={title}>
      <thead>
        <tr><th>Shape</th><th>Moved</th><th>Largest move</th><th>UVs moved</th><th>Triangles zapped</th><th>Bounds after</th></tr>
      </thead>
      <tbody>
        {report.shapes.length === 0 ? <tr><td colSpan={6}>No vertex moves</td></tr> : null}
        {report.shapes.map(shape => (
          <tr key={shape.block}>
            <td>{shape.name}</td>
            <td>{shape.moved}</td>
            <td>{shape.maxMove.toFixed(3)}</td>
            <td>{shape.uvMoved}</td>
            <td>{shape.removedTriangles}</td>
            <td>{formatBox(shape.afterMin, shape.afterMax)}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

function sliderTag(slider: StudioSlider): string {
  if (!slider.usable) return 'not applied';
  return [slider.kind === 'morph' ? '' : slider.kind, slider.invert ? 'inverted' : '', slider.hidden ? 'hidden' : '']
    .filter(Boolean).join(', ');
}

export interface SliderRowProps {
  slider: StudioSlider;
  display: string;
  values: ValueMap;
  sizes: PresetSize[];
  disabled: boolean;
  onMove: (name: string, size: PresetSize, percent: number) => void;
  onReset: (slider: StudioSlider) => void;
}

export function SliderRow({ slider, display, values, sizes, disabled, onMove, onReset }: SliderRowProps) {
  const tag = sliderTag(slider);
  const off = disabled || !slider.usable;
  const changed = changedFromDefault(slider, values);
  return (
    <li className={`slider-studio-row${changed ? ' changed' : ''}${slider.usable ? '' : ' unusable'}`}
        title={slider.usable ? `${slider.name}: moves ${slider.shapes.join(', ')}` : slider.refusal}>
      <span className="slider-studio-name">
        {display}
        {tag ? <span className="slider-studio-tag"> ({tag})</span> : null}
      </span>
      <span className="slider-studio-controls">
        {sizes.map(size => {
          const label = sizes.length > 1 ? ` ${SIZE_LABEL[size]}` : '';
          const value = valueOf(values, slider.name, size);
          return slider.kind === 'zap' ? (
            <label key={size} className="slider-studio-zap">
              <input type="checkbox" checked={value > 0} disabled={off} aria-label={`Zap ${display}${label}`}
                     onChange={e => onMove(slider.name, size, e.target.checked ? PERCENT : 0)} />
              {sizes.length > 1 ? SIZE_LABEL[size] : 'zap'}
            </label>
          ) : (
            <span key={size} className="slider-studio-pair">
              {sizes.length > 1 ? <span className="slider-studio-size">{SIZE_LABEL[size]}</span> : null}
              <input type="range" min={0} max={PERCENT} step={1} value={value} disabled={off}
                     aria-label={`Slider ${display}${label}`} onChange={e => onMove(slider.name, size, Number(e.target.value))} />
              <input type="number" className="nif-in slider-studio-num" min={0} max={PERCENT} step={1} value={value}
                     disabled={off} aria-label={`Value ${display}${label}`}
                     onChange={e => onMove(slider.name, size, Number(e.target.value))} />
            </span>
          );
        })}
      </span>
      <button className="slider-studio-reset" disabled={off || !changed} onClick={() => onReset(slider)}
              aria-label={`Reset ${display}`} title="Back to the .osp default"><RotateCcw size={12} /></button>
    </li>
  );
}

export function BatchTable({ report, chosen, onToggle, disabled }: {
  report: BatchReport | null;
  chosen: ReadonlySet<string>;
  onToggle: (key: string) => void;
  disabled: boolean;
}) {
  if (report === null) return null;
  return (
    <table className="slider-studio-table" aria-label="Batch result">
      <thead>
        <tr><th>Build</th><th>Set</th><th>Output</th><th>Result</th></tr>
      </thead>
      <tbody>
        {report.sets.map(entry => {
          const key = batchKey(entry.osp, entry.set);
          return (
            <tr key={key}>
              <td>
                <input type="checkbox" checked={chosen.has(key)} disabled={disabled || !entry.ok}
                       aria-label={`Build ${entry.set}`} onChange={() => onToggle(key)} />
              </td>
              <td>{entry.set}</td>
              <td>{entry.output}</td>
              <td>{entry.ok ? `${entry.moved} vertices moved` : entry.error}</td>
            </tr>
          );
        })}
        {report.missingSets.map(set => <tr key={`missing:${set}`}><td /><td>{set}</td><td /><td>not in any .osp</td></tr>)}
      </tbody>
    </table>
  );
}

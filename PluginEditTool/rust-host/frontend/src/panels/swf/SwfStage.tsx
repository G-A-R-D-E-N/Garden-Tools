import { ChevronLeft, ChevronRight } from 'lucide-react';
import { stageSize, type InstanceRow } from './swfModel';
import type { SwfMovie } from './useSwfMovie';

function highlightedInstance({ instances, placements }: SwfMovie) {
  const { placementTag, pickedInstance } = placements;
  const selected = placements.placements.find(item => item.tagIndex === placementTag);
  const depthMatches = selected
    ? instances.filter(row => row.depth === selected.depth && row.character === selected.character)
    : [];
  return placementTag === null ? null : pickedInstance ?? (depthMatches.length === 1 ? depthMatches[0].instanceId : null);
}

function FrameOutlines({ instances, size, highlighted, onPick }: {
  instances: InstanceRow[];
  size: ReturnType<typeof stageSize>;
  highlighted: number | null;
  onPick: (row: InstanceRow) => void;
}) {
  return instances.filter(row => row.hasBounds).map(row => (
    <button
      type="button"
      key={`box-${row.instanceId}`}
      className={`swf-box${row.instanceId === highlighted ? ' is-selected' : ''}`}
      data-testid={`swf-box-${row.instanceId}`}
      title={`${row.name || 'unnamed'} at depth ${row.depth}`}
      onClick={() => onPick(row)}
      style={size ? {
        left: `${(row.boundsX / size.width) * 100}%`, top: `${(row.boundsY / size.height) * 100}%`,
        width: `${(Math.max(2, row.boundsWidth) / size.width) * 100}%`, height: `${(Math.max(2, row.boundsHeight) / size.height) * 100}%`,
      } : {
        left: `${row.boundsX}px`, top: `${row.boundsY}px`,
        width: `${Math.max(2, row.boundsWidth)}px`, height: `${Math.max(2, row.boundsHeight)}px`,
      }}
    >
      <span>{row.depth}</span>
    </button>
  ));
}

const typedNumber = (raw: string, apply: (next: number) => unknown) => {
  const next = Number(raw);
  if (raw !== '' && Number.isFinite(next)) void apply(next);
};

export function SwfStage({ movie }: { movie: SwfMovie }) {
  const { timeline, frame, instances, pickFrame } = movie;
  const { rootFrames, previewFrame, frameSvg, showFrame } = movie.preview;
  const { pickInstance } = movie.placements;
  const size = stageSize(frameSvg);
  const boxesMatchPreview = timeline === 0 && frame === previewFrame;
  const highlighted = highlightedInstance(movie);
  const frameImage = frameSvg
    ? <img className="swf-frame-image" alt="Frame preview" src={`data:image/svg+xml;utf8,${encodeURIComponent(frameSvg)}`} />
    : null;

  return (
    <main className="swf-centre">
      <div className="swf-bar">
        <strong>Stage</strong>
        {size && <span className="swf-muted">{size.width} × {size.height} px</span>}
        <div className="swf-stepper">
          <button type="button" className="button" onClick={() => void showFrame(previewFrame - 1)} disabled={previewFrame <= 0}><ChevronLeft size={14} /> Previous</button>
          <span className="swf-muted">Frame</span>
          <input
            type="number"
            min={0}
            max={Math.max(0, rootFrames - 1)}
            aria-label="Preview frame"
            value={previewFrame}
            onChange={event => typedNumber(event.target.value, showFrame)}
          />
          <span className="swf-muted">of {rootFrames}, counted from 0</span>
          <button type="button" className="button" onClick={() => void showFrame(previewFrame + 1)} disabled={previewFrame >= rootFrames - 1}>Next <ChevronRight size={14} /></button>
        </div>
      </div>
      <div className="swf-stage" aria-label="bounds">
        <div className={size ? 'swf-canvas' : undefined}>
          {frameImage}
          {boxesMatchPreview && <FrameOutlines instances={instances} size={size} highlighted={highlighted} onPick={pickInstance} />}
        </div>
      </div>
      {!boxesMatchPreview && <p className="swf-hint">Object outlines show when the list below is on timeline 0 at the frame shown on the stage.</p>}
      <div className="swf-bar">
        <strong>Objects on</strong>
        <label>Timeline <input type="number" min={0} value={timeline} onChange={event => typedNumber(event.target.value, next => pickFrame(next, 0))} /></label>
        <label>Frame <input type="number" min={0} value={frame} onChange={event => typedNumber(event.target.value, next => pickFrame(timeline, next))} /></label>
        <span className="swf-muted">Timeline 0 is the main movie. Higher numbers step through the sprites.</span>
      </div>
      <div className="swf-table-wrap">
        <table className="swf-table">
          <thead><tr><th>Depth</th><th>Character</th><th>Name</th><th>X</th><th>Y</th><th>Scale</th><th>Rotate</th></tr></thead>
          <tbody>
            {instances.map(row => (
              <tr key={row.instanceId} data-testid={`swf-row-${row.instanceId}`} onClick={() => pickInstance(row)}
                className={row.instanceId === highlighted ? 'is-selected' : undefined}>
                <td>{row.depth}</td><td>{row.character}</td><td>{row.name}</td>
                <td>{row.x.toFixed(1)}</td><td>{row.y.toFixed(1)}</td>
                <td>{row.scaleX.toFixed(2)}×{row.scaleY.toFixed(2)}</td><td>{row.rotation.toFixed(3)}</td>
              </tr>
            ))}
          </tbody>
        </table>
        {instances.length === 0 && <p className="swf-hint">Nothing is placed on this frame.</p>}
      </div>
    </main>
  );
}

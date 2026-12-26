import type { HkxAnimationInspect } from '../../../core/backend';
import { curveSet, type Curve } from './hkxTrackCurveModel';

const WIDTH = 320;
const HEIGHT = 90;
const COLORS = ['#e5534b', '#57ab5a', '#539bf5', '#c69026'];

function Chart({ title, curve }: { title: string; curve: Curve }) {
  return (
    <figure style={{ margin: '6px 8px' }}>
      <figcaption className="hkx-status">
        {title} {curve.min.toFixed(3)} to {curve.max.toFixed(3)}
        {curve.lines.map((line, at) => (
          <span key={line.name} style={{ color: COLORS[at], marginLeft: 8 }}>{line.name}</span>
        ))}
      </figcaption>
      <svg role="img" aria-label={`${title} curves`} viewBox={`0 0 ${WIDTH} ${HEIGHT}`} width="100%" height={HEIGHT}
           preserveAspectRatio="none">
        {curve.lines.map((line, at) => (
          <polyline key={line.name} data-component={line.name} fill="none" stroke={COLORS[at]} strokeWidth={1}
                    vectorEffect="non-scaling-stroke" points={line.points} />
        ))}
      </svg>
    </figure>
  );
}

export default function HkxTrackCurves({ page, scaled }: { page: NonNullable<HkxAnimationInspect['track']>; scaled: boolean }) {
  if (page.shown < 1) return null;
  const size = { width: WIDTH, height: HEIGHT };
  return (
    <>
      <Chart title="Translation" curve={curveSet(page.translations, page.shown, ['x', 'y', 'z'], size)} />
      <Chart title="Rotation" curve={curveSet(page.rotations, page.shown, ['x', 'y', 'z', 'w'], size, true)} />
      {scaled ? <Chart title="Scale" curve={curveSet(page.scales, page.shown, ['x', 'y', 'z'], size)} /> : null}
    </>
  );
}

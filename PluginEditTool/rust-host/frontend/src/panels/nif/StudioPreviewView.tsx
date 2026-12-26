import NifViewport from './NifViewport';
import type { NifGeo } from './nifGeo';
import { previewKey, type PreviewSide } from './sliderStudioClient';
import { PreviewTable } from './SliderStudioParts';
import { toggleIn } from './useStudioBase';
import type { Studio } from './useStudio';

export default function StudioPreviewView({ studio }: { studio: Studio }) {
  const { bodyPreview, viewError, hiddenShapes, setHiddenShapes, shownBody, shownOutfit, drawn } = studio.preview;

  const shapeToggles = (side: PreviewSide, geo: NifGeo | null) => (geo?.shapes ?? []).map((shape, index) => {
    const key = previewKey(side, shape, index);
    return (
      <label key={key}>
        <input type="checkbox" checked={!hiddenShapes.has(key)} onChange={() => setHiddenShapes(h => toggleIn(h, key))}
               aria-label={`Show ${side} shape ${shape.name}`} />
        {` ${side}: ${shape.name}`}
      </label>
    );
  });

  return (
    <section className="slider-studio-view" aria-label="3D preview">
      {viewError ? <div className="papyrus-warn" role="alert">3D view: {viewError}</div> : null}
      {drawn ? (
        <div className="slider-studio-viewport">
          <NifViewport data={drawn} wireframe={false} textured={false} keepView />
        </div>
      ) : <span className="nif-flabel slider-studio-empty">Nothing to draw yet: choose a body NIF or an outfit NIF.</span>}
      <div className="slider-studio-toggles">
        {shapeToggles('body', shownBody)}
        {shapeToggles('outfit', shownOutfit)}
      </div>
      <PreviewTable report={bodyPreview} title="Body preview" />
    </section>
  );
}

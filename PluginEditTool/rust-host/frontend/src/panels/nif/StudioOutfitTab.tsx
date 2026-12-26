import { PreviewTable } from './SliderStudioParts';
import { SIZE_LABEL } from './sliderStudioModel';
import type { Studio } from './useStudio';

export default function StudioOutfitTab({ studio }: { studio: Studio }) {
  const { nif } = studio;
  const { busy } = studio.status;
  const { dual, shownSize } = studio.prefs;
  const { fitPreview, clearFit } = studio.preview;
  const { bodyBlock, setBodyBlock, listing } = studio.body;
  const {
    outfitPath, outfit, outfitBlocks, mode, setMode, offset, setOffset, maxDistance, setMaxDistance, canFit,
    chooseOutfit, toggleBlock, previewFit, saveFit,
  } = studio.outfit;
  return (
    <section className="slider-studio-pane" aria-label="Outfit">
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseOutfit()}>Choose outfit NIF</button>
        <span className="nif-flabel">{outfitPath || 'no outfit chosen'}</span>
      </div>
      <p className="nif-flabel">
        The outfit is fitted to the body as the sliders shape it{dual ? ` (${SIZE_LABEL[shownSize]} size)` : ''}.
      </p>
      <div className="slider-studio-bar">
        <select className="nif-in" value={bodyBlock} aria-label="Body shape" disabled={busy || listing.shapes.length === 0}
                onChange={e => { setBodyBlock(Number(e.target.value)); clearFit(); }}>
          {listing.shapes.map(s => <option key={s.block} value={s.block}>{s.name} (block {s.block})</option>)}
        </select>
        <select className="nif-in" value={mode} aria-label="Conform mode" disabled={busy}
                onChange={e => { setMode(e.target.value === 'snap' ? 'snap' : 'push_out'); clearFit(); }}>
          <option value="push_out">Push out</option>
          <option value="snap">Snap</option>
        </select>
        <label className="nif-flabel">offset
          <input className="nif-in nif-num" type="number" step={0.05} value={offset} aria-label="Offset"
                 title="Distance kept from the body surface" onChange={e => { setOffset(Number(e.target.value)); clearFit(); }} />
        </label>
        <label className="nif-flabel">max distance
          <input className="nif-in nif-num" type="number" min={0} step={0.5} value={maxDistance} aria-label="Max distance"
                 title="0 means no limit" onChange={e => { setMaxDistance(Math.max(0, Number(e.target.value))); clearFit(); }} />
        </label>
      </div>
      <ul className="slider-studio-shapes">
        {outfit.shapes.map(s => (
          <li key={s.block}>
            <label>
              <input type="checkbox" checked={outfitBlocks.includes(s.block)} disabled={busy}
                     onChange={() => toggleBlock(s.block)} /> {s.name} ({s.vertices} vertices)
            </label>
          </li>
        ))}
      </ul>
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!canFit} onClick={() => void previewFit()}>Preview conform</button>
        <button className="sidebar-action-btn" disabled={!canFit} onClick={() => void saveFit()}>Conform and save as new NIF</button>
      </div>
      <PreviewTable report={fitPreview} title="Conform preview" />
    </section>
  );
}

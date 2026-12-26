import { BatchTable } from './SliderStudioParts';
import { SIZE_LABEL } from './sliderStudioModel';
import { toggleIn } from './useStudioBase';
import type { Studio } from './useStudio';

export default function StudioBatchTab({ studio }: { studio: Studio }) {
  const { nif } = studio;
  const { busy } = studio.status;
  const { settings, dual } = studio.prefs;
  const { presetName } = studio.library;
  const {
    batchOsps, setBatchOsps, batchOverwrite, setBatchOverwrite, batchSize, setBatchSize, batchReport, setBatchReport,
    batchChosen, setBatchChosen, chosenCount, batchReady, addBatchOsp, chooseFolder, runBatch, chooseBatch,
  } = studio.batch;
  return (
    <section className="slider-studio-pane" aria-label="Batch build">
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void addBatchOsp()}>Add .osp</button>
        <button className="sidebar-action-btn" disabled={!nif || busy}
                onClick={() => void chooseFolder('Select the BodySlide ShapeData folder', 'shapeData')}>ShapeData folder</button>
        <button className="sidebar-action-btn" disabled={!nif || busy}
                onClick={() => void chooseFolder('Select the Data folder to build into', 'dataDir')}>Data folder</button>
        <label className="nif-flabel">
          <input type="checkbox" checked={batchOverwrite} onChange={e => setBatchOverwrite(e.target.checked)} /> replace built NIFs
        </label>
        {dual ? (
          <select className="nif-in" value={batchSize} aria-label="Build size"
                  onChange={e => setBatchSize(e.target.value === 'small' ? 'small' : 'big')}>
            <option value="big">Build High</option>
            <option value="small">Build Low</option>
          </select>
        ) : null}
      </div>
      <ul className="slider-studio-shapes">
        {batchOsps.map(osp => (
          <li key={osp}>
            {osp} <button className="sidebar-action-btn" disabled={busy} aria-label={`Remove ${osp}`}
                          onClick={() => { setBatchOsps(batchOsps.filter(o => o !== osp)); setBatchReport(null); setBatchChosen(new Set()); }}>Remove</button>
          </li>
        ))}
      </ul>
      <span className="nif-flabel">
        {`ShapeData: ${settings.shapeData || 'not chosen'}  |  Data: ${settings.dataDir || 'not chosen'}  |  Preset: ${
          presetName || '.osp defaults'}${presetName && dual ? ` (${SIZE_LABEL[batchSize]})` : ''}`}
      </span>
      {presetName !== '' ? (
        <span className="nif-flabel">The batch reads the preset as saved in its file; save first to build slider changes.</span>
      ) : null}
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={busy || !batchReady} onClick={() => void runBatch(true)}>Preview batch</button>
        {batchReport !== null ? (
          <>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('all')}>All</button>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('none')}>None</button>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('invert')}>Invert</button>
            <button className="sidebar-action-btn" disabled={busy || !batchReady || settings.dataDir === '' || chosenCount === 0}
                    onClick={() => void runBatch(false)}>{`Build ${chosenCount} chosen`}</button>
          </>
        ) : (
          <button className="sidebar-action-btn" disabled={busy || !batchReady || settings.dataDir === ''}
                  onClick={() => void runBatch(false)}>Build all</button>
        )}
      </div>
      <BatchTable report={batchReport} chosen={batchChosen} disabled={busy}
                  onToggle={key => setBatchChosen(c => toggleIn(c, key))} />
    </section>
  );
}

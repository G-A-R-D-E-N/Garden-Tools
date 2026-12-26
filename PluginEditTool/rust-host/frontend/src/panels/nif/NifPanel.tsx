import '../papyrus/PapyrusPanel.css';
import './NifPanel.css';
import NifPanelHeader from './NifPanelHeader';
import NifSidebar from './NifSidebar';
import NifPanelOutput from './NifPanelOutput';
import { makeBanner } from './nifPanelText';
import { useNifPanel, type NifPanelModel, type NifPanelProps } from './useNifPanel';

export type { NifOpenRequest } from './useNifOpen';

const WIDE_MODES = new Set(['view', 'edit', 'uv', 'materials', 'link', 'segments', 'collision', 'weights']);

function nifOutput(p: NifPanelModel) {
  const {
    mode, geo, wireframe, textured, loadTexture, loadCollision, unavailable, nif, uvSel, onPickVertex, geoRev, geoPath, texRoot,
    onGeoSaved, setEditorDirty, setUvSaving, appendLog, onUvSelection, onUvApi, uvSaving, editorDirty, setPaintBusy, paintBusy,
    busy, connectMarkers, matFields, matHost, matLoadedPath, dataFiles, loadMaterial, setMatDirty, matUnavailable, matError,
    nifPath, setSegmentsDirty, setWeightsDirty, stagedPaths, lastOutDir, openOut, result, report, onIssuesWritten, log, setLog, setWireframe,
  } = p;
  const banner = result && result !== 'Working…' ? makeBanner(result) : null;
  return (
    <NifPanelOutput
      mode={mode}
      geo={geo}
      wireframe={wireframe}
      onToggleWireframe={() => setWireframe(on => !on)}
      textured={textured}
      loadTexture={loadTexture}
      loadCollision={loadCollision}
      unavailable={unavailable}
      nif={nif}
      uvSel={uvSel}
      onPickVertex={onPickVertex}
      geoRev={geoRev}
      geoPath={geoPath}
      texRoot={texRoot}
      onGeoSaved={onGeoSaved}
      onEditorDirtyChange={setEditorDirty}
      onUvSavingChange={setUvSaving}
      appendLog={appendLog}
      onUvSelection={onUvSelection}
      onUvApi={onUvApi}
      uvSaving={uvSaving}
      editorDirty={editorDirty}
      onPaintBusyChange={setPaintBusy}
      paintBusy={paintBusy}
      busy={busy}
      connectMarkers={connectMarkers}
      matFields={matFields}
      matHost={matHost}
      matLoadedPath={matLoadedPath}
      matStagedCopy={dataFiles.copies.has(matLoadedPath)}
      loadMaterial={loadMaterial}
      onMatDirtyChange={setMatDirty}
      matUnavailable={matUnavailable}
      matError={matError}
      nifPath={nifPath}
      onSegmentsDirtyChange={setSegmentsDirty}
      onWeightsDirtyChange={setWeightsDirty}
      isTemporaryCopy={path => stagedPaths.has(path) || dataFiles.copies.has(path)}
      banner={banner}
      lastOutDir={lastOutDir}
      onOpenFolder={openOut}
      result={result}
      report={report}
      onIssuesWritten={onIssuesWritten}
      log={log}
      onClearLog={() => setLog([])}
    />
  );
}

export default function NifPanel(props: NifPanelProps) {
  const p = useNifPanel(props);
  const { mode, requestClose, changeMode, unavailable, matUnavailable } = p;

  return (
    <div className="papyrus-overlay" onClick={requestClose}>
      <div className={`papyrus-modal glass-panel nif-modal ${WIDE_MODES.has(mode) ? 'nif-modal-wide' : ''}`} onClick={e => e.stopPropagation()}>
        <NifPanelHeader mode={mode} onMode={changeMode} onClose={requestClose} />

        {mode !== 'materials' && unavailable && <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div>}
        {mode === 'materials' && matUnavailable && <div className="papyrus-warn">Material bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className={`papyrus-body ${mode === 'edit' || mode === 'materials' ? 'nif-edit-body' : ''} ${mode === 'collision' || mode === 'link' ? 'nif-collision-body' : ''}`}>
          {mode !== 'collision' && mode !== 'link' && <NifSidebar p={p} />}

          {nifOutput(p)}
        </div>
      </div>
    </div>
  );
}

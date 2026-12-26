import { AlertTriangle, CheckCircle2, FolderOpen, XCircle } from 'lucide-react';
import type { MaterialField, MaterialHost, NifHost } from '../../core/backend';
import NifViewport from './NifViewport';
import type { NifConnectMarker, NifGeo } from './nifGeo';
import NifUvEditor from './NifUvEditor';
import NifVertexColors from './NifVertexColors';
import MaterialEditor from './MaterialEditor';
import MaterialLink from '../../nifmodes/MaterialLink';
import Segments from '../../nifmodes/Segments';
import Collision from '../../nifmodes/Collision';
import WeightPaint from './paint/WeightPaint';
import Issues, { type VerifyCheck } from '../../nifmodes/Issues';
import type { CollisionGeo } from '../../util/collisionGeometry';

export type NifMode = 'view' | 'edit' | 'uv' | 'import' | 'inspect' | 'verify' | 'fix' | 'materials' | 'link' | 'segments' | 'collision' | 'weights';

export interface NifPanelOutputProps {
  mode: NifMode;
  geo: NifGeo | null;
  wireframe: boolean;
  onToggleWireframe: () => void;
  textured: boolean;
  loadTexture: (rel: string, reconstructZ?: boolean) => Promise<string>;
  loadCollision: () => Promise<CollisionGeo>;
  unavailable: boolean;
  nif: NifHost | undefined;
  uvSel: { block?: number; verts: number[] } | null;
  onPickVertex: (block: number, vertex: number) => void;
  geoRev: number;
  geoPath: string;
  texRoot: string;
  onGeoSaved: () => void;
  onEditorDirtyChange: (dirty: boolean) => void;
  onUvSavingChange: (saving: boolean) => void;
  appendLog: (line: string) => void;
  onUvSelection: (block: number | undefined, verts: readonly number[]) => void;
  onUvApi: (api: { applyPick: (block: number, verts: readonly number[]) => boolean } | null) => void;
  uvSaving: boolean;
  editorDirty: boolean;
  onPaintBusyChange: (busy: boolean) => void;
  paintBusy: boolean;
  busy: boolean;
  connectMarkers: NifConnectMarker[];
  matFields: MaterialField[] | null;
  matHost: MaterialHost | undefined;
  matLoadedPath: string;
  matStagedCopy: boolean;
  loadMaterial: (path?: string) => Promise<void>;
  onMatDirtyChange: (dirty: boolean) => void;
  matUnavailable: boolean;
  matError: string;
  nifPath: string;
  onSegmentsDirtyChange: (dirty: boolean) => void;
  onWeightsDirtyChange: (dirty: boolean) => void;
  isTemporaryCopy: (path: string) => boolean;
  banner: { kind: 'ok' | 'warn' | 'error'; text: string } | null;
  lastOutDir: string;
  onOpenFolder: () => void;
  result: string;
  report: { path: string; checks: VerifyCheck[] } | null;
  onIssuesWritten: (outPath: string, reply: string) => void;
  log: string[];
  onClearLog: () => void;
}

type Props = NifPanelOutputProps;

function viewOutput({ geo, wireframe, textured, loadTexture, loadCollision, unavailable, onToggleWireframe }: Props) {
  return (
    <div className="papyrus-output nif-view-output">
      {geo ? <NifViewport data={geo} wireframe={wireframe} textured={textured} loadTexture={loadTexture} loadCollision={loadCollision}
        onToggleWireframe={onToggleWireframe} />
        : <div className="nif-view-empty">{unavailable ? 'NIF bridge unavailable.' : 'Pick or drag a .nif, then Load & View.'}</div>}
    </div>
  );
}

function uvOutput(props: Props) {
  const {
    paintBusy, busy, geo, nif, wireframe, textured, loadTexture, uvSel, onPickVertex, geoRev, geoPath, texRoot, onGeoSaved,
    onEditorDirtyChange, onUvSavingChange, appendLog, onUvSelection, onUvApi, editorDirty, uvSaving, onPaintBusyChange, unavailable,
    onToggleWireframe,
  } = props;
  return (
    <div className="papyrus-output nif-uv-split" inert={paintBusy || busy}>
      {geo && nif ? (<>
        <NifViewport data={geo} wireframe={wireframe} textured={textured} loadTexture={loadTexture}
          highlight={uvSel} onPickVertex={onPickVertex} onToggleWireframe={onToggleWireframe} />
        <NifUvEditor key={geoRev} geo={geo} nif={nif} nifPath={geoPath} texRoot={texRoot} onSaved={onGeoSaved}
          onDirtyChange={onEditorDirtyChange} onSavingChange={onUvSavingChange} appendLog={appendLog}
          onSelectionChange={onUvSelection} onApi={onUvApi} />
        <NifVertexColors nif={nif} nifPath={geoPath} selection={uvSel} disabled={editorDirty || uvSaving} reloadKey={geoRev}
          onSaved={onGeoSaved} appendLog={appendLog} onBusyChange={onPaintBusyChange} />
      </>) : <div className="nif-view-empty">{unavailable ? 'NIF bridge unavailable.' : 'Pick or drag a .nif, then Load & UV.'}</div>}
    </div>
  );
}

function editOutput({ geo, wireframe, textured, loadTexture, loadCollision, connectMarkers, unavailable, onToggleWireframe }: Props) {
  return (
    <div className="papyrus-output nif-view-output">
      {geo ? <NifViewport data={geo} wireframe={wireframe} textured={textured} loadTexture={loadTexture}
        loadCollision={loadCollision} connectPoints={connectMarkers} onToggleWireframe={onToggleWireframe} />
        : <div className="nif-view-empty">{unavailable ? 'NIF bridge unavailable.' : 'Load a NIF to preview it here.'}</div>}
    </div>
  );
}

function materialsOutput({ matFields, matHost, matLoadedPath, matStagedCopy, loadMaterial, onMatDirtyChange, appendLog, matUnavailable, matError }: Props) {
  return (
    <div className="papyrus-output nif-view-output">
      {matFields && matHost ? (
        <MaterialEditor key={matLoadedPath} fields={matFields} path={matLoadedPath} material={matHost} stagedCopy={matStagedCopy}
          onSaved={() => loadMaterial(matLoadedPath)} onDirtyChange={onMatDirtyChange} appendLog={appendLog} />
      ) : (
        <div className="nif-view-empty">
          {matUnavailable ? 'Material bridge unavailable.' : matError || 'Pick or drag a .bgsm or .bgem, then Load Material.'}
        </div>
      )}
    </div>
  );
}

function resultOutput({ mode, banner, lastOutDir, onOpenFolder, result, report, nif, onIssuesWritten, appendLog, log, onClearLog }: Props) {
  return (
    <div className="papyrus-output">
      {banner && (
        <div className={`papyrus-banner ${banner.kind}`}>
          {banner.kind === 'ok' ? <CheckCircle2 size={15} /> : banner.kind === 'warn' ? <AlertTriangle size={15} /> : <XCircle size={15} />}
          <span className="papyrus-banner-text">{banner.text}</span>
          {lastOutDir && <button className="papyrus-openfolder" onClick={onOpenFolder} title={lastOutDir}><FolderOpen size={13} /> Open folder</button>}
        </div>
      )}
      <div className="papyrus-output-head">
        <span>OUTPUT -- {mode}</span>
        {result && <button className="papyrus-copy" onClick={() => navigator.clipboard.writeText(result)}>Copy</button>}
      </div>
      {(mode === 'verify' || mode === 'fix') && report && nif
        ? <Issues key={report.path} nif={nif} path={report.path} checks={report.checks}
            onWritten={onIssuesWritten} appendLog={appendLog} />
        : <pre className="papyrus-output-body nif-output">{result || 'Pick a file and run.'}</pre>}
      <div className="papyrus-log-head">
        <span>LOG ({log.length})</span>
        {log.length > 0 && <button className="papyrus-copy" onClick={onClearLog}>Clear</button>}
      </div>
      <div className="papyrus-log-body">
        {log.length === 0 ? <div className="papyrus-log-empty">No runs yet.</div>
          : log.map((l, i) => <div key={i} className={`papyrus-log-row ${l.includes('✗') ? 'err' : 'ok'}`}>{l}</div>)}
      </div>
    </div>
  );
}

export default function NifPanelOutput(props: Props) {
  const { mode, nif, nifPath, appendLog, onSegmentsDirtyChange, onWeightsDirtyChange, isTemporaryCopy } = props;
  return (
    <>
      {mode === 'view' ? viewOutput(props)
        : mode === 'uv' ? uvOutput(props)
        : mode === 'edit' ? editOutput(props)
        : mode === 'collision' ? (
          <div className="papyrus-output nif-view-output">
            <Collision nif={nif} appendLog={appendLog} />
          </div>
        ) : mode === 'materials' ? materialsOutput(props)
        : mode === 'link' ? (
          <div className="papyrus-output nif-view-output">
            {nif ? <MaterialLink nif={nif} nifPath={nifPath} appendLog={appendLog} /> : <div className="nif-view-empty">NIF bridge unavailable.</div>}
          </div>
        ) : mode === 'weights' ? <WeightPaint nif={nif} nifPath={nifPath} appendLog={appendLog} onDirtyChange={onWeightsDirtyChange}
          isTemporaryCopy={isTemporaryCopy} />
        : mode === 'segments' ? (
          <div className="papyrus-output nif-view-output">
            <Segments nif={nif} nifPath={nifPath} appendLog={appendLog} onDirtyChange={onSegmentsDirtyChange} />
          </div>
        ) : resultOutput(props)}
    </>
  );
}

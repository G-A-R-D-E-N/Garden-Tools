import { Fragment, useState } from 'react';
import { Play, Grid3x3, Image } from 'lucide-react';
import type { NifCollisionShape } from '../../core/backend';
import DataFilePicker from '../../dataFiles/DataFilePicker';
import NifEditor from './NifEditor';
import NifConnectPoints from './NifConnectPoints';
import NifFbxExport from './NifFbxExport';
import NifFbxImport from './NifFbxImport';
import NifTurn from './NifTurn';
import NifGltfExport from './NifGltfExport';
import NifGltfImport from './NifGltfImport';
import type { NifPanelModel } from './useNifPanel';

function stagedNote({ mode, treePath, geoPath, stagedPaths, dataFiles }: NifPanelModel) {
  const shownPath = mode === 'edit' ? treePath : geoPath;
  return stagedPaths.has(shownPath)
  ? <div className="nif-view-hint">Dropped copy: textures and materials resolve only from the Texture folder and session roots, not from the original Data folder. Set the Texture folder to match the original.</div>
  : dataFiles.copies.has(shownPath)
    ? <div className="nif-view-hint">Unpacked copy from {dataFiles.copies.get(shownPath)}: use Save As to keep edits.</div>
    : null;
}

function nifPicker({ openDataNif, reportDataError, unavailable, geoPath, treePath }: NifPanelModel) {
  return <DataFilePicker extensions={['.nif']} kind="NIF" onOpen={openDataNif} onError={reportDataError} disabled={unavailable} defaultOpen={!geoPath && !treePath} />;
}

function materialsForm(p: NifPanelModel) {
  const {
    dragOver, setDragOver, onDrop, matPath, setMatPath, browseMat, matUnavailable, loadMaterial, busy, openDataMaterial,
    reportDataError, matFileName,
  } = p;
  return (
    <div className="nif-edit-picker">
      <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
           onDragOver={e => { e.preventDefault(); setDragOver(true); }}
           onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
        <input value={matPath} onChange={e => setMatPath(e.target.value)} placeholder="Path, or drag a .bgsm/.bgem here…" />
      </div>
      <div className="papyrus-input-row">
        <button className="sidebar-action-btn" onClick={browseMat} disabled={matUnavailable}>Browse…</button>
        <button className="papyrus-run nif-load-btn" onClick={() => loadMaterial()} disabled={busy || matUnavailable || !matPath.trim()}>
          <Play size={13} /> {busy ? 'Loading…' : 'Load Material'}
        </button>
      </div>
      <DataFilePicker extensions={['.bgsm', '.bgem']} kind="material" onOpen={openDataMaterial} onError={reportDataError} disabled={matUnavailable} defaultOpen={!matFileName} />
      {matFileName && <span className="nif-geo-info">{matFileName}</span>}
    </div>
  );
}

function editEditor(p: NifPanelModel) {
  const {
    busy, tree, nif, treePath, editorSession, stagedPaths, dataFiles, onEditorSaved, setEditorDirty, appendLog,
    editorDirty, treeRev, setConnectDirty, reloadConnect, loadTree, focusPoint, unavailable,
  } = p;
  return (
    <div className="nif-edit-editorwrap" inert={busy}>
      {tree && nif ? <Fragment key={`${treePath}:${editorSession}`}>
        <NifEditor tree={tree} nif={nif} nifPath={treePath} stagedCopy={stagedPaths.has(treePath) || dataFiles.copies.has(treePath)}
          onSaved={onEditorSaved} onDirtyChange={setEditorDirty} appendLog={appendLog} />
        <NifConnectPoints nif={nif} nifPath={treePath} dirty={editorDirty} reloadKey={treeRev} expectedSource={tree.source ?? ''}
          onDirtyChange={setConnectDirty}
          onSaved={() => { reloadConnect(); setConnectDirty(false); void loadTree(treePath, true); }}
          onFocusPoint={focusPoint} />
      </Fragment>
        : <div className="nif-view-empty">{unavailable ? 'NIF bridge unavailable.' : 'Pick or drag a .nif, then Load & Edit.'}</div>}
    </div>
  );
}

function editForm(p: NifPanelModel) {
  const {
    dragOver, setDragOver, onDrop, nifPath, setNifPath, browseNif, unavailable, loadTree, busy,
    textured, setTextured, wireframe, setWireframe, geoInfo,
  } = p;
  return (
    <>
      <div className="nif-edit-picker">
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={nifPath} onChange={e => setNifPath(e.target.value)} placeholder="Path, or drag a .nif here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseNif} disabled={unavailable}>NIF…</button>
          <button className="papyrus-run nif-load-btn" onClick={() => loadTree()} disabled={busy || unavailable || !nifPath.trim()}>
            <Play size={13} /> {busy ? 'Loading…' : 'Load & Edit'}
          </button>
        </div>
        {nifPicker(p)}
        <div className="nif-edit-toggles">
          <label><input type="checkbox" checked={textured} onChange={e => setTextured(e.target.checked)} /> <Image size={12} /> Textured</label>
          <label><input type="checkbox" checked={wireframe} onChange={e => setWireframe(e.target.checked)} /> <Grid3x3 size={12} /> Wireframe</label>
          {geoInfo && <span className="nif-geo-info">{geoInfo}</span>}
        </div>
        {stagedNote(p)}
      </div>
      {editEditor(p)}
    </>
  );
}

function viewForm(p: NifPanelModel) {
  const {
    mode, dragOver, setDragOver, onDrop, nifPath, setNifPath, browseNif, unavailable, textured, setTextured,
    wireframe, setWireframe, texRoot, setTexRoot, browseTexRoot, geoInfo,
  } = p;
  return (
    <>
      <label className="papyrus-field">
        <span>{mode === 'view' ? 'NIF to view' : 'NIF to edit UVs'}</span>
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={nifPath} onChange={e => setNifPath(e.target.value)} placeholder="Path, or drag a .nif here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseNif} disabled={unavailable}>NIF…</button>
        </div>
      </label>
      {nifPicker(p)}
      {mode === 'view' && <div className="papyrus-opts">
        <label><input type="checkbox" checked={textured} onChange={e => setTextured(e.target.checked)} /> <Image size={12} /> Textured</label>
        <label><input type="checkbox" checked={wireframe} onChange={e => setWireframe(e.target.checked)} /> <Grid3x3 size={12} /> Wireframe</label>
      </div>}
      <label className="papyrus-field">
        <span>Texture folder (optional -- a Data or Textures root)</span>
        <div className="papyrus-input-row">
          <input value={texRoot} onChange={e => setTexRoot(e.target.value)} placeholder="(auto: resolves against the NIF's Data\ folder)" />
          <button className="sidebar-action-btn" onClick={browseTexRoot} disabled={unavailable}>Folder…</button>
        </div>
      </label>
      {geoInfo && <div className="nif-geo-info">{geoInfo}</div>}
      {stagedNote(p)}
      {mode === 'view' && <div className="nif-view-hint">Drag to orbit · scroll to zoom · right-drag to pan</div>}
    </>
  );
}

function importSources(p: NifPanelModel) {
  const {
    dragOver, setDragOver, onDrop, objPath, setObjPath, browseObj, unavailable, gltfPath, setGltfPath, browseGltf,
    fbxPath, setFbxPath, browseFbx,
    skeletonPath, setSkeletonPath, browseSkeleton, outNif, setOutNif, browseOutNif, material, setMaterial, texD, setTexD,
    texN, setTexN,
  } = p;
  return (
    <>
      <label className="papyrus-field">
        <span>Source mesh (.obj from Blender)</span>
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={objPath} onChange={e => setObjPath(e.target.value)} placeholder="Path, or drag a .obj here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseObj} disabled={unavailable}>OBJ…</button>
        </div>
      </label>
      <label className="papyrus-field">
        <span>Source glTF (.glb or .gltf, optional)</span>
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={gltfPath} onChange={e => setGltfPath(e.target.value)} placeholder="Path, or drag a .glb or .gltf here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseGltf} disabled={unavailable}>glTF…</button>
        </div>
      </label>
      <label className="papyrus-field">
        <span>Source FBX (binary .fbx, optional)</span>
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={fbxPath} onChange={e => setFbxPath(e.target.value)} placeholder="Path, or drag a .fbx here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseFbx} disabled={unavailable}>FBX…</button>
        </div>
      </label>
      <label className="papyrus-field">
        <span>Skeleton NIF (needed when the glTF or FBX has skinned meshes)</span>
        <div className="papyrus-input-row">
          <input value={skeletonPath} onChange={e => setSkeletonPath(e.target.value)} placeholder="…\skeleton.nif" />
          <button className="sidebar-action-btn" onClick={browseSkeleton} disabled={unavailable}>NIF…</button>
        </div>
      </label>
      <label className="papyrus-field">
        <span>Output NIF</span>
        <div className="papyrus-input-row">
          <input value={outNif} onChange={e => setOutNif(e.target.value)} placeholder="…\meshes\mymod\thing.nif" />
          <button className="sidebar-action-btn" onClick={browseOutNif} disabled={unavailable}>Save…</button>
        </div>
      </label>
      <label className="papyrus-field">
        <span>Material (.bgsm, optional)</span>
        <input value={material} onChange={e => setMaterial(e.target.value)} placeholder="Materials\mymod\thing.bgsm" />
      </label>
      <label className="papyrus-field">
        <span>Diffuse texture (slot 0, optional)</span>
        <input value={texD} onChange={e => setTexD(e.target.value)} placeholder="Textures\mymod\thing_d.dds" />
      </label>
      <label className="papyrus-field">
        <span>Normal texture (slot 1, optional)</span>
        <input value={texN} onChange={e => setTexN(e.target.value)} placeholder="Textures\mymod\thing_n.dds" />
      </label>
    </>
  );
}

function importOptions(p: NifPanelModel) {
  const { collision, setCollision, massKg, setMassKg, fromBlender, setFromBlender } = p;
  return (
    <>
      <label className="papyrus-field">
        <span>Collision</span>
        <select value={collision} onChange={e => setCollision(e.target.value as NifCollisionShape)}>
          <option value="none">None</option>
          <option value="box">Box (static)</option>
          <option value="hull">Convex hull</option>
          <option value="mesh">Mesh (static only)</option>
        </select>
      </label>
      {collision === 'hull' && (
        <label className="papyrus-field">
          <span>Mass in kg (blank = static)</span>
          <input value={massKg} onChange={e => setMassKg(e.target.value)} placeholder="e.g. 12" />
        </label>
      )}
      <div className="papyrus-opts">
        <label><input type="checkbox" checked={fromBlender} onChange={e => setFromBlender(e.target.checked)} /> Convert Blender Y-up → NIF Z-up</label>
      </div>
      <div className="nif-view-hint">Authored collision has not been tested in the game until the owner confirms it. Mesh collision is static only.</div>
    </>
  );
}

function fixForm(p: NifPanelModel) {
  const { dragOver, setDragOver, onDrop, nifPath, setNifPath, browseNif, unavailable, fixOut, setFixOut, browseFixOut } = p;
  return (
    <>
      <label className="papyrus-field">
        <span>NIF to repair</span>
        <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
             onDragOver={e => { e.preventDefault(); setDragOver(true); }}
             onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
          <input value={nifPath} onChange={e => setNifPath(e.target.value)} placeholder="Path, or drag a .nif here…" />
        </div>
        <div className="papyrus-input-row">
          <button className="sidebar-action-btn" onClick={browseNif} disabled={unavailable}>NIF…</button>
        </div>
      </label>
      {nifPicker(p)}
      <label className="papyrus-field">
        <span>Output NIF (may equal the input to overwrite)</span>
        <div className="papyrus-input-row">
          <input value={fixOut} onChange={e => setFixOut(e.target.value)} placeholder="…\thing_fixed.nif" />
          <button className="sidebar-action-btn" onClick={browseFixOut} disabled={unavailable}>Save…</button>
        </div>
      </label>
    </>
  );
}

function checkForm(p: NifPanelModel) {
  const { mode, dragOver, setDragOver, onDrop, nifPath, setNifPath, browseNif, unavailable, setResult, appendLog } = p;
  return (
    <>
    <label className="papyrus-field">
      <span>{mode === 'inspect' ? 'NIF to inspect' : mode === 'segments' ? 'NIF with armor segments' : mode === 'weights' ? 'Skinned NIF to paint' : 'NIF to verify'}</span>
      <div className={`papyrus-drop ${dragOver ? 'over' : ''}`}
           onDragOver={e => { e.preventDefault(); setDragOver(true); }}
           onDragLeave={() => setDragOver(false)} onDrop={onDrop}>
        <input value={nifPath} onChange={e => setNifPath(e.target.value)} placeholder="Path, or drag a .nif here…" />
      </div>
      <div className="papyrus-input-row">
        <button className="sidebar-action-btn" onClick={browseNif} disabled={unavailable}>NIF…</button>
      </div>
      {mode === 'inspect' && <NifGltfExport nifPath={nifPath} onResult={setResult} appendLog={appendLog} />}
      {mode === 'inspect' && <NifFbxExport nifPath={nifPath} onResult={setResult} appendLog={appendLog} />}
    </label>
    {mode === 'inspect' && <NifTurn nifPath={nifPath} onResult={setResult} appendLog={appendLog} />}
    {nifPicker(p)}
    </>
  );
}

function formFor(p: NifPanelModel) {
  const { mode } = p;
  if (mode === 'materials') return materialsForm(p);
  if (mode === 'edit') return editForm(p);
  if (mode === 'view' || mode === 'uv') return viewForm(p);
  if (mode === 'import') return <>{importSources(p)}{importOptions(p)}</>;
  if (mode === 'fix') return fixForm(p);
  return checkForm(p);
}

export default function NifSidebar({ p }: { p: NifPanelModel }) {
  const [importBusy, setImportBusy] = useState(false);
  const {
    mode, run, busy, unavailable, objPath, matPath, nifPath, gltfPath, fbxPath, outNif, skeletonPath, material, texD, texN,
    collision,
    setResult, appendLog,
  } = p;
  const primaryPath = mode === 'import' ? objPath : mode === 'materials' ? matPath : nifPath;
  const runLabel = mode === 'view' ? 'Load & View' : mode === 'edit' ? 'Load & Edit' : mode === 'uv' ? 'Load & UV'
    : mode === 'materials' ? 'Load Material'
    : mode === 'import' ? 'Author NIF' : mode === 'inspect' ? 'Inspect' : mode === 'verify' ? 'Verify' : 'Fix';

  return (
    <div className={`papyrus-form ${mode === 'edit' || mode === 'materials' ? 'nif-edit-sidebar' : ''}`}>
      {formFor(p)}

      {mode !== 'edit' && mode !== 'materials' && mode !== 'segments' && mode !== 'weights' && (
        <button className="papyrus-run" onClick={run} disabled={busy || unavailable || !primaryPath.trim()}>
          <Play size={14} /> {busy ? 'Working…' : runLabel}
        </button>
      )}
      {mode === 'import' && (
        <NifGltfImport gltfPath={gltfPath} outNif={outNif} skeleton={skeletonPath} material={material}
          texDiffuse={texD} texNormal={texN} collision={collision} onResult={setResult} appendLog={appendLog}
          importBusy={importBusy} onBusyChange={setImportBusy} />
      )}
      {mode === 'import' && (
        <NifFbxImport fbxPath={fbxPath} outNif={outNif} skeleton={skeletonPath} material={material}
          texDiffuse={texD} texNormal={texN} collision={collision} onResult={setResult} appendLog={appendLog}
          importBusy={importBusy} onBusyChange={setImportBusy} />
      )}
    </div>
  );
}

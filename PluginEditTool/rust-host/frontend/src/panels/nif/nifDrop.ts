import type { DragEvent } from 'react';
import type { NifHost } from '../../core/backend';
import { errorText } from './nifPanelText';
import type { NifMode } from './NifPanelOutput';
import type { NifForm } from './useNifForm';

interface DropContext {
  nif: NifHost | undefined;
  form: NifForm;
  appendLog: (line: string) => void;
  setDragOver: (over: boolean) => void;
  stage: (path: string) => void;
  changeMode: (next: NifMode) => Promise<boolean>;
  loadGeo: (path?: string) => Promise<void>;
  loadUv: (path?: string) => Promise<void>;
  loadTree: (path?: string) => Promise<void>;
  loadMaterial: (path?: string) => Promise<void>;
}

async function stageFile(nif: NifHost, f: File) {
  const buf = await f.arrayBuffer();
  let bin = ''; const bytes = new Uint8Array(buf);
  for (let i = 0; i < bytes.length; i++) bin += String.fromCharCode(bytes[i]);
  return nif.StageDroppedFile(f.name, btoa(bin));
}

function openDroppedNif(path: string, { form, stage, loadGeo, loadUv, loadTree }: DropContext) {
  const { mode, setMode, setNifPath } = form;
  stage(path);
  setNifPath(path);
  if (mode === 'view') loadGeo(path);
  else if (mode === 'uv') loadUv(path);
  else if (mode === 'edit') loadTree(path);
  else if (mode === 'import') setMode('inspect');
}

export async function handleNifDrop(e: DragEvent, ctx: DropContext) {
  const { nif, form, stage, appendLog, setDragOver, changeMode, loadMaterial } = ctx;
  e.preventDefault(); setDragOver(false);
  if (!nif) return;
  const f = e.dataTransfer.files?.[0];
  if (!f) return;
  if (/\.gltf$/i.test(f.name)) {
    appendLog('✗ drop refused -- a dropped .gltf is copied without its external .bin buffers; use glTF… to pick the original file, or drop a self-contained .glb');
    return;
  }
  try {
    const path = await stageFile(nif, f);
    if (path.startsWith('ERR:')) { appendLog('✗ drop failed -- ' + path); return; }
    if (/\.obj$/i.test(f.name)) { if (!await changeMode('import')) return; form.setObjPath(path); }
    else if (/\.glb$/i.test(f.name)) { if (!await changeMode('import')) return; form.setGltfPath(path); }
    else if (/\.fbx$/i.test(f.name)) { if (!await changeMode('import')) return; stage(path); form.setFbxPath(path, true); }
    else if (/\.bg(sm|em)$/i.test(f.name)) { form.setMatPath(path); loadMaterial(path); }
    else if (/\.nif$/i.test(f.name)) openDroppedNif(path, ctx);
    appendLog('• dropped ' + f.name);
  } catch (err) {
    appendLog('✗ drop failed -- ' + errorText(err));
  }
}

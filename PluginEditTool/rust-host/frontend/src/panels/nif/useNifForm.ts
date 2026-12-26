import { useEffect, useState } from 'react';
import type { NifCollisionShape } from '../../core/backend';
import type { NifMode } from './NifPanelOutput';
import { LS, LSB, setLS, storedCollision } from './nifPanelStorage';

export type NifForm = ReturnType<typeof useNifForm>;

export function useNifForm() {
  const [mode, setMode] = useState<NifMode>(() => (LS('mode', 'view') as NifMode));
  const [wireframe, setWireframe] = useState(() => LSB('wireframe', false));
  const [textured, setTextured] = useState(() => LSB('textured', true));
  const [texRoot, setTexRoot] = useState(() => LS('texRoot', ''));
  const [objPath, setObjPath] = useState(() => LS('objPath', ''));
  const [outNif, setOutNif] = useState(() => LS('outNif', ''));
  const [material, setMaterial] = useState(() => LS('material', ''));
  const [texD, setTexD] = useState(() => LS('texD', ''));
  const [texN, setTexN] = useState(() => LS('texN', ''));
  const [collision, setCollision] = useState<NifCollisionShape>(storedCollision);
  const [massKg, setMassKg] = useState(() => LS('massKg', ''));
  const [fromBlender, setFromBlender] = useState(() => LSB('fromBlender', false));
  const [gltfPath, setGltfPath] = useState(() => LS('gltfPath', ''));
  const [fbxPath, setFbxPathState] = useState(() => LS('fbxPath', ''));
  const [fbxStaged, setFbxStaged] = useState(false);
  const setFbxPath = (next: string, staged = false) => {
    setFbxStaged(staged);
    setFbxPathState(next);
  };
  const [skeletonPath, setSkeletonPath] = useState(() => LS('skeletonPath', ''));
  const [nifPath, setNifPath] = useState(() => LS('nifPath', ''));
  const [fixOut, setFixOut] = useState(() => LS('fixOut', ''));
  const [matPath, setMatPath] = useState(() => LS('matPath', ''));

  useEffect(() => setLS('mode', mode), [mode]);
  useEffect(() => setLS('objPath', objPath), [objPath]);
  useEffect(() => setLS('gltfPath', gltfPath), [gltfPath]);
  useEffect(() => { if (!fbxStaged) setLS('fbxPath', fbxPath); }, [fbxPath, fbxStaged]);
  useEffect(() => setLS('skeletonPath', skeletonPath), [skeletonPath]);
  useEffect(() => setLS('outNif', outNif), [outNif]);
  useEffect(() => setLS('material', material), [material]);
  useEffect(() => setLS('texD', texD), [texD]);
  useEffect(() => setLS('texN', texN), [texN]);
  useEffect(() => { setLS('collision', collision); setLS('fromBlender', fromBlender); }, [collision, fromBlender]);
  useEffect(() => setLS('massKg', massKg), [massKg]);
  useEffect(() => setLS('nifPath', nifPath), [nifPath]);
  useEffect(() => setLS('fixOut', fixOut), [fixOut]);
  useEffect(() => setLS('matPath', matPath), [matPath]);
  useEffect(() => setLS('wireframe', wireframe), [wireframe]);
  useEffect(() => setLS('textured', textured), [textured]);
  useEffect(() => setLS('texRoot', texRoot), [texRoot]);
  useEffect(() => {
    if ((localStorage.getItem('nif.texRoot') ?? '').trim()) return;
    const settings = window.chrome?.webview?.hostObjects?.settings;
    if (!settings?.GetSettings) return;
    let live = true;
    void (async () => {
      try {
        const parsed = JSON.parse(await settings.GetSettings()) as { DataFolder?: unknown };
        const folder = typeof parsed.DataFolder === 'string' ? parsed.DataFolder.trim() : '';
        if (live && folder) setTexRoot(prev => (prev.trim() ? prev : folder));
      } catch {
        return;
      }
    })();
    return () => { live = false; };
  }, []);

  return {
    mode, setMode, wireframe, setWireframe, textured, setTextured, texRoot, setTexRoot, objPath, setObjPath, outNif, setOutNif,
    material, setMaterial, texD, setTexD, texN, setTexN, collision, setCollision, massKg, setMassKg, fromBlender, setFromBlender,
    gltfPath, setGltfPath, fbxPath, setFbxPath, skeletonPath, setSkeletonPath, nifPath, setNifPath, fixOut, setFixOut, matPath, setMatPath,
  };
}

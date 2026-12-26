import { getMaterial, type NifHost } from '../../core/backend';
import { errorText } from './nifPanelText';
import type { NifForm } from './useNifForm';

export function nifBrowse(nif: NifHost | undefined, form: NifForm, appendLog: (line: string) => void) {
  const browse = async (pick: () => Promise<string>, set: (path: string) => void) => {
    try {
      const p = await pick();
      if (p) set(p);
    } catch (e) {
      appendLog('✗ browse failed -- ' + errorText(e));
    }
  };
  return {
    browseObj: () => nif && browse(() => nif.BrowseForFile('Select an OBJ mesh', 'Wavefront OBJ (*.obj)|*.obj|All files|*.*'), form.setObjPath),
    browseGltf: () => nif && browse(() => nif.BrowseForFile('Select a glTF mesh', 'glTF 2.0 (*.glb;*.gltf)|*.glb;*.gltf|All files|*.*'), form.setGltfPath),
    browseFbx: () => nif && browse(() => nif.BrowseForFile('Select an FBX model', 'FBX model (*.fbx)|*.fbx|All files|*.*'), form.setFbxPath),
    browseSkeleton: () => nif && browse(() => nif.BrowseForFile('Select the skeleton NIF', 'NIF mesh (*.nif)|*.nif|All files|*.*'), form.setSkeletonPath),
    browseNif: () => nif && browse(() => nif.BrowseForFile('Select a NIF', 'NIF mesh (*.nif)|*.nif|All files|*.*'), form.setNifPath),
    browseOutNif: () => nif && browse(() => nif.BrowseForSave('Save NIF as', 'NIF mesh (*.nif)|*.nif'), form.setOutNif),
    browseFixOut: () => nif && browse(() => nif.BrowseForSave('Save fixed NIF as', 'NIF mesh (*.nif)|*.nif'), form.setFixOut),
    browseTexRoot: () => nif && browse(() => nif.BrowseForFolder('Select a texture root (Data or Textures folder)'), form.setTexRoot),
    browseMat: () => {
      const m = getMaterial();
      return m && browse(() => m.BrowseForFile('Select a material', 'FO4 material (*.bgsm;*.bgem)|*.bgsm;*.bgem|BGSM lighting material (*.bgsm)|*.bgsm|BGEM effect material (*.bgem)|*.bgem|All files|*.*'), form.setMatPath);
    },
  };
}

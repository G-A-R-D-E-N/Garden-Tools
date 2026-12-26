import { useEffect, useMemo, useState } from 'react';
import type { HkxAutoFillResult } from './hkxAutoFill';

export function useHkxPaths() {
  const [skeletonPath, setSkeletonPath] = useState(() => localStorage.getItem('hkx.skeletonPath') ?? '');
  const [animationPath, setAnimationPath] = useState(() => localStorage.getItem('hkx.animationPath') ?? '');
  useEffect(() => { localStorage.setItem('hkx.skeletonPath', skeletonPath); }, [skeletonPath]);
  useEffect(() => { localStorage.setItem('hkx.animationPath', animationPath); }, [animationPath]);
  return { skeletonPath, setSkeletonPath, animationPath, setAnimationPath };
}

export function useHkxSettings() {
  const [globalDataFolder, setGlobalDataFolder] = useState('');
  const [globalMo2Instance, setGlobalMo2Instance] = useState('');
  useEffect(() => {
    let alive = true;
    (async () => {
      const settingsHost = window.chrome?.webview?.hostObjects?.settings;
      if (!settingsHost?.GetSettings) return;
      try {
        const raw = await settingsHost.GetSettings();
        const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as {
          DataFolder?: string;
          Mo2InstancePath?: string;
        };
        if (!alive) return;
        if (typeof parsed.DataFolder === 'string') setGlobalDataFolder(parsed.DataFolder.trim());
        if (typeof parsed.Mo2InstancePath === 'string') setGlobalMo2Instance(parsed.Mo2InstancePath.trim());
      } catch (err) {
        console.warn('Failed to load FO4IDE settings:', err);
      }
    })();
    return () => { alive = false; };
  }, []);
  return { globalDataFolder, globalMo2Instance };
}

export function useHkxAutoPaths(skeletonPath: string) {
  const [autoFillNote, setAutoFillNote] = useState('');
  const [autoRagdollPath, setAutoRagdollPath] = useState('');
  const [autoMapperPath, setAutoMapperPath] = useState('');
  const [autoProjectPath, setAutoProjectPath] = useState('');
  const [autoSkeletonNifPath, setAutoSkeletonNifPath] = useState('');
  const [autoBodyNifPath, setAutoBodyNifPath] = useState('');

  const autoCharacterPaths = useMemo(() => ({
    skeleton: skeletonPath.trim(),
    ragdoll: autoRagdollPath,
    mapper: autoMapperPath,
    bodyNif: autoBodyNifPath,
    skeletonNif: autoSkeletonNifPath,
    projectHkx: autoProjectPath,
  }), [skeletonPath, autoRagdollPath, autoMapperPath, autoBodyNifPath, autoSkeletonNifPath, autoProjectPath]);

  const applyAuto = (resolved: HkxAutoFillResult) => {
    if (resolved.ragdollPath) setAutoRagdollPath(resolved.ragdollPath);
    if (resolved.mapperPath) setAutoMapperPath(resolved.mapperPath);
    if (resolved.projectPath) setAutoProjectPath(resolved.projectPath);
    if (resolved.skeletonNifPath) setAutoSkeletonNifPath(resolved.skeletonNifPath);
    if (resolved.bodyNifPath) setAutoBodyNifPath(resolved.bodyNifPath);
    setAutoFillNote(resolved.summary);
  };

  return { autoFillNote, autoRagdollPath, autoProjectPath, autoCharacterPaths, setAutoBodyNifPath, applyAuto };
}

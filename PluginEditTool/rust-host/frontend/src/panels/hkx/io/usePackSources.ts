import { useEffect, useRef, useState } from 'react';
import type { HkxObjectView } from './hkxObjects';
import type { HkxRootMotion } from '../animation/hkxRootMotion';
import type { HkxPendingEdit, HkxSkeletonDocument } from '../skeleton/hkxSkeletonDocument';
import type { HkxBehaviorGraph, HkxBehaviorModel } from '../behavior/hkxBehaviorGraph';
import type { HkxRagdoll } from '../skeleton/hkxRagdoll';
import type { HkxMapperFile } from '../behavior/hkxMappers';

export function usePackSources(initialPath: string, skeletonPath: string, animationPath: string, busy: boolean) {
  const [path, setPath] = useState(initialPath);
  const [view, setView] = useState<HkxObjectView | null>(null);
  const [skeleton, setSkeleton] = useState(skeletonPath);
  const [animation, setAnimation] = useState(animationPath);
  const [motion, setMotion] = useState<HkxRootMotion | null>(null);
  const [document, setDocument] = useState<HkxSkeletonDocument | null>(null);
  const [graph, setGraph] = useState<HkxBehaviorGraph | null>(null);
  const [model, setModel] = useState<HkxBehaviorModel | null>(null);
  const [ragdoll, setRagdoll] = useState<HkxRagdoll | null>(null);
  const [mapperFile, setMapperFile] = useState<HkxMapperFile | null>(null);
  const [pending, setPending] = useState<HkxPendingEdit[]>([]);
  const editedPaths = useRef({ path: false, skeleton: false, animation: false });

  useEffect(() => {
    if (!busy && !editedPaths.current.path && path !== initialPath) {
      setPath(initialPath); setView(null); setGraph(null); setModel(null); setRagdoll(null); setMapperFile(null);
    }
  }, [initialPath, busy, path]);
  useEffect(() => {
    if (!busy && !editedPaths.current.skeleton && pending.length === 0 && skeleton !== skeletonPath) {
      setSkeleton(skeletonPath); setDocument(null); setMotion(null);
    }
  }, [skeletonPath, pending.length, busy, skeleton]);
  useEffect(() => {
    if (!busy && !editedPaths.current.animation && animation !== animationPath) {
      setAnimation(animationPath); setMotion(null);
    }
  }, [animationPath, busy, animation]);

  const typePath = (value: string) => { editedPaths.current.path = true; setPath(value); setMapperFile(null); };
  const typeSkeleton = (value: string) => { editedPaths.current.skeleton = true; setSkeleton(value); };
  const typeAnimation = (value: string) => { editedPaths.current.animation = true; setAnimation(value); };

  return {
    path, typePath, view, setView, skeleton, typeSkeleton, animation, typeAnimation, motion, setMotion,
    document, setDocument, graph, setGraph, model, setModel, ragdoll, setRagdoll, mapperFile, setMapperFile,
    pending, setPending,
  };
}

export type PackSources = ReturnType<typeof usePackSources>;

import { useEffect } from 'react';
import * as THREE from 'three';
import type { CellToolSettings } from '../../../util/cellToolSettings';
import { applyCellVisibility, applyHidden, applySkyFrame, setCellExposure, setLightWire } from './cellViewportScene';
import type { CellViewportProps } from './cellViewportTypes';
import type { ViewportRefs } from './useCellViewportRefs';

export function useCellViewportUpdates(refs: ViewportRefs, props: CellViewportProps, tools: CellToolSettings): void {
  const {
    references, geometry, loadTexture, lighting, skyData, lightSettings, hiddenTypes, hiddenRefs, selectedKey,
    selectedKeys, cellGrid, waterHeight, previewItem,
  } = props;
  const {
    meshEntriesRef, selectionSyncRef, gizmoAttachRef, orbitKeyRef, cameraApiRef, lightRigRef, refByKeyRef,
    applyToolsRef, overlaysRebuildRef, lightSettingsRef, skyDomeRef, sceneRadiusRef, rendererRef, keyToInstancesRef,
    worldCenterRef, ghostRef,
  } = refs;

  useEffect(() => {
    applyCellVisibility(meshEntriesRef.current, hiddenTypes, lightSettings.layers);
  }, [hiddenTypes, lightSettings.layers]);

  useEffect(() => {
    selectionSyncRef.current();
    gizmoAttachRef.current?.(selectedKey ?? null);
    if (orbitKeyRef.current !== (selectedKey ?? null)) {
      orbitKeyRef.current = selectedKey ?? null;
      cameraApiRef.current?.setOrbitTarget(selectedKey ?? null);
    }
    if (lightRigRef.current)
      setLightWire(lightRigRef.current, selectedKey ? refByKeyRef.current.get(selectedKey) ?? null : null);
  }, [selectedKey, selectedKeys]);

  useEffect(() => {
    applyToolsRef.current();
  }, [tools]);

  useEffect(() => {
    overlaysRebuildRef.current();
  }, [cellGrid?.x, cellGrid?.y, waterHeight]);

  useEffect(() => {
    lightSettingsRef.current = lightSettings;
    const rig = lightRigRef.current;
    if (rig) applySkyFrame(rig, skyDomeRef.current, skyData, lightSettings, sceneRadiusRef.current);
    if (rendererRef.current) setCellExposure(rendererRef.current, lightSettings);
  }, [lightSettings, skyData, references, geometry, loadTexture, lighting]);

  useEffect(() => {
    applyHidden(keyToInstancesRef.current, hiddenRefs, worldCenterRef.current);
  }, [hiddenRefs]);

  useEffect(() => {
    const ghost = ghostRef.current;
    if (!ghost) return;
    const c = previewItem ? cameraApiRef.current?.viewCentre() : null;
    if (!previewItem || !c) { ghost.hide(); return; }
    const wc = worldCenterRef.current;
    ghost.show(previewItem.modelPath, new THREE.Vector3(c.x - wc.x, c.y - wc.y, c.z - wc.z));
  }, [previewItem]);
}

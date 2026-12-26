import { useEffect, useLayoutEffect, useState } from 'react';
import { errorText } from '../../../core/errors';
import { useCellToolSettings, useCellWorld, useIsPaneActive, type GizmoMode } from './cellViewportInteraction';
import type { CellViewportProps } from './cellViewportTypes';
import { releaseViewportResources, syncViewportRefs, useViewportRefs } from './useCellViewportRefs';
import { useCellViewportScene } from './useCellViewportScene';
import { useCellViewportUpdates } from './useCellViewportUpdates';
import CellViewportToolbar from './CellViewportToolbar';
import './CellViewportToolbar.css';

export type { CellTextureStats } from './cellViewportScene';
export type { CellPlacementApi, CellSceneHost } from './cellViewportTypes';

export default function CellViewport(props: CellViewportProps) {
  const { loadTexture, selectedKey, selectedKeys, onShowNavmesh, worldspace, loadTerrain, loadNeighbours } = props;
  const [tools, setTools] = useCellToolSettings();
  const [gizmoMode, setGizmoModeState] = useState<GizmoMode>('translate');
  const paneActive = useIsPaneActive();
  const refs = useViewportRefs(props, tools, setTools, paneActive);
  const { mountRef, modeApiRef, toolsRef, cellGridRef, onDropLogRef } = refs;
  const world = useCellWorld({ worldspace, loadTerrain, loadNeighbours, geometry: props.geometry, enabled: !!loadTexture,
    range: () => ({ objects: toolsRef.current.worldRange, distant: toolsRef.current.distantLand }), skip: () => cellGridRef.current,
    effectsVisible: () => refs.lightSettingsRef.current.layers.effect,
    onError: error => onDropLogRef.current?.(`x neighbour cell: ${errorText(error)}`) });
  useEffect(() => () => releaseViewportResources(refs), []);
  useEffect(() => { onShowNavmesh?.(tools.navmesh); }, [onShowNavmesh, tools.navmesh]);
  useLayoutEffect(() => { syncViewportRefs(refs, props, tools, setTools, paneActive); });
  useCellViewportScene(refs, props, world, setGizmoModeState);
  useCellViewportUpdates(refs, props, tools);

  return (
    <>
      <div ref={mountRef} className="nif-viewport cell-viewport" />
      <CellViewportToolbar
        mode={gizmoMode}
        onMode={mode => modeApiRef.current(mode)}
        tools={tools}
        onTools={setTools}
        selectionCount={selectedKeys?.size ?? (selectedKey ? 1 : 0)}
        exterior={Boolean(worldspace)}
      />
    </>
  );
}

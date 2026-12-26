import { useEffect, useRef, useState } from 'react';
import * as THREE from 'three';
import { buildConnectMarkers, disposeConnectMarkers } from '../../util/connectMarkers';
import type { CollisionGeo } from '../../util/collisionGeometry';
import type { NifConnectMarker, NifGeo } from './nifGeo';
import { useIsPaneActive } from '../../shell/workbenchContext';
import { collisionGroup, disposeCollisionGroup, highlightPoints, mountNifScene, type ShapeMat } from './nifViewportScene';
import { useCollisionLoad } from './useCollisionLoad';
import type { ViewportStroke } from './nifViewportStroke';

function setWireframe(mats: ShapeMat[], on: boolean) {
  for (const m of mats) m.wireframe = on;
}

export default function NifViewport(
  { data, wireframe, textured, loadTexture, loadCollision, connectPoints, highlight, onPickVertex, keepView, onToggleWireframe, stroke }: {
    data: NifGeo | null;
    wireframe: boolean;
    textured: boolean;
    loadTexture?: (relPath: string, reconstructZ?: boolean) => Promise<string>;
    loadCollision?: () => Promise<CollisionGeo>;
    connectPoints?: NifConnectMarker[];
    highlight?: { block?: number; verts: readonly number[] } | null;
    onPickVertex?: (block: number, vertex: number) => void;
    keepView?: boolean;
    onToggleWireframe?: () => void;
    stroke?: ViewportStroke;
  }
) {
  const mountRef = useRef<HTMLDivElement>(null);
  const matsRef = useRef<ShapeMat[]>([]);
  const sceneRef = useRef<THREE.Scene | null>(null);
  const radiusRef = useRef(1);
  const pointsRef = useRef<THREE.Points | null>(null);
  const pickRef = useRef(onPickVertex);
  const strokeRef = useRef(stroke);
  const keepViewRef = useRef(keepView);
  const savedViewRef = useRef<{ position: THREE.Vector3; target: THREE.Vector3 } | null>(null);
  const paneActive = useIsPaneActive();
  const paneActiveRef = useRef(paneActive);
  const setLoopActiveRef = useRef<(active: boolean) => void>(() => {});
  const [keyWireframe, setKeyWireframe] = useState(false);
  const shownWireframe = wireframe || keyWireframe;
  const toggleWireframeRef = useRef<() => void>(() => {});
  useEffect(() => {
    toggleWireframeRef.current = onToggleWireframe ?? (() => setKeyWireframe(on => !on));
  }, [onToggleWireframe]);
  useEffect(() => { pickRef.current = onPickVertex; }, [onPickVertex]);
  useEffect(() => { strokeRef.current = stroke; }, [stroke]);
  useEffect(() => { keepViewRef.current = keepView; }, [keepView]);
  useEffect(() => {
    paneActiveRef.current = paneActive;
    setLoopActiveRef.current(paneActive);
  }, [paneActive]);

  useEffect(() => {
    const mount = mountRef.current;
    if (!mount || !data || data.shapes.length === 0) return;
    return mountNifScene(mount, data, { wireframe: shownWireframe, textured, loadTexture }, {
      sceneRef, matsRef, radiusRef, keepViewRef, savedViewRef, paneActiveRef, setLoopActiveRef, pickRef, toggleWireframeRef, strokeRef,
    });
  }, [data, textured, loadTexture, onPickVertex]);

  useEffect(() => {
    const scene = sceneRef.current;
    if (pointsRef.current && scene) {
      scene.remove(pointsRef.current);
      pointsRef.current.geometry.dispose();
      (pointsRef.current.material as THREE.Material).dispose();
      pointsRef.current = null;
    }
    if (!scene || !data || !highlight || !highlight.verts.length || highlight.block === undefined) return;
    const points = highlightPoints(data, highlight, radiusRef.current);
    if (!points) return;
    pointsRef.current = points;
    scene.add(points);
    return () => {
      scene.remove(points);
      points.geometry.dispose();
      (points.material as THREE.Material).dispose();
      if (pointsRef.current === points) pointsRef.current = null;
    };
  }, [data, textured, loadTexture, highlight]);

  useEffect(() => {
    setWireframe(matsRef.current, shownWireframe);
  }, [shownWireframe]);

  useEffect(() => {
    const scene = sceneRef.current;
    if (!scene || !connectPoints?.length) return;
    const group = buildConnectMarkers(connectPoints, radiusRef.current);
    scene.add(group);
    return () => {
      scene.remove(group);
      disposeConnectMarkers(group);
    };
  }, [data, textured, loadTexture, connectPoints]);

  const { showCollision, setShowCollision, collision, collisionError } = useCollisionLoad(loadCollision, data);

  useEffect(() => {
    const scene = sceneRef.current;
    if (!scene || !showCollision || !collision) return;
    const group = collisionGroup(collision);
    scene.add(group);
    return () => {
      scene.remove(group);
      disposeCollisionGroup(group);
    };
  }, [collision, showCollision, data, textured, loadTexture]);

  return (
    <div className="nif-viewport-wrap">
      <div ref={mountRef} className="nif-viewport" tabIndex={0} role="application"
        aria-label="NIF viewport (drag or arrow keys to orbit, scroll or +/- to zoom, W for wireframe, R to reset)" />
      {loadCollision && (
        <label className="nif-viewport-collision" title="Decoded collision. Authored collision has not been tested in the game until the owner confirms it.">
          <input type="checkbox" checked={showCollision} onChange={e => setShowCollision(e.target.checked)} /> Collision
          {collisionError && <span className="nif-viewport-collision-error"> {collisionError}</span>}
        </label>
      )}
    </div>
  );
}

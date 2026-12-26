import { useEffect, useRef, useState } from 'react';
import type { HkxBone } from '../../core/backend';
import type { RagdollScene } from './skeleton/hkxRagdollScene';
import { MESH_MODES, parseMeshMode } from '../../util/hkxViewOptions';
import type { MotionState } from '../../util/rootMotionView';
import { useIsPaneActive } from '../../shell/workbenchContext';
import { createView, type HkxView } from './hkxView';
import type { HkxBody } from './hkxViewBody';

export type { HkxBody };

function readSetting(key: string): string | null {
  try { return localStorage.getItem(key); } catch { return null; }
}

function writeSetting(key: string, value: string): void {
  try { localStorage.setItem(key, value); } catch { return; }
}

function BindPoseNote({ bindPose, unmatched, onBindPose }: { bindPose: boolean; unmatched: number; onBindPose: (next: boolean) => void }) {
  return (
    <div className="nif-flabel" role="status">
      <label>
        <input type="checkbox" checked={bindPose} onChange={e => onBindPose(e.target.checked)} /> Bind pose
      </label>
      {unmatched > 0 ? ` ${unmatched} body bone(s) have no skeleton bone of the same name and stay in the bind pose.` : ''}
    </div>
  );
}

export default function HkxViewport(
  { bones, frameKey, ragdoll, body, reference, motion }: {
    bones: HkxBone[] | null; frameKey: string; ragdoll?: RagdollScene | null; body?: HkxBody | null; reference?: HkxBone[] | null;
    motion?: MotionState | null;
  },
) {
  const paneActive = useIsPaneActive();
  const paneActiveRef = useRef(paneActive);
  const mountRef = useRef<HTMLDivElement>(null);
  const viewRef = useRef<HkxView | null>(null);
  const [bindPose, setBindPose] = useState(false);
  const [unmatched, setUnmatched] = useState(0);
  const [showReference, setShowReference] = useState(false);
  const [followTravel, setFollowTravel] = useState(false);
  const [showMotion, setShowMotion] = useState(true);
  const [meshMode, setMeshMode] = useState(() => parseMeshMode(readSetting('hkx.meshMode')));
  const [meshWireframe, setMeshWireframe] = useState(() => readSetting('hkx.meshWireframe') === '1');

  useEffect(() => {
    const mount = mountRef.current;
    if (!mount) return;
    const view = createView(mount);
    view.setActive(paneActiveRef.current);
    viewRef.current = view;
    return () => {
      viewRef.current = null;
      view.dispose();
    };
  }, []);

  useEffect(() => {
    paneActiveRef.current = paneActive;
    viewRef.current?.setActive(paneActive);
  }, [paneActive]);

  useEffect(() => {
    viewRef.current?.setBones(bones, frameKey);
  }, [bones, frameKey]);

  useEffect(() => {
    viewRef.current?.setReference(showReference ? reference ?? null : null);
  }, [reference, showReference]);

  useEffect(() => {
    viewRef.current?.setFollow(followTravel);
  }, [followTravel]);

  useEffect(() => {
    viewRef.current?.setMotion(motion ?? null);
  }, [motion]);

  useEffect(() => {
    viewRef.current?.setMotionVisible(showMotion);
  }, [showMotion]);

  useEffect(() => {
    viewRef.current?.setMesh(meshMode, meshWireframe);
    writeSetting('hkx.meshMode', meshMode);
    writeSetting('hkx.meshWireframe', meshWireframe ? '1' : '0');
  }, [meshMode, meshWireframe]);

  useEffect(() => {
    viewRef.current?.setRagdoll(ragdoll ?? null, frameKey);
  }, [bones, ragdoll, frameKey]);

  const poseRef = useRef({ bones, bindPose });
  useEffect(() => {
    poseRef.current = { bones, bindPose };
  });

  useEffect(() => {
    viewRef.current?.setBody(body ?? null);
    setUnmatched(viewRef.current?.poseBody(poseRef.current.bones, poseRef.current.bindPose) ?? 0);
  }, [body]);

  useEffect(() => {
    setUnmatched(viewRef.current?.poseBody(bones, bindPose) ?? 0);
  }, [bones, bindPose]);

  return (
    <>
      <div ref={mountRef} className="nif-viewport hkx-viewport" />
      <div className="hkx-viewopts">
        <label title={reference ? undefined : 'No reference pose: load a clip with a skeleton first'}>
          <input type="checkbox" checked={showReference} disabled={!reference}
            onChange={e => setShowReference(e.target.checked)} /> Reference pose
        </label>
        {bones ? (
          <label>
            <input type="checkbox" checked={followTravel} onChange={e => setFollowTravel(e.target.checked)} /> Follow travel
          </label>
        ) : null}
        {motion ? (
          <label>
            <input type="checkbox" checked={showMotion} onChange={e => setShowMotion(e.target.checked)} /> Root-motion path
          </label>
        ) : null}
        {body ? (
          <>
            <label>
              Mesh{' '}
              <select aria-label="Mesh mode" value={meshMode} onChange={e => setMeshMode(parseMeshMode(e.target.value))}>
                {MESH_MODES.map(mode => <option key={mode} value={mode}>{mode}</option>)}
              </select>
            </label>
            <label>
              <input type="checkbox" checked={meshWireframe} onChange={e => setMeshWireframe(e.target.checked)} /> Mesh wireframe
            </label>
          </>
        ) : null}
      </div>
      {body ? <BindPoseNote bindPose={bindPose} unmatched={unmatched} onBindPose={setBindPose} /> : null}
    </>
  );
}

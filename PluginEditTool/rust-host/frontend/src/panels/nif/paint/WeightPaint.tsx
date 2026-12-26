import { useEffect, useRef } from 'react';
import type { NifHost } from '../../../core/hosts/nif';
import { useIsPaneActive } from '../../../shell/workbenchContext';
import { baseName } from '../nifPanelText';
import type { ViewPose } from '../nifViewportKeys';
import PaintControls from './PaintControls';
import { cornerColours } from './paintModel';
import { mountPaintScene, type PaintHandlers, type PaintScene } from './paintScene';
import { usePaintSession, type PaintSession } from './usePaintSession';
import './WeightPaint.css';

const NOTHING_MASKED: ReadonlySet<number> = new Set();

function PaintViewport({ session }: { session: PaintSession }) {
  const { loaded, reference, shape, block, settings, display, wireframe, table, masked, trail } = session;
  const mountRef = useRef<HTMLDivElement>(null);
  const sceneRef = useRef<PaintScene | null>(null);
  const poseRef = useRef<{ path: string; view: ViewPose } | null>(null);
  const paneActive = useIsPaneActive();
  const handlers: PaintHandlers = {
    start: session.start,
    move: session.move,
    end: session.end,
    resize: factor => session.change({ radius: settings.radius * factor }),
    toggleWireframe: () => session.setWireframe(on => !on),
  };
  const handlersRef = useRef(handlers);
  useEffect(() => { handlersRef.current = handlers; });

  useEffect(() => {
    const mount = mountRef.current;
    if (!mount || !loaded) return;
    const pose = poseRef.current?.path === loaded.path ? poseRef.current.view : null;
    const scene = mountPaintScene(mount, loaded.geo, reference, handlersRef, pose);
    sceneRef.current = scene;
    return () => {
      poseRef.current = { path: loaded.path, view: scene.dispose() };
      sceneRef.current = null;
    };
  }, [loaded, reference]);

  useEffect(() => {
    const scene = sceneRef.current;
    if (!scene || !loaded) return;
    scene.setActive(block);
    for (const other of loaded.geo.shapes) {
      if (other.block === undefined) continue;
      const active = other.block === block;
      scene.setColours(other.block, cornerColours(other, {
        display: active ? display : 'plain', bone: settings.bone, table: active ? table : null,
        masked: active && masked ? masked : NOTHING_MASKED,
      }));
    }
  }, [loaded, reference, block, display, settings.bone, table, masked]);

  useEffect(() => { sceneRef.current?.setBrush(settings.radius); }, [loaded, reference, settings.radius]);
  useEffect(() => { sceneRef.current?.setTrail(trail); }, [loaded, reference, trail]);
  useEffect(() => { sceneRef.current?.setWireframe(wireframe); }, [loaded, reference, wireframe]);
  useEffect(() => { sceneRef.current?.setRunning(paneActive); }, [loaded, reference, paneActive]);

  return (
    <div className="nif-viewport-wrap">
      <div ref={mountRef} className="nif-viewport" tabIndex={0} role="application"
        aria-label={`Weight paint viewport${shape ? `, painting ${shape.name}` : ''}`} />
    </div>
  );
}

function PaintPanel(props: {
  nif: NifHost;
  nifPath: string;
  appendLog: (line: string) => void;
  onDirtyChange: (dirty: boolean) => void;
  isTemporaryCopy: (path: string) => boolean;
}) {
  const session = usePaintSession(props);
  const { loaded, busy, notice, error, load, pending, temporary, undo, discard, save } = session;
  return (
    <div className="papyrus-output paint-root">
      <div className="paint-head">
        <button type="button" className="sidebar-action-btn" onClick={() => void load()} disabled={busy || !props.nifPath.trim()}>
          {busy ? 'Working…' : 'Load for painting'}
        </button>
        {loaded && (<>
          <span className="paint-note">Painting {loaded.path}</span>
          <span className={`nif-dirty-count ${pending ? 'on' : ''}`}>
            {pending ? `${pending} unsaved stroke${pending > 1 ? 's' : ''}` : 'No unsaved strokes'}
          </span>
          <button type="button" className="sidebar-action-btn" onClick={() => void undo()} disabled={busy || !pending}>Undo stroke</button>
          <button type="button" className="sidebar-action-btn" onClick={() => void discard()} disabled={busy || !pending}>Discard</button>
          <button type="button" className="papyrus-run nif-save-btn" onClick={() => void save()} disabled={busy || !pending || temporary}>Save</button>
          {temporary && <span className="paint-error">Temporary copy -- Browse… to the original to save: {baseName(loaded.path)}</span>}
        </>)}
        {notice && <span className="paint-ok">{notice}</span>}
        {error && <span className="paint-error" role="alert">{error}</span>}
      </div>
      {loaded
        ? <div className="paint-body"><PaintControls session={session} /><PaintViewport session={session} /></div>
        : <div className="nif-view-empty">Pick a skinned .nif, then Load for painting.</div>}
    </div>
  );
}

export default function WeightPaint({ nif, ...rest }: {
  nif: NifHost | undefined;
  nifPath: string;
  appendLog: (line: string) => void;
  onDirtyChange: (dirty: boolean) => void;
  isTemporaryCopy: (path: string) => boolean;
}) {
  return nif ? <PaintPanel nif={nif} {...rest} />
    : <div className="papyrus-output paint-root"><div className="nif-view-empty">NIF bridge unavailable.</div></div>;
}

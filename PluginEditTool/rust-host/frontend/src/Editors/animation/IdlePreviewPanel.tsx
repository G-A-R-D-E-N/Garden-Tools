import { useEffect, useRef, useState } from 'react';
import { getBackend, getHkx } from '../../core/backend';
import { errorText } from '../../core/errors';
import { extractAnimationAsset, type HkxIndexSources } from '../../panels/hkx/animation/hkxAnimationIndexClient';
import { readBehaviorAuthoring } from '../../panels/hkx/behavior/behaviorAuthoringClient';
import {
  OPEN_HKX_CLIP_EVENT, behaviorClipEntry, clipForEvent, loadRaceSkeletons, meshesEntry, raceForAsset,
  type HkxClipRequest, type RaceSkeleton,
} from './idlePreview';

type Body = 'male' | 'female';

async function readSources(): Promise<HkxIndexSources> {
  const settings = window.chrome?.webview?.hostObjects?.settings;
  const sources: HkxIndexSources = { dataFolder: '', mo2Folder: '', profile: '' };
  if (!settings?.GetSettings) return sources;
  const raw = await settings.GetSettings();
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { DataFolder?: string; Mo2InstancePath?: string };
  if (typeof parsed.DataFolder === 'string') sources.dataFolder = parsed.DataFolder.trim();
  if (typeof parsed.Mo2InstancePath === 'string') sources.mo2Folder = parsed.Mo2InstancePath.trim();
  return sources;
}

function useRaceSkeletons() {
  const [races, setRaces] = useState<RaceSkeleton[]>([]);
  const [race, setRace] = useState('');
  const [loadError, setLoadError] = useState('');
  useEffect(() => {
    let alive = true;
    const b = getBackend();
    if (!b || typeof b.GetRaceSkeletons !== 'function') return;
    loadRaceSkeletons(b).then(list => {
      if (alive) setRaces(list);
    }).catch(e => { if (alive) setLoadError(errorText(e)); });
    return () => { alive = false; };
  }, []);
  return { races, race, setRace, loadError };
}

async function findAnimation(
  hkx: NonNullable<ReturnType<typeof getHkx>>, sources: HkxIndexSources,
  { behaviorGraph, animationEvent, animationFile }: { behaviorGraph: string; animationEvent: string; animationFile: string },
): Promise<string | null> {
  const direct = meshesEntry(animationFile);
  if (direct) return direct;
  const behaviorEntry = meshesEntry(behaviorGraph);
  const graph = await extractAnimationAsset(hkx, sources, behaviorEntry);
  const clip = clipForEvent(await readBehaviorAuthoring(hkx, graph.path), animationEvent);
  return clip ? behaviorClipEntry(behaviorEntry, clip) : null;
}

export default function IdlePreview({ behaviorGraph, animationEvent, animationFile }: {
  behaviorGraph: string;
  animationEvent: string;
  animationFile: string;
}) {
  const { races, race, setRace, loadError } = useRaceSkeletons();
  const [body, setBody] = useState<Body>('male');
  const [busy, setBusy] = useState(false);
  const [failure, setFailure] = useState<{ source: string; text: string } | null>(null);
  const source = [behaviorGraph, animationEvent, animationFile].join('\n');
  const sourceRef = useRef(source);
  useEffect(() => { sourceRef.current = source; }, [source]);
  const picked = races.find(r => r.formKey === race) ?? raceForAsset(races, behaviorGraph.trim() || animationFile);
  const skeleton = picked ? picked[body] : null;
  const error = loadError || (failure?.source === source ? failure.text : '');
  const hasSource = animationFile.trim() !== '' || (behaviorGraph.trim() !== '' && animationEvent.trim() !== '');

  const preview = async () => {
    const hkx = getHkx();
    if (!hkx || !skeleton) return;
    const started = source;
    // Invariant: a preview started for one idle opens no clip, and shows no error, once another idle is shown.
    const current = () => sourceRef.current === started;
    setBusy(true);
    setFailure(null);
    try {
      const sources = await readSources();
      const animation = await findAnimation(hkx, sources, { behaviorGraph, animationEvent, animationFile });
      if (animation === null) {
        setFailure({ source: started, text: `No clip in ${behaviorGraph} plays after ${animationEvent}. Only that behaviour file is searched, not the files it hands off to.` });
        return;
      }
      const [skeletonFile, animationAsset] = await Promise.all([
        extractAnimationAsset(hkx, sources, skeleton),
        extractAnimationAsset(hkx, sources, animation),
      ]);
      if (!current()) return;
      const detail: HkxClipRequest = { skeleton: skeletonFile.path, animation: animationAsset.path };
      window.dispatchEvent(new CustomEvent<HkxClipRequest>(OPEN_HKX_CLIP_EVENT, { detail }));
    } catch (e) {
      setFailure({ source: started, text: errorText(e) });
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="rec-new" role="group" aria-label="Preview idle">
      <select aria-label="Race skeleton" value={picked?.formKey ?? ''} onChange={e => setRace(e.target.value)} disabled={races.length === 0}>
        {races.map(r => <option key={r.formKey} value={r.formKey}>{r.editorId || r.formKey}</option>)}
      </select>
      <select aria-label="Body" value={body} onChange={e => setBody(e.target.value as Body)}>
        <option value="male">Male</option>
        <option value="female">Female</option>
      </select>
      <button type="button" className="sidebar-action-btn" disabled={busy || !skeleton || !hasSource || !getHkx()}
        onClick={() => void preview()}>Preview on skeleton</button>
      {picked && !skeleton && <p className="rec-muted">{picked.editorId || picked.formKey} has no {body} skeleton.</p>}
      {!hasSource && <p className="rec-muted">Set an animation file, or a behaviour graph and an animation event, to preview this idle.</p>}
      {error && <p className="rec-error" role="alert">{error}</p>}
    </div>
  );
}

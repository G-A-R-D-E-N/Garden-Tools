import { useCallback, useEffect, useRef, useState } from 'react';
import type { Backend } from '../../core/backend';
import type { HkxAuthoringModel } from '../../panels/hkx/behavior/behaviorAuthoringClient';
import { resolveClipAnimationPath } from '../../panels/hkx/behavior/bgsGraphLayout';

export const OPEN_HKX_CLIP_EVENT = 'fo4:open-hkx-clip';

export interface HkxClipRequest {
  skeleton: string;
  animation: string;
}

export type NumberedClipRequest = HkxClipRequest & { n: number };

// Invariant: n keeps rising across clears, so a request made after the panel took and cleared the last one still reads as new.
export function useHkxClipRequests(onRequest: () => void): [NumberedClipRequest | null, () => void] {
  const [request, setRequest] = useState<NumberedClipRequest | null>(null);
  const counter = useRef(0);
  const onRequestRef = useRef(onRequest);
  useEffect(() => { onRequestRef.current = onRequest; }, [onRequest]);
  const clear = useCallback(() => setRequest(null), []);
  useEffect(() => {
    const open = (event: Event) => {
      const detail = (event as CustomEvent<HkxClipRequest>).detail;
      if (!detail?.skeleton || !detail.animation) return;
      counter.current += 1;
      setRequest({ ...detail, n: counter.current });
      onRequestRef.current();
    };
    window.addEventListener(OPEN_HKX_CLIP_EVENT, open);
    return () => window.removeEventListener(OPEN_HKX_CLIP_EVENT, open);
  }, []);
  return [request, clear];
}

export interface RaceSkeleton {
  formKey: string;
  editorId: string;
  male: string | null;
  female: string | null;
}

export async function loadRaceSkeletons(b: Backend): Promise<RaceSkeleton[]> {
  const raw = JSON.parse(await b.GetRaceSkeletons()) as { races?: RaceSkeleton[] };
  return raw.races ?? [];
}

export function meshesEntry(path: string): string {
  const entry = path.trim().replace(/\\/g, '/').toLowerCase().replace(/^\/+/, '');
  if (!entry) return '';
  return entry.startsWith('meshes/') ? entry : `meshes/${entry}`;
}

export function raceForAsset(races: RaceSkeleton[], asset: string): RaceSkeleton | undefined {
  const folder = /^meshes\/actors\/[^/]+\//.exec(meshesEntry(asset))?.[0];
  const shared = folder ? races.filter(race => [race.male, race.female].some(path => path && meshesEntry(path).startsWith(folder))) : [];
  const pool = shared.length > 0 ? shared : races;
  return pool.find(race => race.editorId === 'HumanRace') ?? pool[0];
}

export function behaviorClipEntry(behaviorEntry: string, animation: string): string {
  return meshesEntry(resolveClipAnimationPath(behaviorEntry, animation));
}

function childrenOf(model: HkxAuthoringModel, node: number): number[] {
  const out: number[] = [];
  model.state_machines.forEach((machine, index) => {
    if (machine.node !== node) return;
    const states = model.states.filter(state => state.state_machine === index);
    states.sort((a, b) => Number(b.state_id === machine.start_state_id) - Number(a.state_id === machine.start_state_id));
    for (const state of states) out.push(state.generator_node);
  });
  model.blenders.forEach((blender, index) => {
    if (blender.node !== node) return;
    for (const child of model.blend_children) if (child.blender === index) out.push(child.generator_node);
  });
  for (const edge of model.edges) if (edge.parent === node) out.push(edge.child);
  return out;
}

// Constraint: only the graph read here is searched; a state that hands off to another behaviour file is not followed.
export function clipForEvent(model: HkxAuthoringModel, eventName: string): string | null {
  const wanted = eventName.trim().toLowerCase();
  if (!wanted) return null;
  const eventIndex = model.events.findIndex(event => event.name.toLowerCase() === wanted);
  if (eventIndex < 0) return null;
  const queue: number[] = [];
  for (const transition of model.transitions) {
    if (transition.event_id !== eventIndex) continue;
    const target = model.states.find(state => state.state_machine === transition.state_machine && state.state_id === transition.to_state_id);
    if (target) queue.push(target.generator_node);
  }
  const seen = new Set<number>();
  while (queue.length > 0) {
    const node = queue.shift()!;
    if (seen.has(node)) continue;
    seen.add(node);
    const clip = model.clips.find(candidate => candidate.node === node && candidate.animation);
    if (clip) return clip.animation;
    queue.push(...childrenOf(model, node));
  }
  return null;
}

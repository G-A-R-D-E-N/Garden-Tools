import { useEffect, useState } from 'react';
import { getBackend, type HkxHost } from '../../../core/backend';
import { errorText } from '../../../core/errors';
import { raceForAsset, type RaceSkeleton } from '../../../Editors/animation/idlePreview';
import {
  describeAnimationIndex, extractAnimationAsset, looseFilePath, readAnimationIndex,
  type HkxAnimationActor, type HkxAnimationIndexReply, type HkxAnimationIndexRequest,
  type HkxAnimationProvider, type HkxExtractedAsset, type HkxIndexSources,
} from './hkxAnimationIndexClient';

export const PAGE = 200;

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));

const extractedKey = (file: string) => `hkx.extractedAsset:${file}`;

const unsaved = new Map<string, string>();

export function rememberExtracted({ path, extracted, asset }: Pick<HkxExtractedAsset, 'path' | 'extracted' | 'asset'>) {
  if (!extracted || !asset) return;
  try {
    localStorage.setItem(extractedKey(path), asset);
    unsaved.delete(path);
  } catch {
    unsaved.set(path, asset);
  }
}

export const assetPathOf = (file: string) => unsaved.get(file) ?? localStorage.getItem(extractedKey(file)) ?? file;

const looseRoots = new Map<string, string>();

function noteProvider(file: string, provider: HkxAnimationProvider | null | undefined) {
  if (provider?.origin === 'loose' && provider.source) looseRoots.set(file, provider.source);
  else looseRoots.delete(file);
}

export const bodyTextureRoot = (meshFile: string, dataRoot: string) =>
  looseRoots.get(meshFile) ?? /^(.+)[\\/]meshes[\\/]/i.exec(meshFile)?.[1] ?? dataRoot;

export type IndexQuery = Omit<HkxAnimationIndexRequest, 'resolvePath' | 'offset' | 'limit' | 'refresh'>;
// A pick that returns or resolves false means the file could not be shown.
export type OpenAsset = (provider: HkxAnimationProvider | null, path: string, pick: (file: string) => unknown) => Promise<boolean>;
export type RunIndex = (patch: Partial<HkxAnimationIndexRequest>) => Promise<void>;

export function useAnimationIndex(host: HkxHost | undefined, query: IndexQuery) {
  const [reply, setReply] = useState<HkxAnimationIndexReply | null>(null);
  const [actor, setActor] = useState<HkxAnimationActor | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [used, setUsed] = useState<HkxIndexSources | null>(null);

  const run: RunIndex = async patch => {
    if (!host || (!query.dataFolder && !query.mo2Folder)) return;
    setBusy(true);
    setError('');
    const request: HkxAnimationIndexRequest = { ...query, resolvePath: '', offset: 0, limit: PAGE, refresh: false, ...patch };
    try {
      const found = await readAnimationIndex(host, request);
      setReply(found);
      setUsed({ dataFolder: request.dataFolder, mo2Folder: request.mo2Folder, profile: request.profile });
      setNotice(describeAnimationIndex(found));
      if (found.actor) setActor(found.actor);
      else if (request.refresh) setActor(null);
    } catch (e) {
      setReply(null);
      setActor(null);
      setError(messageOf(e));
      setNotice('');
    } finally {
      setBusy(false);
    }
  };

  const fileOf = async (provider: HkxAnimationProvider | null, path: string): Promise<string> => {
    const loose = looseFilePath(provider, path);
    if (loose) {
      noteProvider(loose, provider);
      return loose;
    }
    if (!host || !used) throw new Error('index the animations before opening an archive file');
    const reply = await extractAnimationAsset(host, used, path);
    rememberExtracted(reply);
    noteProvider(reply.path, reply.provider);
    return reply.path;
  };

  const open: OpenAsset = async (provider, path, pick) => {
    setBusy(true);
    setError('');
    try {
      return await pick(await fileOf(provider, path)) !== false;
    } catch (e) {
      setError(messageOf(e));
      return false;
    } finally {
      setBusy(false);
    }
  };

  const dataRoot = reply?.data_folder ?? used?.dataFolder ?? '';

  return { reply, actor, notice, error, busy, run, open, dataRoot };
}

export interface ActorBodyMesh {
  mesh: string;
  female: boolean;
  body: boolean;
}

export interface ActorBodyRace extends RaceSkeleton {
  meshes: ActorBodyMesh[];
  notes: string[];
}

/** Null when this host has no record backend. */
export async function readActorBodies(actorFolder: string): Promise<ActorBodyRace[] | null> {
  const backend = getBackend();
  if (!backend?.GetActorBodies) return null;
  const raw = JSON.parse(await backend.GetActorBodies(actorFolder)) as { races?: ActorBodyRace[] };
  return raw.races ?? [];
}

export function actorBodyMesh(races: ActorBodyRace[], actorFolder: string): string | null {
  const dressed = races.filter(race => race.meshes.length > 0);
  const race = raceForAsset(dressed, `${actorFolder}/`) as ActorBodyRace | undefined;
  if (!race) return null;
  const body = race.meshes.find(m => m.body && !m.female) ?? race.meshes.find(m => m.body);
  if (body) return body.mesh;
  const only = new Set(race.meshes.map(m => m.mesh));
  return only.size === 1 ? race.meshes[0].mesh : null;
}

interface Recorded {
  folder: string;
  races: ActorBodyRace[];
  notes: string[];
}

const NOTHING: Recorded = { folder: '', races: [], notes: [] };

export function useActorBodies(actorFolder: string): Recorded {
  const [state, setState] = useState<Recorded>(NOTHING);
  useEffect(() => {
    let alive = true;
    readActorBodies(actorFolder).then(races => {
      if (!alive || !races) return;
      const notes = races.flatMap(race => race.notes.map(note => `${race.editorId}: ${note}`));
      const dressed = races.filter(race => race.meshes.length > 0);
      if (dressed.length === 0) notes.push('No race record gives this folder a skin mesh, so the body is picked by folder');
      setState({ folder: actorFolder, races: dressed, notes });
    }).catch(error => {
      if (alive) setState({ folder: actorFolder, races: [], notes: [`Race records not read: ${errorText(error)}`] });
    });
    return () => { alive = false; };
  }, [actorFolder]);
  return state.folder === actorFolder ? state : NOTHING;
}

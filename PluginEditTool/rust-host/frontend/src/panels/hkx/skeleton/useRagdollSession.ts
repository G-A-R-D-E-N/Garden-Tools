import { useLayoutEffect, useState } from 'react';
import type { HkxHost } from '../../../core/backend';
import {
  limitFieldsOf, loadRagdoll, NO_SHAPE_EDITS, runPreview, saveRagdoll, storedLimits,
  type Impulse, type LimitField, type LimitValues, type PoseBone, type PreviewReply, type RagdollView, type StagedShapeEdits,
} from './hkxRagdollClient';
import { buildRagdollScene, type RagdollOverlays, type RagdollScene, type RagdollSelection } from './hkxRagdollScene';

const messageOf = (e: unknown) => (e instanceof Error ? e.message : String(e));
const NO_SELECTION: RagdollSelection = { body: null, constraint: null };
type Draft = Partial<Record<LimitField, string>>;

export function useRagdollSession(host: HkxHost | undefined, onScene?: (scene: RagdollScene | null) => void) {
  const [loadedPath, setLoadedPath] = useState('');
  const [view, setView] = useState<RagdollView | null>(null);
  const [selection, setSelection] = useState<RagdollSelection>(NO_SELECTION);
  const [pinned, setPinned] = useState<number[]>([]);
  const [impulses, setImpulses] = useState<Impulse[]>([]);
  const [bodyCollision, setBodyCollision] = useState(true);
  const [drafts, setDrafts] = useState<Record<number, Draft>>({});
  const draft: Draft = (selection.constraint === null ? undefined : drafts[selection.constraint]) ?? {};
  const setDraft = (next: Draft) => {
    const id = selection.constraint;
    if (id !== null) setDrafts({ ...drafts, [id]: next });
  };
  const [previewOverrides, setPreviewOverrides] = useState<Record<number, LimitValues>>({});
  const [staged, setStaged] = useState<Record<number, LimitValues>>({});
  const [stagedShapes, setStagedShapes] = useState<StagedShapeEdits>(NO_SHAPE_EDITS);
  const [loadCount, setLoadCount] = useState(0);
  const [overlays, setOverlays] = useState<RagdollOverlays>({ skeleton: true, mesh: false, ragdoll: true });
  const [preview, setPreview] = useState<PreviewReply | null>(null);
  const [notice, setNotice] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);

  const guarded = async (work: () => Promise<void>) => {
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (e) {
      setError(messageOf(e));
      setNotice('');
    } finally {
      setBusy(false);
    }
  };

  useLayoutEffect(() => {
    onScene?.(buildRagdollScene(view, preview, overlays, selection, loadedPath));
  }, [view, preview, overlays, selection, loadedPath, onScene]);

  const load = (path: string) => guarded(async () => {
    if (!host) return;
    const loaded = await loadRagdoll(host, path);
    setView(loaded);
    setLoadedPath(path);
    setSelection(NO_SELECTION);
    setPinned([]);
    setImpulses([]);
    setPreview(null);
    setPreviewOverrides({});
    setStaged({});
    setStagedShapes(NO_SHAPE_EDITS);
    setDrafts({});
    setLoadCount(count => count + 1);
    setNotice(`${loaded.bodies.length} bodies, ${loaded.constraints.length} constraints`);
  });

  const simulate = (pose?: PoseBone[]) => guarded(async () => {
    if (!host) return;
    const result = await runPreview(host, loadedPath, previewOverrides, 120, 24, pose, { impulses, bodyCollision });
    setPreview(result);
    setNotice(`preview ran ${result.steps} steps; nothing was saved`);
  });

  const save = (outPath: string) => guarded(async () => {
    if (!host) return;
    const saved = await saveRagdoll(host, loadedPath, outPath, staged, false, stagedShapes);
    setNotice(`saved ${saved.path}`);
  });

  const selectConstraint = (id: number) => {
    const row = view?.constraints.find(c => c.id === id);
    if (!row) return;
    const reselected = selection.constraint === id;
    setSelection({ body: null, constraint: id });
    if (drafts[id] && !reselected) return;
    const shown = { ...storedLimits(row), ...staged[id] };
    const next: Draft = {};
    for (const field of limitFieldsOf(row)) next[field] = shown[field] === undefined ? '' : String(shown[field]);
    setDrafts({ ...drafts, [id]: next });
  };

  const selectBody = (id: number) => setSelection({ body: id, constraint: null });
  const recover = () => { setPreviewOverrides({}); setImpulses([]); setPreview(null); };
  const togglePin = (id: number) => setPinned(pinned.includes(id) ? pinned.filter(at => at !== id) : [...pinned, id]);
  const toggle = (key: keyof RagdollOverlays) => setOverlays({ ...overlays, [key]: !overlays[key] });

  return {
    view, selection, pinned, togglePin, impulses, setImpulses, bodyCollision, setBodyCollision, draft, setDraft, previewOverrides, setPreviewOverrides, staged, setStaged, stagedShapes, setStagedShapes,
    loadCount, overlays, preview, notice, error, busy, load, simulate, save, selectConstraint, selectBody, recover, toggle,
  };
}

export type RagdollSession = ReturnType<typeof useRagdollSession>;

import { useCallback, useEffect, useRef, useState } from 'react';
import type { SwfHost } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import { useIsPaneActive } from '../../shell/workbenchContext';
import type { AbcReply } from './SwfAbcPage';
import { errorText, host, parse, type InstanceRow, type StateReply } from './swfModel';
import { useSwfAbc, useSwfArchives, useSwfLabels, useSwfPreview, useSwfReport } from './useSwfData';
import { useSwfCharacters, useSwfPlacements } from './useSwfObjects';

function useUndoShortcuts(command: (action: 'undo' | 'redo') => Promise<void>) {
  const paneActive = useIsPaneActive();

  useEffect(() => {
    if (!paneActive) return;
    const onKey = (event: KeyboardEvent) => {
      if (!(event.ctrlKey || event.metaKey)) return;
      if (event.target instanceof HTMLTextAreaElement) return;
      if (event.key === 'z' && !event.shiftKey) { event.preventDefault(); void command('undo'); }
      else if ((event.key === 'z' && event.shiftKey) || event.key === 'y') { event.preventDefault(); void command('redo'); }
    };
    window.addEventListener('keydown', onKey);
    return () => window.removeEventListener('keydown', onKey);
  }, [paneActive, command]);
}

export function useSwfMovie() {
  const [timeline, setTimeline] = useState(0);
  const [frame, setFrame] = useState(0);
  const [instances, setInstances] = useState<InstanceRow[]>([]);
  const [state, setState] = useState<StateReply>({ revision: 0, undo: 0, redo: 0, dirty: false });
  const [error, setError] = useState('');

  const preview = useSwfPreview(setError);
  const { applyRevision } = preview;
  const commit = useCallback(async (reply: StateReply) => {
    if (reply.error) { setError(reply.error); return false; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    return true;
  }, [applyRevision]);
  const characters = useSwfCharacters(setError, commit);
  const { loadCharacters } = characters;
  const labels = useSwfLabels({ setError, commit, loadCharacters, timeline, frame });
  const { loadLabels, setSelectedLabel } = labels;
  const placements = useSwfPlacements(setError, commit, frame);
  const abc = useSwfAbc();
  const { loadAbc } = abc;
  const report = useSwfReport();
  const archives = useSwfArchives(setError);

  const refresh = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const nextState = parse<StateReply>(await bridge.State());
    if (nextState.error) { setError(nextState.error); return; }
    setState(nextState);
    await applyRevision(nextState.revision);
    setSelectedLabel(null);
    await loadCharacters();
    await loadLabels(timeline);
    await loadAbc();
  }, [timeline, loadCharacters, loadLabels, setSelectedLabel, applyRevision, loadAbc]);

  const command = useCallback(async (action: 'undo' | 'redo' | 'save') => {
    const bridge = host();
    if (!bridge) return;
    const reply = action === 'undo' ? await bridge.Undo() : action === 'redo' ? await bridge.Redo() : await bridge.Save();
    const parsed = parse<StateReply & { saved?: string }>(reply);
    if (parsed.error) { setError(parsed.error); return; }
    setError('');
    await refresh();
  }, [refresh]);

  useUndoShortcuts(command);

  const saveAs = async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ saved?: string }>(await bridge.SaveAs('Save the SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*'));
    if (reply.error) { setError(reply.error); return; }
    if (!reply.saved) return;
    setError('');
    await refresh();
  };

  const importBitmap = async (path: string, colours: number, tolerance: number) => {
    const bridge = host();
    if (!bridge) return false;
    const reply = parse<StateReply>(await bridge.ImportBitmap(path, colours, Math.round(tolerance * 10)));
    if (reply.error) { setError(reply.error); return false; }
    setError('');
    setState(reply);
    // Constraint: the import inserts tags, so every tag index held by a selection is stale.
    placements.reset();
    characters.reset();
    await refresh();
    await placements.load(bridge);
    await pickFrame(timeline, frame);
    return true;
  };

  const abcApplied = async (reply: AbcReply) => {
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    await loadAbc();
  };

  const pickFrame = async (nextTimeline: number, nextFrame: number) => {
    const bridge = host();
    if (!bridge) return;
    setTimeline(nextTimeline);
    setFrame(nextFrame);
    if (nextTimeline !== timeline) await loadLabels(nextTimeline);
    const rows = parse<{ rows: InstanceRow[] }>(await bridge.Frame(nextTimeline, nextFrame));
    if (rows.error) { setError(rows.error); return; }
    setInstances(rows.rows ?? []);
  };

  return {
    timeline, frame, instances, setInstances, state, setState, error, setError,
    preview, characters, labels, placements, abc, report, archives,
    saveAs, command, abcApplied, importBitmap, pickFrame,
  };
}

export type SwfMovie = ReturnType<typeof useSwfMovie>;

async function loadMovie(bridge: SwfHost, movie: SwfMovie) {
  const { preview, timeline, frame } = movie;
  await movie.characters.loadCharacters();
  await movie.labels.loadLabels(timeline);
  const root = parse<{ frameCount?: number }>(await bridge.Timeline(0));
  if (root.error) movie.setError(root.error);
  const rootCount = root.frameCount ?? 0;
  preview.setRootFrames(rootCount);
  const rows = parse<{ rows: InstanceRow[] }>(await bridge.Frame(timeline, frame));
  movie.setInstances(rows.rows ?? []);
  await movie.placements.load(bridge);
  await movie.abc.loadAbc();
  await movie.report.load(bridge);
  if (rootCount > 0) await preview.showFrame(0);
}

export function useSwfOpen(movie: SwfMovie) {
  const { confirm: askConfirm } = useDialogs();
  const [path, setPath] = useState('');
  const [busy, setBusy] = useState(false);
  const [docName, setDocName] = useState('');
  const [documentId, setDocumentId] = useState(0);
  const documentSeq = useRef(0);
  const { state, setError } = movie;

  const resetDocument = () => {
    setBusy(true);
    setError('');
    movie.archives.clear();
    movie.abc.reset();
    setDocumentId(0);
    movie.characters.reset();
    movie.placements.reset();
    movie.preview.reset();
    movie.report.reset();
  };

  const openWith = async (request: (bridge: SwfHost) => Promise<string>, name: string) => {
    const bridge = host();
    if (!bridge) return;
    if (state.dirty && !await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'Opening another SWF replaces the open movie and discards its unsaved changes.',
    })) return;
    resetDocument();
    try {
      const opened = parse<StateReply>(await request(bridge));
      if (opened.error) { setError(opened.error); return; }
      movie.setState(opened);
      setDocName(name);
      setDocumentId(++documentSeq.current);
      movie.preview.markDrawn(opened.revision);
      movie.labels.setSelectedLabel(null);
      await loadMovie(bridge, movie);
    } catch (caught) {
      setError(errorText(caught));
    } finally {
      setBusy(false);
    }
  };

  const open = async (target: string) => {
    if (!target.trim()) return;
    await openWith(bridge => bridge.Open(target.trim()), target.trim());
  };

  const browse = async () => {
    const bridge = host();
    if (!bridge) return;
    try {
      const picked = await bridge.BrowseForFile('Open a SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*');
      if (!picked) return;
      setPath(picked);
      await open(picked);
    } catch (caught) {
      setError(errorText(caught));
    }
  };

  return { path, setPath, busy, docName, documentId, openWith, open, browse };
}

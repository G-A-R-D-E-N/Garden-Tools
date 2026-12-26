import { useRef, useState } from 'react';
import type { NifHost } from '../../core/backend';
import type { NifTree } from './NifEditor';
import { baseName } from './nifPanelText';

export function useNifTree({ nif, nifPath, editorDirty, connectDirty, segmentsDirty, confirmDiscard, setBusy, setGeoInfo, appendLog, loadGeo }: {
  nif: NifHost | undefined;
  nifPath: string;
  editorDirty: boolean;
  connectDirty: boolean;
  segmentsDirty: boolean;
  confirmDiscard: (dirty: boolean, message: string) => Promise<boolean>;
  setBusy: (busy: boolean) => void;
  setGeoInfo: (info: string) => void;
  appendLog: (line: string) => void;
  loadGeo: (path?: string) => Promise<void>;
}) {
  const [treeRev, setTreeRev] = useState(0);
  const [editorSession, setEditorSession] = useState(0);
  const [tree, setTree] = useState<NifTree | null>(null);
  const [treePath, setTreePath] = useState('');
  const treeSeq = useRef(0);

  const loadTree = async (path?: string, afterOwnSave = false) => {
    const p = (path ?? nifPath).trim();
    if (!nif || !p) return;
    if (!afterOwnSave && !await confirmDiscard(editorDirty || connectDirty || segmentsDirty,
      `Loading ${baseName(p)} replaces the open file and discards its unsaved edits.`)) return;
    const seq = ++treeSeq.current;
    setBusy(true); setGeoInfo('Loading…');
    try {
      const raw = await nif.Tree(p);
      if (seq !== treeSeq.current) return;
      const parsed = JSON.parse(raw) as NifTree & { error?: string };
      if (parsed.error) throw new Error(parsed.error);
      if (!parsed.blocks) throw new Error('no blocks');
      setTree(parsed);
      setTreePath(p);
      if (!afterOwnSave) setEditorSession(s => s + 1);
      setGeoInfo(`${parsed.blocks.length} editable block(s)`);
      appendLog(`• editing ${baseName(p)}`);
      await loadGeo(p);
    } catch (e) {
      if (seq === treeSeq.current) setGeoInfo('Could not load tree: ' + (e instanceof Error ? e.message : String(e)));
    } finally { if (seq === treeSeq.current) setBusy(false); }
  };

  const abandonTreeLoad = () => { treeSeq.current++; setBusy(false); };
  const editorVersion = treeSeq.current;
  const onEditorSaved = () => {
    if (treeSeq.current !== editorVersion) return;
    setTreeRev(r => r + 1); void loadTree(treePath, true);
  };

  return { tree, treePath, treeRev, editorSession, loadTree, abandonTreeLoad, onEditorSaved };
}

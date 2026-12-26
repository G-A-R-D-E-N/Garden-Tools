import { useState } from 'react';
import type { NifHost } from '../core/backend';
import { useDialogs } from '../core/useDialogs';
import { NOT_GAME_CHECKED, SAVED, errorText, parseTable, samePath, type SegmentTable, type wireValue } from './segmentsModel';
import type { SegmentDraft } from './useSegmentDraft';

interface SaveContext {
  nif: NifHost;
  nifPath: string;
  loadedPath: string;
  appendLog: (line: string) => void;
  setBusy: (busy: boolean) => void;
  setMessage: (message: string) => void;
  loadTable: (block: number) => Promise<void>;
}

async function saveSegments(saveAs: boolean, draft: SegmentTable, wire: ReturnType<typeof wireValue>, ctx: SaveContext) {
  const { nif, nifPath, loadedPath, appendLog, setBusy, setMessage, loadTable } = ctx;
  if (loadedPath && loadedPath !== nifPath) {
    setMessage('The path field changed after this table was loaded. Reload segments before saving so edits are not applied from a different file.');
    return;
  }
  const sourcePath = loadedPath || nifPath;
  setBusy(true);
  setMessage('');
  try {
    let outNif = '';
    if (saveAs) {
      outNif = await nif.BrowseForSave('Save NIF as', 'NIF mesh (*.nif)|*.nif');
      if (!outNif) return;
    }
    const payload = JSON.stringify([{ id: draft.block, key: 'segments', value: { ...wire, ssfFile: draft.ssfFile ?? '' } }]);
    const targetPath = saveAs ? outNif : sourcePath;
    const res = await nif.ApplyEdits(sourcePath, payload, targetPath, draft.source ?? '', true);
    const ok = /set OK/.test(res) || samePath(res, targetPath);
    appendLog(ok ? `✓ saved segments of block ${draft.block}${saveAs ? ' (as new file)' : ''}` : `✗ segments save failed -- ${res}`);
    if (ok && saveAs) {
      setMessage(`Saved a copy to ${outNif}. ` + NOT_GAME_CHECKED);
    } else if (ok) {
      await loadTable(draft.block);
      setMessage(SAVED);
    } else {
      setMessage(res);
    }
  } catch (e) {
    const msg = errorText(e);
    appendLog('✗ segments save failed -- ' + msg);
    setMessage(msg);
  } finally { setBusy(false); }
}

export function useSegmentHost(nif: NifHost | undefined, nifPath: string, appendLog: (line: string) => void, state: SegmentDraft) {
  const [blocks, setBlocks] = useState<{ id: number; name: string }[]>([]);
  const [loadedPath, setLoadedPath] = useState('');
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState('');
  const { confirm: askConfirm } = useDialogs();
  const { dirty, show, clear } = state;

  const loadTable = async (block: number) => {
    if (!nif) return;
    setBusy(true);
    try {
      const raw = JSON.parse(await nif.Segments(nifPath, block)) as Partial<SegmentTable> & { error?: string };
      if (raw.error) throw new Error(raw.error);
      show(parseTable(raw, block));
      setLoadedPath(nifPath.trim());
    } catch (e) {
      clear();
      setMessage('Could not read segments: ' + errorText(e));
    } finally { setBusy(false); }
  };

  const loadBlocks = async () => {
    if (!nif || !nifPath.trim()) return;
    if (dirty && !await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'Reloading segments discards the unsaved table edits.',
    })) return;
    setBusy(true);
    setMessage('');
    try {
      const parsed = JSON.parse(await nif.Tree(nifPath)) as { blocks?: { id: number; type: string; name: string }[] };
      const found = (parsed.blocks ?? [])
        .filter(block => block.type === 'BSSubIndexTriShape')
        .map(block => ({ id: block.id, name: block.name }));
      setBlocks(found);
      if (found.length === 0) {
        clear();
        setMessage('This NIF has no BSSubIndexTriShape block.');
        return;
      }
      setLoadedPath(nifPath.trim());
      await loadTable(found[0].id);
    } catch (e) {
      setMessage('Could not read the NIF: ' + errorText(e));
    } finally { setBusy(false); }
  };

  const switchBlock = async (block: number) => {
    const discard = !dirty || await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'Switching blocks discards the unsaved edits in this table.',
    });
    if (!discard) return;
    await loadTable(block);
  };

  const save = async (saveAs: boolean, draft: SegmentTable, wire: ReturnType<typeof wireValue>) => {
    if (nif) await saveSegments(saveAs, draft, wire, { nif, nifPath, loadedPath, appendLog, setBusy, setMessage, loadTable });
  };

  return { blocks, busy, message, setMessage, loadBlocks, switchBlock, save };
}

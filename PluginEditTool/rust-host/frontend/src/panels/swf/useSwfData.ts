import { useCallback, useMemo, useRef, useState } from 'react';
import type { SwfHost } from '../../core/backend';
import type { AbcBlockRow } from './SwfAbcPage';
import {
  errorText, host, parse,
  type ActionTagRow, type ArchiveSwfRow, type Commit, type LabelRow, type SelectedLabel, type StateReply,
} from './swfModel';

type SetError = (error: string) => void;

export function useSwfPreview(setError: SetError) {
  const [rootFrames, setRootFrames] = useState(0);
  const [previewFrame, setPreviewFrame] = useState(0);
  const [frameSvg, setFrameSvg] = useState('');
  const frameRequest = useRef(0);
  const previewRevision = useRef<number | undefined>(undefined);

  const showFrame = useCallback(async (requested: number) => {
    const bridge = host();
    if (!bridge) return;
    const next = Math.min(Math.max(0, Math.trunc(requested)), Math.max(0, rootFrames - 1));
    const request = ++frameRequest.current;
    setPreviewFrame(next);
    setFrameSvg('');
    const reply = parse<{ svg?: string; error?: string }>(await bridge.FrameSvg(next));
    if (request !== frameRequest.current) return;
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setFrameSvg(reply.svg ?? '');
  }, [rootFrames, setError]);

  const redrawPreview = useCallback(async () => {
    if (rootFrames > 0) await showFrame(previewFrame);
  }, [rootFrames, previewFrame, showFrame]);

  const applyRevision = useCallback(async (revision: number | undefined) => {
    if (previewRevision.current === revision) return;
    previewRevision.current = revision;
    await redrawPreview();
  }, [redrawPreview]);

  const markDrawn = (revision: number | undefined) => { previewRevision.current = revision; };
  const reset = () => {
    frameRequest.current += 1;
    setFrameSvg('');
    setPreviewFrame(0);
  };

  return { rootFrames, setRootFrames, previewFrame, frameSvg, showFrame, applyRevision, markDrawn, reset };
}

export function useSwfLabels({ setError, commit, loadCharacters, timeline, frame }: {
  setError: SetError;
  commit: Commit;
  loadCharacters: () => Promise<void>;
  timeline: number;
  frame: number;
}) {
  const [labels, setLabels] = useState<LabelRow[]>([]);
  const [selectedLabel, setSelectedLabel] = useState<SelectedLabel | null>(null);
  const [labelOwner, setLabelOwner] = useState(0);
  const [labelName, setLabelName] = useState('');
  const labelRequest = useRef(0);

  const loadLabels = useCallback(async (nextTimeline: number) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++labelRequest.current;
    const owner = parse<{ characterId: number }>(await bridge.Timeline(nextTimeline));
    if (owner.error) { setError(owner.error); return; }
    const reply = parse<{ labels: LabelRow[] }>(await bridge.FrameLabels(owner.characterId));
    if (request !== labelRequest.current) return;
    const rows = reply.labels ?? [];
    setLabelOwner(owner.characterId);
    setLabels(rows);
    setSelectedLabel(current => {
      if (!current || current.timeline !== nextTimeline) return null;
      const row = rows.find(item => item.labelIndex === current.labelIndex);
      return row ? { ...row, timeline: nextTimeline } : null;
    });
    if (reply.error) setError(reply.error);
  }, [setError]);

  const change = async (send: (bridge: SwfHost) => Promise<string>, deselect: boolean) => {
    const bridge = host();
    if (!bridge) return;
    if (!await commit(parse<StateReply>(await send(bridge)))) return;
    if (deselect) setSelectedLabel(null);
    await loadCharacters();
    await loadLabels(timeline);
  };

  const renameLabel = async () => {
    if (selectedLabel) await change(bridge => bridge.RenameLabel(labelOwner, selectedLabel.labelIndex, labelName), false);
  };
  const addLabel = async () => {
    if (labelName.trim()) await change(bridge => bridge.AddLabel(frame, labelName.trim(), labelOwner), true);
  };
  const removeLabel = async () => {
    if (selectedLabel) await change(bridge => bridge.RemoveLabel(labelOwner, selectedLabel.labelIndex), true);
  };

  return {
    labels, selectedLabel, setSelectedLabel, labelOwner, labelName, setLabelName,
    loadLabels, renameLabel, addLabel, removeLabel,
  };
}

export function useSwfAbc() {
  const [abcBlocks, setAbcBlocks] = useState<AbcBlockRow[]>([]);
  const [abcError, setAbcError] = useState('');

  const loadAbc = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ blocks: AbcBlockRow[] }>(await bridge.AbcBlocks());
    setAbcError(reply.error ?? '');
    setAbcBlocks(reply.blocks ?? []);
  }, []);

  const reset = () => { setAbcBlocks([]); setAbcError(''); };

  return { abcBlocks, abcError, loadAbc, reset };
}

export function useSwfReport() {
  const [inspectText, setInspectText] = useState('');
  const [inspectError, setInspectError] = useState('');
  const [actionTags, setActionTags] = useState<ActionTagRow[]>([]);
  const [avm1, setAvm1] = useState<{ tagIndex: number; text: string } | null>(null);
  const [avm1Error, setAvm1Error] = useState('');
  const avm1Request = useRef(0);

  const load = async (bridge: SwfHost) => {
    const inspect = parse<{ text?: string }>(await bridge.InspectText());
    setInspectText(inspect.text ?? '');
    setInspectError(inspect.error ?? '');
    const actionReply = parse<{ tags?: ActionTagRow[] }>(await bridge.ActionTags());
    setActionTags(actionReply.tags ?? []);
    if (actionReply.error) setInspectError([inspect.error, actionReply.error].filter(Boolean).join('; '));
  };

  const pickActionTag = async (item: ActionTagRow) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++avm1Request.current;
    setAvm1({ tagIndex: item.tagIndex, text: '' });
    setAvm1Error('');
    try {
      const reply = parse<{ text?: string }>(await bridge.Avm1Disassemble(item.tagIndex));
      if (request !== avm1Request.current) return;
      if (reply.error) { setAvm1Error(reply.error); return; }
      setAvm1({ tagIndex: item.tagIndex, text: reply.text ?? '' });
    } catch (caught) {
      if (request === avm1Request.current) setAvm1Error(errorText(caught));
    }
  };

  const reset = () => {
    avm1Request.current += 1;
    setAvm1(null);
    setAvm1Error('');
    setActionTags([]);
    setInspectText('');
    setInspectError('');
  };

  return { inspectText, inspectError, actionTags, avm1, avm1Error, load, pickActionTag, reset };
}

export function useSwfArchives(setError: SetError) {
  const [archiveSwfs, setArchiveSwfs] = useState<ArchiveSwfRow[]>([]);
  const [archiveFilter, setArchiveFilter] = useState('');

  const browseArchives = async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ entries?: ArchiveSwfRow[] }>(await bridge.ArchiveSwfs());
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setArchiveSwfs(reply.entries ?? []);
  };

  const visibleArchives = useMemo(() => {
    const needle = archiveFilter.trim().toLowerCase();
    return needle ? archiveSwfs.filter(item => item.path.toLowerCase().includes(needle)) : archiveSwfs;
  }, [archiveSwfs, archiveFilter]);

  const clear = () => { setArchiveSwfs([]); setArchiveFilter(''); };

  return { archiveSwfs, archiveFilter, setArchiveFilter, visibleArchives, browseArchives, clear };
}

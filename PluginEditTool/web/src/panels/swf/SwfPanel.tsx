import { useCallback, useEffect, useId, useMemo, useRef, useState, type FormEvent } from 'react';
import {
  AlertTriangle, Archive, Box, Database, ChevronLeft, ChevronRight, FileUp, Film, Image, RotateCcw, RotateCw,
  Save as SaveIcon, Square, Type, X as CloseIcon,
} from 'lucide-react';
import type { SwfHost } from '../../core/backend';
import { getSwf } from '../../core/backend';
import DataFileBrowser from '../../dataFiles/DataFileBrowser';
import { dataFilesAvailable, type DataFileRow } from '../../dataFiles/dataFilesClient';
import SwfAbcPage, { type AbcBlockRow, type AbcReply } from './SwfAbcPage';
import { useDialogs } from '../../core/useDialogs';
import { useIsPaneActive } from '../../Shell/workbenchContext';
import './SwfPanel.css';

type CharacterRow = { id: number; kind: string; tagIndex: number; name: string; imported: string };
type LabelRow = { name: string; labelIndex: number; frame: number };
type InstanceRow = {
  depth: number; character: number; name: string; x: number; y: number;
  scaleX: number; scaleY: number; rotation: number; instanceId: number;
  boundsX: number; boundsY: number; boundsWidth: number; boundsHeight: number;
  hasBounds: boolean; clipDepth: number;
};
type StateReply = { changed?: boolean; revision: number; undo: number; redo: number; dirty: boolean; archived?: boolean; error?: string };
type ErrorReply = { error?: string };
type ArchiveSwfRow = { path: string; archive: string; size: number };

type PlacementRow = { tagIndex: number; depth: number; character: number | null; insideSprite: boolean };
type ActionTagRow = { tagIndex: number; code: number; insideSprite: boolean };

function host(): SwfHost | null {
  return getSwf() ?? null;
}

function parse<T>(reply: string): T & ErrorReply {
  return JSON.parse(reply) as T & ErrorReply;
}

const TWIPS = 20;
const FIXED = 65536;
type MatrixKey = 'x' | 'y' | 'scaleX' | 'scaleY' | 'rotate0' | 'rotate1';
type BoundsKey = 'x0' | 'x1' | 'y0' | 'y1';
const MATRIX_UNITS: Record<MatrixKey, number> = { x: TWIPS, y: TWIPS, scaleX: FIXED, scaleY: FIXED, rotate0: FIXED, rotate1: FIXED };

function showUnits(raw: number, unit: number): string {
  return String(Math.round((raw / unit) * 10000) / 10000);
}

function rawFromDraft(draft: string, raw: number, unit: number): number {
  return draft === showUnits(raw, unit) ? raw : Math.round(Number(draft) * unit);
}

function drafts<K extends string>(raw: Record<K, number>, units: Record<K, number>): Record<K, string> {
  const out = {} as Record<K, string>;
  for (const key of Object.keys(units) as K[]) out[key] = showUnits(raw[key], units[key]);
  return out;
}

function stageSize(svg: string): { width: number; height: number } | null {
  const box = /viewBox="\s*[-\d.]+[\s,]+[-\d.]+[\s,]+([\d.]+)[\s,]+([\d.]+)\s*"/.exec(svg);
  if (!box) return null;
  const width = Number(box[1]);
  const height = Number(box[2]);
  return width > 0 && height > 0 ? { width, height } : null;
}

function kindIcon(kind: string) {
  if (kind === 'EditText') return <Type size={13} />;
  if (kind === 'Sprite') return <Film size={13} />;
  if (kind === 'Bitmap') return <Image size={13} />;
  if (kind === 'Shape') return <Square size={13} />;
  return <Box size={13} />;
}

function UnitField({ label, unit, value, onChange }: { label: string; unit?: string; value: string; onChange: (next: string) => void }) {
  const id = useId();
  return (
    <div className="swf-field">
      <label htmlFor={id}>{label}</label>
      <input id={id} inputMode="decimal" value={value} onChange={event => onChange(event.target.value)} />
      {unit && <span className="swf-unit" aria-hidden="true">{unit}</span>}
    </div>
  );
}

export default function SwfPanel({ onClose }: { onClose: () => void }) {
  const { confirm: askConfirm } = useDialogs();
  const [path, setPath] = useState('');
  const [archiveSwfs, setArchiveSwfs] = useState<ArchiveSwfRow[]>([]);
  const [characters, setCharacters] = useState<CharacterRow[]>([]);
  const [labels, setLabels] = useState<LabelRow[]>([]);
  const [instances, setInstances] = useState<InstanceRow[]>([]);
  const [timeline, setTimeline] = useState(0);
  const [frame, setFrame] = useState(0);
  const [selectedLabel, setSelectedLabel] = useState<(LabelRow & { timeline: number }) | null>(null);
  const [labelOwner, setLabelOwner] = useState(0);
  const [labelName, setLabelName] = useState('');
  const [state, setState] = useState<StateReply>({ revision: 0, undo: 0, redo: 0, dirty: false });
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const [editTag, setEditTag] = useState<number | null>(null);
  const [placements, setPlacements] = useState<PlacementRow[]>([]);
  const [placementTag, setPlacementTag] = useState<number | null>(null);
  const placementRequest = useRef(0);
  const [placementDepth, setPlacementDepth] = useState(0);
  const [matrix, setMatrix] = useState<Record<MatrixKey, number>>({ x: 0, y: 0, scaleX: 0, scaleY: 0, rotate0: 0, rotate1: 0 });
  const [matrixDraft, setMatrixDraft] = useState<Record<MatrixKey, string>>(() => drafts(matrix, MATRIX_UNITS));
  const [editText, setEditText] = useState({ text: '', color: '', x0: 0, x1: 0, y0: 0, y1: 0 });
  const [boundsDraft, setBoundsDraft] = useState<Record<BoundsKey, string>>({ x0: '0', x1: '0', y0: '0', y1: '0' });
  const [docName, setDocName] = useState('');
  const [pickedCharacter, setPickedCharacter] = useState<number | null>(null);
  const [pickedInstance, setPickedInstance] = useState<number | null>(null);
  const [characterFilter, setCharacterFilter] = useState('');
  const [archiveFilter, setArchiveFilter] = useState('');
  const [dataListOpen, setDataListOpen] = useState(false);
  const [abcBlocks, setAbcBlocks] = useState<AbcBlockRow[]>([]);
  const [abcError, setAbcError] = useState('');
  const [documentId, setDocumentId] = useState(0);
  const documentSeq = useRef(0);
  const [page, setPage] = useState<'movie' | 'abc' | 'report'>('movie');
  const labelRequest = useRef(0);
  const [shapeSvg, setShapeSvg] = useState('');
  const shapeRequest = useRef(0);
  const [bitmapSrc, setBitmapSrc] = useState('');
  const [rootFrames, setRootFrames] = useState(0);
  const [previewFrame, setPreviewFrame] = useState(0);
  const [frameSvg, setFrameSvg] = useState('');
  const frameRequest = useRef(0);
  const previewRevision = useRef<number | undefined>(undefined);
  const [inspectText, setInspectText] = useState('');
  const [inspectError, setInspectError] = useState('');
  const [actionTags, setActionTags] = useState<ActionTagRow[]>([]);
  const [avm1, setAvm1] = useState<{ tagIndex: number; text: string } | null>(null);
  const [avm1Error, setAvm1Error] = useState('');
  const avm1Request = useRef(0);

  const loadCharacters = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const chars = parse<{ characters: CharacterRow[] }>(await bridge.Characters());
    setCharacters(chars.characters ?? []);
  }, []);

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
  }, []);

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
  }, [rootFrames]);

  const redrawPreview = useCallback(async () => {
    if (rootFrames > 0) await showFrame(previewFrame);
  }, [rootFrames, previewFrame, showFrame]);

  const applyRevision = useCallback(async (revision: number | undefined) => {
    if (previewRevision.current === revision) return;
    previewRevision.current = revision;
    await redrawPreview();
  }, [redrawPreview]);

  const loadAbc = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ blocks: AbcBlockRow[] }>(await bridge.AbcBlocks());
    setAbcError(reply.error ?? '');
    setAbcBlocks(reply.blocks ?? []);
  }, []);

  const refresh = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const nextState = parse<StateReply>(await bridge.State());
    setState(nextState);
    await applyRevision(nextState.revision);
    setSelectedLabel(null);
    await loadCharacters();
    await loadLabels(timeline);
    await loadAbc();
  }, [timeline, loadCharacters, loadLabels, applyRevision, loadAbc]);

  const openWith = useCallback(async (request: (bridge: SwfHost) => Promise<string>, name: string) => {
    const bridge = host();
    if (!bridge) return;
    if (state.dirty && !await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'Opening another SWF replaces the open movie and discards its unsaved changes.',
    })) return;
    setBusy(true);
    setError('');
    setArchiveSwfs([]);
    setArchiveFilter('');
    setAbcBlocks([]);
    setAbcError('');
    setDocumentId(0);
    shapeRequest.current += 1;
    placementRequest.current += 1;
    setEditTag(null);
    setPlacementTag(null);
    setCharacters([]);
    setPlacements([]);
    setShapeSvg('');
    setBitmapSrc('');
    frameRequest.current += 1;
    setFrameSvg('');
    setPreviewFrame(0);
    avm1Request.current += 1;
    setAvm1(null);
    setAvm1Error('');
    setActionTags([]);
    setInspectText('');
    setInspectError('');
    setPickedCharacter(null);
    setPickedInstance(null);
    try {
      const opened = parse<StateReply>(await request(bridge));
      if (opened.error) { setError(opened.error); return; }
      setState(opened);
      setDocName(name);
      setDocumentId(++documentSeq.current);
      previewRevision.current = opened.revision;
      setSelectedLabel(null);
      await loadCharacters();
      await loadLabels(timeline);
      const root = parse<{ frameCount?: number }>(await bridge.Timeline(0));
      if (root.error) setError(root.error);
      const rootCount = root.frameCount ?? 0;
      setRootFrames(rootCount);
      const rows = parse<{ rows: InstanceRow[] }>(await bridge.Frame(timeline, frame));
      setInstances(rows.rows ?? []);
      const placementReply = parse<{ placements: PlacementRow[] }>(await bridge.Placements());
      setPlacements(placementReply.placements ?? []);
      await loadAbc();
      const inspect = parse<{ text?: string }>(await bridge.InspectText());
      setInspectText(inspect.text ?? '');
      setInspectError(inspect.error ?? '');
      const actionReply = parse<{ tags?: ActionTagRow[] }>(await bridge.ActionTags());
      setActionTags(actionReply.tags ?? []);
      if (actionReply.error) setInspectError(actionReply.error);
      if (rootCount > 0) await showFrame(0);
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    } finally {
      setBusy(false);
    }
  }, [timeline, frame, state.dirty, askConfirm, loadCharacters, loadLabels, showFrame, loadAbc]);

  const open = useCallback(async (target: string) => {
    if (!target.trim()) return;
    await openWith(bridge => bridge.Open(target.trim()), target.trim());
  }, [openWith]);

  const openArchived = useCallback(async (name: string) => {
    await openWith(bridge => bridge.OpenArchived(name), name);
  }, [openWith]);

  const openDataFile = useCallback(async (row: DataFileRow) => {
    setDataListOpen(false);
    await openWith(bridge => bridge.OpenAsset(row.path), row.path);
  }, [openWith]);

  const browse = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    try {
      const picked = await bridge.BrowseForFile('Open a SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*');
      if (!picked) return;
      setPath(picked);
      await open(picked);
    } catch (caught) {
      setError(caught instanceof Error ? caught.message : String(caught));
    }
  }, [open]);

  const browseArchives = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ entries?: ArchiveSwfRow[] }>(await bridge.ArchiveSwfs());
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setArchiveSwfs(reply.entries ?? []);
  }, []);

  const saveAs = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const reply = parse<{ saved?: string }>(await bridge.SaveAs('Save the SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*'));
    if (reply.error) { setError(reply.error); return; }
    if (!reply.saved) return;
    setError('');
    await refresh();
  }, [refresh]);

  const abcApplied = useCallback(async (reply: AbcReply) => {
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    await loadAbc();
  }, [applyRevision, loadAbc]);

  const pickFrame = useCallback(async (nextTimeline: number, nextFrame: number) => {
    const bridge = host();
    if (!bridge) return;
    setTimeline(nextTimeline);
    setFrame(nextFrame);
    if (nextTimeline !== timeline) await loadLabels(nextTimeline);
    const rows = parse<{ rows: InstanceRow[] }>(await bridge.Frame(nextTimeline, nextFrame));
    if (rows.error) { setError(rows.error); return; }
    setInstances(rows.rows ?? []);
  }, [timeline, loadLabels]);

  const renameLabel = useCallback(async () => {
    const bridge = host();
    if (!bridge || !selectedLabel) return;
    const reply = parse<StateReply>(await bridge.RenameLabel(labelOwner, selectedLabel.labelIndex, labelName));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    await loadCharacters();
    await loadLabels(timeline);
  }, [timeline, labelOwner, selectedLabel, labelName, loadCharacters, loadLabels, applyRevision]);

  const pickCharacter = useCallback(async (character: CharacterRow) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++shapeRequest.current;
    setPickedCharacter(character.id);
    setEditTag(null);
    setShapeSvg('');
    setBitmapSrc('');
    if (character.kind === 'Shape') {
      const shape = parse<{ svg?: string; error?: string }>(await bridge.ShapeSvg(character.id));
      if (request !== shapeRequest.current) return;
      if (shape.error) { setError(shape.error); return; }
      setError('');
      setShapeSvg(shape.svg ?? '');
      return;
    }
    if (character.kind === 'Bitmap') {
      const bitmap = parse<{ png?: string; error?: string; status?: string }>(await bridge.BitmapPng(character.tagIndex));
      if (request !== shapeRequest.current) return;
      if (bitmap.status === 'NotFound') {
        const jpeg = parse<{ jpeg?: string; error?: string }>(await bridge.BitmapJpeg(character.tagIndex));
        if (request !== shapeRequest.current) return;
        if (jpeg.error) { setError(jpeg.error); return; }
        setError('');
        setBitmapSrc(`data:image/jpeg;base64,${jpeg.jpeg ?? ''}`);
        return;
      }
      if (bitmap.error) { setError(bitmap.error); return; }
      setError('');
      setBitmapSrc(`data:image/png;base64,${bitmap.png ?? ''}`);
      return;
    }
    if (character.kind !== 'EditText') return;
    const reply = parse<{ id: number; text: string; color: string; x0: number; x1: number; y0: number; y1: number; error?: string }>(
      await bridge.ReadEditText(character.tagIndex));
    if (request !== shapeRequest.current) return;
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setEditTag(character.tagIndex);
    setEditText({ text: reply.text, color: reply.color, x0: reply.x0, x1: reply.x1, y0: reply.y0, y1: reply.y1 });
    setBoundsDraft(drafts({ x0: reply.x0, x1: reply.x1, y0: reply.y0, y1: reply.y1 }, { x0: TWIPS, x1: TWIPS, y0: TWIPS, y1: TWIPS }));
  }, []);

  const applyEditText = useCallback(async () => {
    const bridge = host();
    if (!bridge || editTag === null) return;
    const bounds = (key: BoundsKey) => rawFromDraft(boundsDraft[key], editText[key], TWIPS);
    const values = [bounds('x0'), bounds('x1'), bounds('y0'), bounds('y1')];
    if (values.some(value => !Number.isFinite(value))) { setError('The text field edges must be numbers.'); return; }
    const reply = parse<StateReply>(await bridge.EditEditText(editTag, editText.text, editText.color, ...values as [number, number, number, number]));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
  }, [editTag, editText, boundsDraft, applyRevision]);
  const addLabel = useCallback(async () => {
    const bridge = host();
    if (!bridge || !labelName.trim()) return;
    const reply = parse<StateReply>(await bridge.AddLabel(frame, labelName.trim(), labelOwner));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    setSelectedLabel(null);
    await loadCharacters();
    await loadLabels(timeline);
  }, [frame, labelName, labelOwner, timeline, loadCharacters, loadLabels, applyRevision]);
  const pickPlacement = useCallback(async (item: PlacementRow) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++placementRequest.current;
    setPlacementTag(null);
    const reply = parse<{ x: number; y: number; scaleX: number; scaleY: number; rotate0: number; rotate1: number; error?: string }>(
      await bridge.PlacementMatrix(item.tagIndex));
    if (request !== placementRequest.current) return;
    if (reply.error) { setError(reply.error); return; }
    setPlacementTag(item.tagIndex);
    setPlacementDepth(item.depth);
    const raw = { x: reply.x, y: reply.y, scaleX: reply.scaleX, scaleY: reply.scaleY, rotate0: reply.rotate0, rotate1: reply.rotate1 };
    setMatrix(raw);
    setMatrixDraft(drafts(raw, MATRIX_UNITS));
  }, []);

  const applyTransform = useCallback(async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    const value = (key: MatrixKey) => rawFromDraft(matrixDraft[key], matrix[key], MATRIX_UNITS[key]);
    const values = [value('x'), value('y'), value('scaleX'), value('scaleY'), value('rotate0'), value('rotate1')];
    if (values.some(item => !Number.isFinite(item))) { setError('Position, scale and rotate/skew must be numbers.'); return; }
    const reply = parse<StateReply>(await bridge.SetTransform(placementTag, ...values as [number, number, number, number, number, number]));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
  }, [placementTag, matrix, matrixDraft, applyRevision]);
  const insertKeyframe = useCallback(async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    const reply = parse<StateReply>(await bridge.InsertKeyframe(placementTag, frame));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
  }, [placementTag, frame, applyRevision]);
  const pickInstance = useCallback((row: InstanceRow) => {
    setPickedInstance(row.instanceId);
    const match = placements.find(item => item.depth === row.depth &&
      (item.character === row.character || row.character === 0));
    if (match) void pickPlacement(match);
  }, [placements, pickPlacement]);
  const applyDepth = useCallback(async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    const reply = parse<StateReply>(await bridge.SetDepth(placementTag, placementDepth));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    const placementReply = parse<{ placements: PlacementRow[] }>(await bridge.Placements());
    setPlacements(placementReply.placements ?? []);
  }, [placementTag, placementDepth, applyRevision]);
  const removeLabel = useCallback(async () => {
    const bridge = host();
    if (!bridge || !selectedLabel) return;
    const reply = parse<StateReply>(await bridge.RemoveLabel(labelOwner, selectedLabel.labelIndex));
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setState(reply);
    await applyRevision(reply.revision);
    setSelectedLabel(null);
    await loadCharacters();
    await loadLabels(timeline);
  }, [timeline, labelOwner, selectedLabel, loadCharacters, loadLabels, applyRevision]);
  const pickActionTag = useCallback(async (item: ActionTagRow) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++avm1Request.current;
    setAvm1({ tagIndex: item.tagIndex, text: '' });
    setAvm1Error('');
    const reply = parse<{ text?: string }>(await bridge.Avm1Disassemble(item.tagIndex));
    if (request !== avm1Request.current) return;
    if (reply.error) { setAvm1Error(reply.error); return; }
    setAvm1({ tagIndex: item.tagIndex, text: reply.text ?? '' });
  }, []);
  const command = useCallback(async (action: 'undo' | 'redo' | 'save') => {
    const bridge = host();
    if (!bridge) return;
    const reply = action === 'undo' ? await bridge.Undo() : action === 'redo' ? await bridge.Redo() : await bridge.Save();
    const parsed = parse<StateReply & { saved?: string }>(reply);
    if (parsed.error) { setError(parsed.error); return; }
    setError('');
    await refresh();
  }, [refresh]);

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


  const requestClose = async () => {
    if (state.dirty && !await askConfirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: 'The open SWF has unsaved changes. Closing the panel discards them.',
    })) return;
    onClose();
  };

  const submitPath = (event: FormEvent) => {
    event.preventDefault();
    if (!busy) void open(path);
  };

  const visibleCharacters = useMemo(() => {
    const needle = characterFilter.trim().toLowerCase();
    if (!needle) return characters;
    return characters.filter(item =>
      `${item.kind} #${item.id} ${item.name} ${item.imported}`.toLowerCase().includes(needle));
  }, [characters, characterFilter]);
  const visibleArchives = useMemo(() => {
    const needle = archiveFilter.trim().toLowerCase();
    return needle ? archiveSwfs.filter(item => item.path.toLowerCase().includes(needle)) : archiveSwfs;
  }, [archiveSwfs, archiveFilter]);

  const size = stageSize(frameSvg);
  const boxesMatchPreview = timeline === 0 && frame === previewFrame;
  const selectedPlacement = placements.find(item => item.tagIndex === placementTag);
  const depthMatches = selectedPlacement
    ? instances.filter(row => row.depth === selectedPlacement.depth && row.character === selectedPlacement.character)
    : [];
  const highlighted = placementTag === null ? null : pickedInstance ?? (depthMatches.length === 1 ? depthMatches[0].instanceId : null);
  const fileName = docName.split(/[\\/]/).pop() ?? docName;
  const opened = documentId > 0;

  const boxes = instances.filter(row => row.hasBounds).map(row => (
    <button
      type="button"
      key={`box-${row.instanceId}`}
      className={`swf-box${row.instanceId === highlighted ? ' is-selected' : ''}`}
      data-testid={`swf-box-${row.instanceId}`}
      title={`${row.name || 'unnamed'} at depth ${row.depth}`}
      onClick={() => pickInstance(row)}
      style={size ? {
        left: `${(row.boundsX / size.width) * 100}%`, top: `${(row.boundsY / size.height) * 100}%`,
        width: `${(Math.max(2, row.boundsWidth) / size.width) * 100}%`, height: `${(Math.max(2, row.boundsHeight) / size.height) * 100}%`,
      } : {
        left: `${row.boundsX}px`, top: `${row.boundsY}px`,
        width: `${Math.max(2, row.boundsWidth)}px`, height: `${Math.max(2, row.boundsHeight)}px`,
      }}
    >
      <span>{row.depth}</span>
    </button>
  ));
  const frameImage = frameSvg
    ? <img className="swf-frame-image" alt="Frame preview" src={`data:image/svg+xml;utf8,${encodeURIComponent(frameSvg)}`} />
    : null;

  return (
    <div className="swf-panel">
      <header className="swf-head">
        <div className="swf-title">
          <strong>Interface (SWF)</strong>
          <span className={`swf-docname${opened ? '' : ' is-empty'}`} title={docName}>{opened ? fileName : 'No movie open'}</span>
          {state.dirty && <span className="swf-dirty">Unsaved changes</span>}
        </div>
        <div className="swf-open">
          <button type="button" className="button button-primary" onClick={() => void browse()}><FileUp size={14} /> Open file…</button>
          <button type="button" className="button" onClick={() => void browseArchives()}><Archive size={14} /> From game archives…</button>
          {dataFilesAvailable() && (
            <button type="button" className="button" aria-expanded={dataListOpen} onClick={() => setDataListOpen(value => !value)}
              title="List every SWF in the loaded Data folder or MO2 profile, loose and packed"><Database size={14} /> From Data…</button>
          )}
          <form className="swf-pathform" onSubmit={submitPath}>
            <input
              aria-label="SWF path"
              value={path}
              onChange={event => setPath(event.target.value)}
              placeholder="Full path to a .swf in your Data, MO2 or output folder"
            />
            <button type="submit" className="button" disabled={busy || !path.trim()}>Open</button>
          </form>
        </div>
        <div className="swf-history">
          <button type="button" className="button" onClick={() => void command('undo')} disabled={state.undo === 0} title="Undo"><RotateCcw size={14} /> Undo</button>
          <button type="button" className="button" onClick={() => void command('redo')} disabled={state.redo === 0} title="Redo"><RotateCw size={14} /> Redo</button>
          <button
            type="button"
            className="button"
            disabled={!opened}
            onClick={() => void (state.archived ? saveAs() : command('save'))}
            title={state.archived ? 'Save As' : 'Save'}
          >
            <SaveIcon size={14} /> {state.archived ? 'Save as…' : 'Save'}
          </button>
          <button type="button" className="button swf-close" onClick={() => void requestClose()} title="Close the SWF editor"><CloseIcon size={14} /> Close</button>
        </div>
      </header>
      {dataListOpen && (
        <div className="swf-archives">
          <DataFileBrowser extensions={['.swf']} kind="SWF" onPick={openDataFile} onClose={() => setDataListOpen(false)} disabled={busy} />
        </div>
      )}
      {archiveSwfs.length > 0 && (
        <section className="swf-archives" aria-label="Game archive picker">
          <div className="swf-archives-head">
            <strong>Pick a movie from the game archives</strong>
            <span className="swf-muted">{visibleArchives.length} of {archiveSwfs.length} movies</span>
            <button type="button" className="button" onClick={() => { setArchiveSwfs([]); setArchiveFilter(''); }}>Cancel</button>
          </div>
          <input
            aria-label="Filter archive movies"
            placeholder="Filter by name, for example pipboy or hud"
            value={archiveFilter}
            onChange={event => setArchiveFilter(event.target.value)}
          />
          <select aria-label="Game archive SWFs" size={10} value="" onChange={event => void openArchived(event.target.value)}>
            {visibleArchives.map(item => <option key={item.path} value={item.path}>{item.path} ({item.archive})</option>)}
          </select>
        </section>
      )}
      {error && <div className="swf-error swf-banner"><AlertTriangle size={14} /> {error}</div>}
      {!opened && (
        <div className="swf-empty">
          <div className="swf-empty-card">
            <h2>Open a Scaleform movie</h2>
            <p>Fallout 4 builds its menus and HUD from SWF files. Open one to see its stage, move the objects placed on it, edit text fields and frame labels, and read or patch its ActionScript.</p>
            <ul>
              <li>Use the Open file button to pick a .swf anywhere on disk.</li>
              <li>Use the game archives button to list the menus packed in the game's BA2 files. Those save through Save as.</li>
              <li>Or paste a full path into the box and press Enter. A typed path must sit inside your Data, MO2 or output folder.</li>
            </ul>
          </div>
        </div>
      )}
      {opened && (
        <div className="swf-tabs" role="tablist">
          <button type="button" role="tab" aria-selected={page === 'movie'} onClick={() => setPage('movie')}>Stage</button>
          <button type="button" role="tab" aria-selected={page === 'abc'} onClick={() => setPage('abc')}>ActionScript 3</button>
          <button type="button" role="tab" aria-selected={page === 'report'} onClick={() => setPage('report')}>Report</button>
        </div>
      )}
      <div className="swf-body" hidden={!opened || page !== 'movie'}>
        <aside className="swf-library" aria-label="Library">
          <section className="swf-section">
            <header><h4>Characters</h4><span className="swf-count">{characters.length}</span></header>
            {characters.length > 8 && (
              <input className="swf-filter" aria-label="Filter characters" placeholder="Filter by kind, id or name"
                value={characterFilter} onChange={event => setCharacterFilter(event.target.value)} />
            )}
            <ul className="swf-list">
              {visibleCharacters.map(character => (
                <li key={character.id}>
                  <button type="button" className="swf-item" aria-pressed={pickedCharacter === character.id} onClick={() => void pickCharacter(character)}>
                    {kindIcon(character.kind)}
                    <span>{character.kind} #{character.id}</span>
                    {(character.name || character.imported) && <span className="swf-item-note">{character.name || character.imported}</span>}
                  </button>
                </li>
              ))}
            </ul>
          </section>
          <section className="swf-section">
            <header><h4>Frame labels</h4><span className="swf-count">{labels.length}</span></header>
            {labels.length === 0 && <p className="swf-hint">No labels on this timeline yet.</p>}
            <ul className="swf-list">
              {labels.map(label => (
                <li key={label.labelIndex}>
                  <button type="button" className="swf-item" aria-pressed={selectedLabel?.labelIndex === label.labelIndex}
                    onClick={() => { setSelectedLabel({ ...label, timeline }); setLabelName(label.name); }}>
                    <span>{labelOwner === 0 ? 'root' : `sprite ${labelOwner}`} · {label.name}</span>
                    <span className="swf-item-note">frame {label.frame}</span>
                  </button>
                </li>
              ))}
            </ul>
            <div className="swf-label-edit">
              <input aria-label="Label name" placeholder="Label name" value={labelName} onChange={event => setLabelName(event.target.value)} />
              <div className="swf-row">
                <button type="button" className="button" onClick={() => void renameLabel()} disabled={!selectedLabel}>Rename</button>
                <button type="button" className="button" onClick={() => void removeLabel()} disabled={!selectedLabel}>Remove</button>
                <button type="button" className="button" onClick={() => void addLabel()} disabled={!labelName.trim()}>Add at frame {frame}</button>
              </div>
            </div>
          </section>
          <section className="swf-section">
            <header><h4>Placements</h4><span className="swf-count">{placements.length}</span></header>
            <ul className="swf-list">
              {placements.map(item => (
                <li key={item.tagIndex}>
                  <button type="button" className="swf-item" aria-pressed={placementTag === item.tagIndex} onClick={() => { setPickedInstance(null); void pickPlacement(item); }}>
                    <span>{item.insideSprite ? `sprite @${item.tagIndex}` : `depth ${item.depth}`} · {item.character ?? 0}</span>
                    <span className="swf-item-note">{item.insideSprite ? 'inside a sprite' : 'main timeline'}</span>
                  </button>
                </li>
              ))}
            </ul>
          </section>
        </aside>
        <main className="swf-centre">
          <div className="swf-bar">
            <strong>Stage</strong>
            {size && <span className="swf-muted">{size.width} × {size.height} px</span>}
            <div className="swf-stepper">
              <button type="button" className="button" onClick={() => void showFrame(previewFrame - 1)} disabled={previewFrame <= 0}><ChevronLeft size={14} /> Previous</button>
              <span className="swf-muted">Frame</span>
              <input
                type="number"
                min={0}
                max={Math.max(0, rootFrames - 1)}
                aria-label="Preview frame"
                value={previewFrame}
                onChange={event => {
                  const next = Number(event.target.value);
                  if (event.target.value !== '' && Number.isFinite(next)) void showFrame(next);
                }}
              />
              <span className="swf-muted">of {rootFrames}, counted from 0</span>
              <button type="button" className="button" onClick={() => void showFrame(previewFrame + 1)} disabled={previewFrame >= rootFrames - 1}>Next <ChevronRight size={14} /></button>
            </div>
          </div>
          <div className="swf-stage" aria-label="bounds">
            <div className={size ? 'swf-canvas' : undefined}>
              {frameImage}
              {boxesMatchPreview && boxes}
            </div>
          </div>
          {!boxesMatchPreview && <p className="swf-hint">Object outlines show when the list below is on timeline 0 at the frame shown on the stage.</p>}
          <div className="swf-bar">
            <strong>Objects on</strong>
            <label>Timeline <input type="number" min={0} value={timeline} onChange={event => void pickFrame(Number(event.target.value), 0)} /></label>
            <label>Frame <input type="number" min={0} value={frame} onChange={event => void pickFrame(timeline, Number(event.target.value))} /></label>
            <span className="swf-muted">Timeline 0 is the main movie. Higher numbers step through the sprites.</span>
          </div>
          <div className="swf-table-wrap">
            <table className="swf-table">
              <thead><tr><th>Depth</th><th>Character</th><th>Name</th><th>X</th><th>Y</th><th>Scale</th><th>Rotate</th></tr></thead>
              <tbody>
                {instances.map(row => (
                  <tr key={row.instanceId} data-testid={`swf-row-${row.instanceId}`} onClick={() => pickInstance(row)}
                    className={row.instanceId === highlighted ? 'is-selected' : undefined}>
                    <td>{row.depth}</td><td>{row.character}</td><td>{row.name}</td>
                    <td>{row.x.toFixed(1)}</td><td>{row.y.toFixed(1)}</td>
                    <td>{row.scaleX.toFixed(2)}×{row.scaleY.toFixed(2)}</td><td>{row.rotation.toFixed(3)}</td>
                  </tr>
                ))}
              </tbody>
            </table>
            {instances.length === 0 && <p className="swf-hint">Nothing is placed on this frame.</p>}
          </div>
        </main>
        <aside className="swf-inspector" aria-label="Properties">
          <h4>Properties</h4>
          {editTag === null && placementTag === null && (
            <p className="swf-hint">Pick a text field in the library, or click an object on the stage or in the list, to edit it here.</p>
          )}
          {editTag !== null && (
            <section className="swf-card">
              <header><Type size={14} /><h5>Text field</h5><span className="swf-muted">tag {editTag}</span></header>
              <div className="swf-field swf-field-wide">
                <label htmlFor="swf-edit-text">Text</label>
                <textarea id="swf-edit-text" rows={3} value={editText.text} onChange={event => setEditText({ ...editText, text: event.target.value })} />
              </div>
              <UnitField label="Colour" value={editText.color} onChange={color => setEditText({ ...editText, color })} />
              <div className="swf-grid">
                <UnitField label="Left" unit="px" value={boundsDraft.x0} onChange={x0 => setBoundsDraft({ ...boundsDraft, x0 })} />
                <UnitField label="Right" unit="px" value={boundsDraft.x1} onChange={x1 => setBoundsDraft({ ...boundsDraft, x1 })} />
                <UnitField label="Top" unit="px" value={boundsDraft.y0} onChange={y0 => setBoundsDraft({ ...boundsDraft, y0 })} />
                <UnitField label="Bottom" unit="px" value={boundsDraft.y1} onChange={y1 => setBoundsDraft({ ...boundsDraft, y1 })} />
              </div>
              <div className="swf-row"><button type="button" className="button button-primary" onClick={() => void applyEditText()}>Apply</button></div>
            </section>
          )}
          {placementTag !== null && (
            <section className="swf-card">
              <header><Box size={14} /><h5>Placed object</h5><span className="swf-muted">tag {placementTag}</span></header>
              <div className="swf-row">
                <div className="swf-field">
                  <label htmlFor="swf-depth">Depth</label>
                  <input id="swf-depth" type="number" min={0} value={placementDepth} onChange={event => setPlacementDepth(Number(event.target.value))} />
                </div>
                <button type="button" className="button" onClick={() => void applyDepth()}>Apply depth</button>
              </div>
              <div className="swf-grid">
                <UnitField label="X" unit="px" value={matrixDraft.x} onChange={x => setMatrixDraft({ ...matrixDraft, x })} />
                <UnitField label="Y" unit="px" value={matrixDraft.y} onChange={y => setMatrixDraft({ ...matrixDraft, y })} />
                <UnitField label="Scale X" unit="×" value={matrixDraft.scaleX} onChange={scaleX => setMatrixDraft({ ...matrixDraft, scaleX })} />
                <UnitField label="Scale Y" unit="×" value={matrixDraft.scaleY} onChange={scaleY => setMatrixDraft({ ...matrixDraft, scaleY })} />
                <UnitField label="Rotate/skew 0" value={matrixDraft.rotate0} onChange={rotate0 => setMatrixDraft({ ...matrixDraft, rotate0 })} />
                <UnitField label="Rotate/skew 1" value={matrixDraft.rotate1} onChange={rotate1 => setMatrixDraft({ ...matrixDraft, rotate1 })} />
              </div>
              <div className="swf-row">
                <button type="button" className="button button-primary" onClick={() => void applyTransform()}>Apply transform</button>
                <button type="button" className="button" onClick={() => void insertKeyframe()}>Keyframe at frame {frame}</button>
              </div>
            </section>
          )}
          {(shapeSvg || bitmapSrc) && (
            <section className="swf-card">
              <header><Image size={14} /><h5>Character preview</h5></header>
              <div className="swf-checker">
                {shapeSvg && <img className="swf-shape" alt="Shape preview" src={`data:image/svg+xml;utf8,${encodeURIComponent(shapeSvg)}`} />}
                {bitmapSrc && <img className="swf-bitmap" alt="Bitmap preview" src={bitmapSrc} />}
              </div>
            </section>
          )}
        </aside>
      </div>
      <div className="swf-page swf-report" hidden={!opened || page !== 'report'}>
        <section className="swf-report-main" aria-label="Inspect">
          <h4>Movie report</h4>
          {inspectError && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {inspectError}</div>}
          <pre aria-label="inspect text">{inspectText}</pre>
        </section>
        <section className="swf-report-side" aria-label="AVM1 actions">
          <h4>ActionScript 2 actions</h4>
          {!inspectError && actionTags.length === 0 && <p className="swf-hint">This movie has no ActionScript 2 (DoAction or DoInitAction) tags.</p>}
          <ul className="swf-list">
            {actionTags.map(item => (
              <li key={item.tagIndex}>
                <button type="button" className="swf-item" aria-pressed={avm1?.tagIndex === item.tagIndex} onClick={() => void pickActionTag(item)}>
                  <span>{item.code === 59 ? 'DoInitAction' : 'DoAction'} @{item.tagIndex}{item.insideSprite ? ' in sprite' : ''}</span>
                </button>
              </li>
            ))}
          </ul>
          {avm1Error && <div className="swf-error" role="alert"><AlertTriangle size={14} /> {avm1Error}</div>}
          {avm1 && (
            <>
              <h5>Tag {avm1.tagIndex}</h5>
              <pre aria-label="avm1 disassembly">{avm1.text}</pre>
            </>
          )}
        </section>
      </div>
      <div className="swf-page" hidden={!opened || page !== 'abc'}>
        <SwfAbcPage key={documentId} blocks={abcBlocks} error={abcError} revision={state.revision} onApplied={abcApplied} />
      </div>
    </div>
  );
}

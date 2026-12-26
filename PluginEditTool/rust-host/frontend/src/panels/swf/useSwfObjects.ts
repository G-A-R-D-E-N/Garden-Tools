import { useCallback, useMemo, useRef, useState } from 'react';
import type { SwfHost } from '../../core/backend';
import {
  MATRIX_UNITS, TWIPS, drafts, host, parse, rawFromDraft,
  type BoundsKey, type CharacterRow, type Commit, type InstanceRow, type MatrixKey, type PlacementRow, type StateReply,
} from './swfModel';

type SetError = (error: string) => void;

type ImageSink = {
  stale: () => boolean;
  setError: SetError;
  setShapeSvg: (svg: string) => void;
  setBitmapSrc: (src: string) => void;
};

async function showShape(bridge: SwfHost, id: number, sink: ImageSink) {
  const shape = parse<{ svg?: string; error?: string }>(await bridge.ShapeSvg(id));
  if (sink.stale()) return;
  if (shape.error) { sink.setError(shape.error); return; }
  sink.setError('');
  sink.setShapeSvg(shape.svg ?? '');
}

async function showBitmap(bridge: SwfHost, tagIndex: number, sink: ImageSink) {
  const bitmap = parse<{ png?: string; error?: string; status?: string }>(await bridge.BitmapPng(tagIndex));
  if (sink.stale()) return;
  if (bitmap.status === 'NotFound') {
    const jpeg = parse<{ jpeg?: string; error?: string }>(await bridge.BitmapJpeg(tagIndex));
    if (sink.stale()) return;
    if (jpeg.error) { sink.setError(jpeg.error); return; }
    sink.setError('');
    sink.setBitmapSrc(`data:image/jpeg;base64,${jpeg.jpeg ?? ''}`);
    return;
  }
  if (bitmap.error) { sink.setError(bitmap.error); return; }
  sink.setError('');
  sink.setBitmapSrc(`data:image/png;base64,${bitmap.png ?? ''}`);
}

export function useSwfCharacters(setError: SetError, commit: Commit) {
  const [characters, setCharacters] = useState<CharacterRow[]>([]);
  const [characterFilter, setCharacterFilter] = useState('');
  const [pickedCharacter, setPickedCharacter] = useState<number | null>(null);
  const [editTag, setEditTag] = useState<number | null>(null);
  const [editText, setEditText] = useState({ text: '', color: '', x0: 0, x1: 0, y0: 0, y1: 0 });
  const [boundsDraft, setBoundsDraft] = useState<Record<BoundsKey, string>>({ x0: '0', x1: '0', y0: '0', y1: '0' });
  const [shapeSvg, setShapeSvg] = useState('');
  const [bitmapSrc, setBitmapSrc] = useState('');
  const shapeRequest = useRef(0);

  const loadCharacters = useCallback(async () => {
    const bridge = host();
    if (!bridge) return;
    const chars = parse<{ characters: CharacterRow[] }>(await bridge.Characters());
    setCharacters(chars.characters ?? []);
  }, []);

  const pickCharacter = async (character: CharacterRow) => {
    const bridge = host();
    if (!bridge) return;
    const request = ++shapeRequest.current;
    const sink = { stale: () => request !== shapeRequest.current, setError, setShapeSvg, setBitmapSrc };
    setPickedCharacter(character.id);
    setEditTag(null);
    setShapeSvg('');
    setBitmapSrc('');
    if (character.kind === 'Shape') { await showShape(bridge, character.id, sink); return; }
    if (character.kind === 'Bitmap') { await showBitmap(bridge, character.tagIndex, sink); return; }
    if (character.kind !== 'EditText') return;
    const reply = parse<{ id: number; text: string; color: string; x0: number; x1: number; y0: number; y1: number; error?: string }>(
      await bridge.ReadEditText(character.tagIndex));
    if (sink.stale()) return;
    if (reply.error) { setError(reply.error); return; }
    setError('');
    setEditTag(character.tagIndex);
    setEditText({ text: reply.text, color: reply.color, x0: reply.x0, x1: reply.x1, y0: reply.y0, y1: reply.y1 });
    setBoundsDraft(drafts({ x0: reply.x0, x1: reply.x1, y0: reply.y0, y1: reply.y1 }, { x0: TWIPS, x1: TWIPS, y0: TWIPS, y1: TWIPS }));
  };

  const applyEditText = async () => {
    const bridge = host();
    if (!bridge || editTag === null) return;
    const bounds = (key: BoundsKey) => rawFromDraft(boundsDraft[key], editText[key], TWIPS);
    const values = [bounds('x0'), bounds('x1'), bounds('y0'), bounds('y1')];
    if (values.some(value => !Number.isFinite(value))) { setError('The text field edges must be numbers.'); return; }
    await commit(parse<StateReply>(await bridge.EditEditText(editTag, editText.text, editText.color, ...values as [number, number, number, number])));
  };

  const visibleCharacters = useMemo(() => {
    const needle = characterFilter.trim().toLowerCase();
    if (!needle) return characters;
    return characters.filter(item =>
      `${item.kind} #${item.id} ${item.name} ${item.imported}`.toLowerCase().includes(needle));
  }, [characters, characterFilter]);

  const reset = () => {
    shapeRequest.current += 1;
    setEditTag(null);
    setCharacters([]);
    setShapeSvg('');
    setBitmapSrc('');
    setPickedCharacter(null);
  };

  return {
    characters, visibleCharacters, characterFilter, setCharacterFilter, pickedCharacter, editTag, editText, setEditText,
    boundsDraft, setBoundsDraft, shapeSvg, bitmapSrc, loadCharacters, pickCharacter, applyEditText, reset,
  };
}

export function useSwfPlacements(setError: SetError, commit: Commit, frame: number) {
  const [placements, setPlacements] = useState<PlacementRow[]>([]);
  const [placementTag, setPlacementTag] = useState<number | null>(null);
  const [placementDepth, setPlacementDepth] = useState(0);
  const [matrix, setMatrix] = useState<Record<MatrixKey, number>>({ x: 0, y: 0, scaleX: 0, scaleY: 0, rotate0: 0, rotate1: 0 });
  const [matrixDraft, setMatrixDraft] = useState<Record<MatrixKey, string>>(() => drafts(matrix, MATRIX_UNITS));
  const [pickedInstance, setPickedInstance] = useState<number | null>(null);
  const placementRequest = useRef(0);

  const load = async (bridge: SwfHost) => {
    const reply = parse<{ placements: PlacementRow[] }>(await bridge.Placements());
    setPlacements(reply.placements ?? []);
  };

  const pickPlacement = async (item: PlacementRow) => {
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
  };

  const pickInstance = (row: InstanceRow) => {
    setPickedInstance(row.instanceId);
    const match = placements.find(item => item.depth === row.depth &&
      (item.character === row.character || row.character === 0));
    if (match) void pickPlacement(match);
  };

  const applyTransform = async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    const value = (key: MatrixKey) => rawFromDraft(matrixDraft[key], matrix[key], MATRIX_UNITS[key]);
    const values = [value('x'), value('y'), value('scaleX'), value('scaleY'), value('rotate0'), value('rotate1')];
    if (values.some(item => !Number.isFinite(item))) { setError('Position, scale and rotate/skew must be numbers.'); return; }
    await commit(parse<StateReply>(await bridge.SetTransform(placementTag, ...values as [number, number, number, number, number, number])));
  };

  const insertKeyframe = async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    await commit(parse<StateReply>(await bridge.InsertKeyframe(placementTag, frame)));
  };

  const applyDepth = async () => {
    const bridge = host();
    if (!bridge || placementTag === null) return;
    if (await commit(parse<StateReply>(await bridge.SetDepth(placementTag, placementDepth)))) await load(bridge);
  };

  const reset = () => {
    placementRequest.current += 1;
    setPlacementTag(null);
    setPlacements([]);
    setPickedInstance(null);
  };

  return {
    placements, placementTag, placementDepth, setPlacementDepth, matrixDraft, setMatrixDraft, pickedInstance, setPickedInstance,
    load, pickPlacement, pickInstance, applyTransform, insertKeyframe, applyDepth, reset,
  };
}

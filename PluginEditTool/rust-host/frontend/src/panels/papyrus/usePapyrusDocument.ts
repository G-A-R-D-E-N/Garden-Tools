import { useRef, useState, type RefObject } from 'react';
import type { PapyrusSymbolResult } from '../../core/backend';
import type { LocationRow } from './PapyrusLocations';
import { editorIndex } from './papyrusOffsets';
import { errorText } from './papyrusPanelHelpers';

export type References = { name: string; text: string; rows: LocationRow[] };

const EDITOR_LINE_HEIGHT = 19;

export function usePapyrusDocument(
  editorRef: RefObject<HTMLTextAreaElement | null>,
  gutterRef: RefObject<HTMLDivElement | null>,
) {
  const bufferRevision = useRef(0);
  const [buffer, setBufferState] = useState('');
  const [bufferPath, setBufferPathState] = useState('');
  const setBuffer = (value: string) => { bufferRevision.current++; setBufferState(value); };
  const setBufferPath = (value: string) => { bufferRevision.current++; setBufferPathState(value); };
  const revision = () => bufferRevision.current;
  const [dirty, setDirty] = useState(false);
  const [symbolInfo, setSymbolInfo] = useState<PapyrusSymbolResult | null>(null);
  const [refs, setRefs] = useState<References | null>(null);
  const [note, setNote] = useState('');
  const referencesSeq = useRef(0);
  const dropReferences = () => { referencesSeq.current++; setRefs(null); };
  const beginReferences = () => ++referencesSeq.current;
  const isLatestReferences = (seq: number) => seq === referencesSeq.current;
  const failure = (e: unknown) => setNote('Error: ' + errorText(e));

  const revealSpan = (from: number, to: number) => {
    const el = editorRef.current;
    if (!el) return;
    el.focus();
    el.setSelectionRange(from, to);
    const top = Math.max(0, (el.value.slice(0, from).split('\n').length - 4) * EDITOR_LINE_HEIGHT);
    el.scrollTop = top;
    if (gutterRef.current) gutterRef.current.scrollTop = top;
  };
  const revealRange = (start: number, length: number, origin = buffer) =>
    revealSpan(editorIndex(origin, start), editorIndex(origin, start + Math.max(length, 0)));
  const revealLine = (line: number) => {
    const lines = (editorRef.current?.value ?? '').split('\n');
    const from = lines.slice(0, Math.max(line - 1, 0)).reduce((sum, text) => sum + text.length + 1, 0);
    revealSpan(from, from + (lines[line - 1] ?? '').length);
  };

  return {
    buffer, setBuffer, bufferPath, setBufferPath, revision, dirty, setDirty, symbolInfo, setSymbolInfo,
    refs, setRefs, note, setNote, dropReferences, beginReferences, isLatestReferences, failure,
    revealSpan, revealRange, revealLine,
  };
}

export type PapyrusDocument = ReturnType<typeof usePapyrusDocument>;

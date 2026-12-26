import {
  useRef, useState, type RefObject,
  type KeyboardEvent as ReactKeyboardEvent, type MouseEvent as ReactMouseEvent,
} from 'react';
import type {
  PapyrusCompletionItem, PapyrusCompletionResult, PapyrusHost, PapyrusSignatureResult,
} from '../../core/backend';
import { byteOffset } from './papyrusOffsets';
import type { PapyrusDocument } from './usePapyrusDocument';
import type { PapyrusSymbols } from './usePapyrusSymbols';

export type CompletionView = { items: PapyrusCompletionItem[]; caret: number; replaceLength: number; active: number };

interface Options {
  papyrus: PapyrusHost | undefined;
  editorRef: RefObject<HTMLTextAreaElement | null>;
  doc: PapyrusDocument;
  imports: string;
  symbols: PapyrusSymbols;
  save: () => Promise<void>;
}

function useCompletion({ papyrus, editorRef, doc, imports }: Options) {
  const [completion, setCompletion] = useState<CompletionView | null>(null);
  const completionSeq = useRef(0);

  const closeCompletion = () => { completionSeq.current++; setCompletion(null); };

  const requestCompletion = async (el: HTMLTextAreaElement, memberOnly: boolean) => {
    if (!papyrus) return;
    const seq = ++completionSeq.current;
    const caret = el.selectionStart;
    try {
      const reply = JSON.parse(await papyrus.Complete(el.value, doc.bufferPath, byteOffset(el.value, caret), imports)) as PapyrusCompletionResult;
      if (seq !== completionSeq.current) return;
      const items = reply.context === 'none' || (memberOnly && reply.context !== 'member') ? [] : reply.items ?? [];
      setCompletion(items.length
        ? { items, caret, replaceLength: reply.replaceLength ?? 0, active: 0 }
        : null);
    } catch {
      if (seq === completionSeq.current) setCompletion(null);
    }
  };

  const acceptCompletion = (item: PapyrusCompletionItem) => {
    const el = editorRef.current;
    if (!el || !completion) return;
    const start = completion.caret - completion.replaceLength;
    const at = start + item.insertText.length;
    closeCompletion();
    doc.dropReferences();
    doc.setBuffer(doc.buffer.slice(0, start) + item.insertText + doc.buffer.slice(completion.caret));
    doc.setDirty(true);
    setTimeout(() => el.setSelectionRange(at, at), 0);
  };

  return { completion, setCompletion, closeCompletion, requestCompletion, acceptCompletion };
}

function useSignatureHelp({ papyrus, doc, imports }: Options) {
  const [signature, setSignature] = useState<PapyrusSignatureResult | null>(null);
  const signatureSeq = useRef(0);

  const hideSignature = () => { signatureSeq.current++; setSignature(null); };

  const requestSignature = async (el: HTMLTextAreaElement) => {
    if (!papyrus) return;
    const seq = ++signatureSeq.current;
    try {
      const reply = JSON.parse(await papyrus.SignatureHelp(el.value, doc.bufferPath, byteOffset(el.value, el.selectionStart), imports)) as PapyrusSignatureResult;
      if (seq === signatureSeq.current) setSignature(reply.active && reply.signatures?.length ? reply : null);
    } catch {
      if (seq === signatureSeq.current) setSignature(null);
    }
  };

  return { signature, hideSignature, requestSignature };
}

type Completion = ReturnType<typeof useCompletion>;

function handleCompletionKey(e: ReactKeyboardEvent<HTMLTextAreaElement>, api: Completion): boolean {
  const { completion } = api;
  if (!completion) return false;
  if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
    e.preventDefault();
    const count = completion.items.length;
    api.setCompletion({ ...completion, active: (completion.active + (e.key === 'ArrowDown' ? 1 : count - 1)) % count });
    return true;
  }
  if (e.key === 'Enter' || e.key === 'Tab') { e.preventDefault(); api.acceptCompletion(completion.items[completion.active]); return true; }
  if (e.key === 'Escape') { e.preventDefault(); api.closeCompletion(); return true; }
  return false;
}

function handleSymbolKey(e: ReactKeyboardEvent<HTMLTextAreaElement>, symbols: PapyrusSymbols, failure: (error: unknown) => void): boolean {
  if (e.key === 'F12' && e.shiftKey) { e.preventDefault(); void symbols.findReferences().catch(failure); return true; }
  if (e.key === 'F12') { e.preventDefault(); void symbols.resolveAtCaret().then(symbols.goToDefinition); return true; }
  if (e.key === 'F2') { e.preventDefault(); void symbols.renameAtCaret().catch(failure); return true; }
  return false;
}

function insertTab(e: ReactKeyboardEvent<HTMLTextAreaElement>, doc: PapyrusDocument) {
  e.preventDefault();
  const el = e.currentTarget;
  const { selectionStart: s, selectionEnd: t } = el;
  doc.dropReferences(); doc.setBuffer(doc.buffer.slice(0, s) + '\t' + doc.buffer.slice(t)); doc.setDirty(true);
  requestAnimationFrame(() => el.setSelectionRange(s + 1, s + 1));
}

export function usePapyrusEditor(options: Options) {
  const { doc, symbols, save } = options;
  const completion = useCompletion(options);
  const help = useSignatureHelp(options);
  const { closeCompletion, requestCompletion } = completion;

  const onEditorInput = (el: HTMLTextAreaElement) => {
    const typed = el.value.charAt(el.selectionStart - 1);
    doc.dropReferences();
    doc.setBuffer(el.value);
    doc.setDirty(true);
    if (typed === '.' || (completion.completion && /\w/.test(typed))) void requestCompletion(el, typed === '.');
    else closeCompletion();
    if (typed === '(' || typed === ',' || typed === ')') void help.requestSignature(el);
  };

  const onEditorKeyDown = (e: ReactKeyboardEvent<HTMLTextAreaElement>) => {
    if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 's') { e.preventDefault(); void save(); return; }
    if (e.key === 'Escape') help.hideSignature();
    if (handleCompletionKey(e, completion)) return;
    if (e.ctrlKey && e.key === ' ') { e.preventDefault(); void requestCompletion(e.currentTarget, false); return; }
    if (e.key.startsWith('Arrow')) help.hideSignature();
    if (handleSymbolKey(e, symbols, doc.failure)) return;
    if (e.key === 'Tab') insertTab(e, doc);
  };

  const onEditorClick = (e: ReactMouseEvent<HTMLTextAreaElement>) => {
    closeCompletion();
    help.hideSignature();
    if (e.ctrlKey || e.metaKey) void symbols.resolveAtCaret().then(symbols.goToDefinition);
    else void symbols.resolveAtCaret();
  };

  return {
    completion: completion.completion, acceptCompletion: completion.acceptCompletion, closeCompletion,
    signature: help.signature, onEditorInput, onEditorKeyDown, onEditorClick,
  };
}

export type PapyrusEditorApi = ReturnType<typeof usePapyrusEditor>;

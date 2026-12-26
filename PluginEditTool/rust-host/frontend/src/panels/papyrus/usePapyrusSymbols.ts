import type { RefObject } from 'react';
import type { PapyrusHost, PapyrusReferencesResult, PapyrusSymbolResult } from '../../core/backend';
import type { DialogApi } from '../../core/useDialogs';
import type { LocationRow } from './PapyrusLocations';
import { byteOffset, samePath } from './papyrusOffsets';
import { baseName, errorText } from './papyrusPanelHelpers';
import { renameSymbol } from './papyrusRename';
import type { PapyrusDocument } from './usePapyrusDocument';
import type { PapyrusFiles } from './usePapyrusFiles';

interface Options {
  papyrus: PapyrusHost | undefined;
  editorRef: RefObject<HTMLTextAreaElement | null>;
  doc: PapyrusDocument;
  dialogs: DialogApi;
  imports: string;
  openFileAt: PapyrusFiles['openFileAt'];
}

function useNavigation({ papyrus, editorRef, doc, imports, openFileAt }: Options) {
  const resolveAtCaret = async (): Promise<PapyrusSymbolResult | null> => {
    const el = editorRef.current;
    if (!papyrus || !el) return null;
    let symbol: PapyrusSymbolResult;
    try {
      const json = await papyrus.SymbolAt(el.value, doc.bufferPath, byteOffset(el.value, el.selectionStart), imports);
      symbol = JSON.parse(json) as PapyrusSymbolResult;
    } catch (e) {
      symbol = { resolved: false, error: errorText(e) };
    }
    doc.setSymbolInfo(symbol);
    return symbol;
  };

  const goToDefinition = async (symbol: PapyrusSymbolResult | null) => {
    if (!symbol?.resolved) return;
    if (symbol.sameFile) { doc.revealRange(symbol.start ?? 0, symbol.length ?? 0, editorRef.current?.value ?? doc.buffer); return; }
    if (!symbol.file) return;
    await openFileAt(symbol.file, symbol.start ?? 0, symbol.length ?? 0, symbol.name ?? '');
  };

  const jumpTo = async (row: LocationRow, name: string, origin: string | null) => {
    if (!row.file || (doc.bufferPath && samePath(row.file, doc.bufferPath))) {
      if (origin === null) doc.revealLine(row.line);
      else doc.revealRange(row.start, row.length, origin);
      return;
    }
    await openFileAt(row.file, row.start, row.length, name);
  };

  return { resolveAtCaret, goToDefinition, jumpTo };
}

function referenceRows(hits: NonNullable<PapyrusReferencesResult['references']>): LocationRow[] {
  return hits.map((hit, i) => ({
    key: String(i),
    title: `${hit.file ? baseName(hit.file) : 'this buffer'}:${hit.line}:${hit.column}`,
    detail: hit.isDeclaration ? 'declaration' : 'reference',
    where: hit.file ?? 'this buffer',
    file: hit.file,
    line: hit.line,
    start: hit.start,
    length: hit.length,
  }));
}

function useRefactor({ papyrus, editorRef, doc, dialogs, imports }: Options) {
  const findReferences = async () => {
    const el = editorRef.current;
    if (!papyrus || !el) return;
    const seq = doc.beginReferences();
    const text = el.value;
    const reply = JSON.parse(await papyrus.References(text, doc.bufferPath, byteOffset(text, el.selectionStart), imports)) as PapyrusReferencesResult;
    if (!doc.isLatestReferences(seq)) return;
    if (!reply.declaration || !reply.references) {
      doc.setRefs(null);
      doc.setNote(reply.error ?? (reply.reason === 'unsupported'
        ? 'Only locals, parameters and script names have references.'
        : 'No declaration is at the caret.'));
      return;
    }
    doc.setNote('');
    doc.setRefs({ name: reply.declaration.name, text, rows: referenceRows(reply.references) });
  };

  const renameAtCaret = async () => {
    const el = editorRef.current;
    if (!papyrus || !el) return;
    await renameSymbol({ papyrus, doc, dialogs, imports }, el, () => editorRef.current?.value);
  };

  return { findReferences, renameAtCaret };
}

export function usePapyrusSymbols(options: Options) {
  const navigation = useNavigation(options);
  const refactor = useRefactor(options);
  return { ...navigation, ...refactor };
}

export type PapyrusSymbols = ReturnType<typeof usePapyrusSymbols>;

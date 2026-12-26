import type { RefObject } from 'react';
import { ListTree } from 'lucide-react';
import PapyrusLocations, { type LocationRow } from './PapyrusLocations';
import { baseName } from './papyrusPanelHelpers';
import type { PapyrusAnalysis } from './usePapyrusAnalysis';
import type { PapyrusDocument } from './usePapyrusDocument';
import type { PapyrusSymbols } from './usePapyrusSymbols';
import type { usePapyrusWorkspaceSearch } from './usePapyrusWorkspaceSearch';

export interface SymbolSearch {
  query: string;
  setQuery: (value: string) => void;
  inputRef: RefObject<HTMLInputElement | null>;
  found: ReturnType<typeof usePapyrusWorkspaceSearch>;
}

interface Props {
  source: string;
  imports: string;
  setImports: (value: string) => void;
  unavailable: boolean;
  search: SymbolSearch;
  doc: PapyrusDocument;
  check: PapyrusAnalysis;
  loadIntoEditor: (path: string) => Promise<void>;
  jumpTo: PapyrusSymbols['jumpTo'];
}

function workspaceRows(results: SymbolSearch['found']['results']): LocationRow[] {
  return results.map((sym, i) => ({
    key: String(i),
    title: sym.name,
    detail: `${sym.kind}  ${sym.signature}${sym.container ? '  in ' + sym.container : ''}`,
    where: `${sym.file ? baseName(sym.file) : ''}:${sym.line}`,
    file: sym.file,
    line: sym.line,
    start: sym.start,
    length: sym.length,
  }));
}

function Outline({ check, doc }: { check: PapyrusAnalysis; doc: PapyrusDocument }) {
  const symbols = check.analysis?.symbols ?? [];
  return (
    <>
      <div className="papyrus-outline-head">
        <span><ListTree size={13} /> OUTLINE{symbols.length ? ` (${symbols.length})` : ''}</span>
        {check.analyzing && <span className="papyrus-outline-busy">parsing…</span>}
      </div>
      <div className="papyrus-outline">
        {symbols.length === 0
          ? <div className="papyrus-log-empty">{doc.buffer.trim() ? 'Nothing declared yet.' : 'Open a .psc to see what it declares.'}</div>
          : symbols.map((sym, i) => (
            <button
              key={i}
              className={`papyrus-outline-row kind-${sym.kind.toLowerCase()}`}
              title={sym.documentation || sym.signature}
              onClick={() => doc.revealRange(sym.nameLength ? sym.nameStart : sym.start, sym.nameLength)}
            >
              <span className="papyrus-outline-kind">{sym.kind}</span>
              <span className="papyrus-outline-sig">{sym.signature}</span>
              <span className="papyrus-outline-line">{sym.line}</span>
            </button>
          ))}
      </div>
    </>
  );
}

export function PapyrusAnalyzeFields({ source, imports, setImports, unavailable, search, doc, check, loadIntoEditor, jumpTo }: Props) {
  const { inputRef, query, setQuery, found } = search;
  const rows = workspaceRows(found.results);
  return (
    <>
      <div className="papyrus-input-row">
        <button className="sidebar-action-btn" onClick={() => loadIntoEditor(source)} disabled={unavailable || !source.trim()}>Open in editor</button>
      </div>
      <label className="papyrus-field">
        <span>Extra source roots for go-to-definition (semicolon-separated)</span>
        <input value={imports} onChange={e => setImports(e.target.value)} placeholder="(the script's own folder and the base scripts are searched already)" />
      </label>

      <input ref={inputRef} className="papyrus-ws-input" value={query} onChange={e => setQuery(e.target.value)}
             placeholder="Find a symbol in any script (Ctrl+T)" />
      {query.trim() && (found.error
        ? <div className="papyrus-log-row err">{found.error}</div>
        : <PapyrusLocations rows={rows} empty="No symbols match." onPick={row => void jumpTo(row, row.title, doc.dirty ? null : doc.buffer)} />)}

      <Outline check={check} doc={doc} />
    </>
  );
}

import type { RefObject } from 'react';
import PapyrusLocations from './PapyrusLocations';
import { PapyrusCodeEditor } from './PapyrusCodeEditor';
import { PapyrusProblems } from './PapyrusProblems';
import { PapyrusSignatureBar, PapyrusSymbolBar } from './PapyrusSymbolBar';
import { baseName, mergeDiagnostics } from './papyrusPanelHelpers';
import type { PapyrusAnalysis } from './usePapyrusAnalysis';
import type { PapyrusDocument } from './usePapyrusDocument';
import type { PapyrusEditorApi } from './usePapyrusEditor';
import type { PapyrusSymbols } from './usePapyrusSymbols';

export interface PapyrusAnalyzePaneProps {
  doc: PapyrusDocument;
  check: PapyrusAnalysis;
  editor: PapyrusEditorApi;
  symbols: PapyrusSymbols;
  gutterRef: RefObject<HTMLDivElement | null>;
  editorRef: RefObject<HTMLTextAreaElement | null>;
}

function PaneHead({ doc, check, errorTotal }: { doc: PapyrusDocument; check: PapyrusAnalysis; errorTotal: number }) {
  const { analysis } = check;
  return (
    <div className="papyrus-output-head">
      <span>
        {doc.bufferPath ? baseName(doc.bufferPath) : 'untitled'}{doc.dirty ? ' •' : ''}
        {analysis?.script ? ` -- ${analysis.script}${analysis.extends ? ' extends ' + analysis.extends : ''}` : ''}
      </span>
      <span className={`papyrus-status ${errorTotal > 0 ? 'err' : 'ok'}`}>
        {analysis?.error ? 'parser error'
          : !doc.buffer.trim() ? ''
          : errorTotal > 0 ? `${errorTotal} error${errorTotal === 1 ? '' : 's'}`
          : 'no errors'}
      </span>
    </div>
  );
}

export function PapyrusAnalyzePane({ doc, check, editor, symbols, gutterRef, editorRef }: PapyrusAnalyzePaneProps) {
  const { refs } = doc;
  const diagnostics = mergeDiagnostics(check.analysis?.diagnostics ?? [], check.liveCheck?.diagnostics ?? []);
  const errorLines = new Set(diagnostics.filter(d => d.severity === 'error').map(d => d.line));
  const errorTotal = diagnostics.filter(d => d.severity === 'error').length;
  return (
    <div className="papyrus-output papyrus-analyze">
      <PaneHead doc={doc} check={check} errorTotal={errorTotal} />
      <PapyrusCodeEditor buffer={doc.buffer} errorLines={errorLines} editor={editor} editorRef={editorRef} gutterRef={gutterRef} />
      <PapyrusSignatureBar signature={editor.signature} />
      <PapyrusSymbolBar symbolInfo={doc.symbolInfo} symbols={symbols} failure={doc.failure} />

      {doc.note && <div className="papyrus-hint">{doc.note}</div>}
      {refs && (
        <div className="papyrus-refs">
          <div className="papyrus-log-head">
            <span>REFERENCES to {refs.name} ({refs.rows.length})</span>
            <button className="papyrus-copy" onClick={() => doc.setRefs(null)}>Close</button>
          </div>
          <PapyrusLocations rows={refs.rows} empty="No references." onPick={row => void symbols.jumpTo(row, refs.name, refs.text)} />
        </div>
      )}
      <PapyrusProblems diagnostics={diagnostics} check={check} doc={doc} />
    </div>
  );
}

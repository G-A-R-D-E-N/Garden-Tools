import { useRef, useState, type KeyboardEvent as ReactKeyboardEvent } from 'react';
import { ScrollText, X, FileCode2, Hammer, BookOpen, Stethoscope } from 'lucide-react';
import { getPapyrus } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import { usePapyrusWorkspaceSearch } from './usePapyrusWorkspaceSearch';
import './PapyrusPanel.css';
import { baseName, makeBanner, makeLookupBanner, planCompile, writtenSource, type Mode } from './papyrusPanelHelpers';
import { PapyrusAnalyzePane } from './PapyrusAnalyzePane';
import { PapyrusOutputPane } from './PapyrusOutputPane';
import { PapyrusForm } from './PapyrusForm';
import { PapyrusLanguageServer } from './PapyrusLanguageServer';
import { usePapyrusAnalysis } from './usePapyrusAnalysis';
import { usePapyrusDocument } from './usePapyrusDocument';
import { usePapyrusEditor } from './usePapyrusEditor';
import { usePapyrusFiles } from './usePapyrusFiles';
import { usePapyrusLog, usePapyrusRun } from './usePapyrusRun';
import { usePapyrusSettings } from './usePapyrusSettings';
import { usePapyrusSymbols } from './usePapyrusSymbols';
import { useScriptPex } from './useScriptPex';

const MODES = [
  { mode: 'decompile', Icon: FileCode2, label: 'Decompile' },
  { mode: 'compile', Icon: Hammer, label: 'Compile' },
  { mode: 'lookup', Icon: BookOpen, label: 'Lookup' },
  { mode: 'analyze', Icon: Stethoscope, label: 'Analyze' },
] as const;

function PapyrusHeader({ mode, setMode, onClose }: { mode: Mode; setMode: (mode: Mode) => void; onClose: () => void }) {
  return (
    <div className="papyrus-header">
      <span className="papyrus-title"><ScrollText size={16} /> Papyrus</span>
      <div className="papyrus-modes">
        {MODES.map(({ mode: id, Icon, label }) => (
          <button key={id} className={`papyrus-mode ${mode === id ? 'active' : ''}`} onClick={() => setMode(id)}><Icon size={14} /> {label}</button>
        ))}
      </div>
      <PapyrusLanguageServer />
      <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
    </div>
  );
}

export default function PapyrusPanel({ onClose, script }: { onClose: () => void; script?: string }) {
  const settings = usePapyrusSettings(script);
  const { mode, imports } = settings;
  const [wsQuery, setWsQuery] = useState('');
  const wsInput = useRef<HTMLInputElement | null>(null);
  const editorRef = useRef<HTMLTextAreaElement | null>(null);
  const gutterRef = useRef<HTMLDivElement | null>(null);
  const doc = usePapyrusDocument(editorRef, gutterRef);

  const papyrus = getPapyrus();
  const dialogs = useDialogs();
  const workspace = usePapyrusWorkspaceSearch(papyrus, wsQuery, imports);
  const { log, appendLog, clearLog } = usePapyrusLog();
  const files = usePapyrusFiles({ papyrus, doc, confirm: dialogs.confirm, appendLog, setSource: settings.setSource });
  const check = usePapyrusAnalysis({ papyrus, mode, buffer: doc.buffer, bufferPath: doc.bufferPath }, imports);
  const symbols = usePapyrusSymbols({ papyrus, editorRef, doc, dialogs, imports, openFileAt: files.openFileAt });
  const editor = usePapyrusEditor({ papyrus, editorRef, doc, imports, symbols, save: files.saveEditor });
  const run = usePapyrusRun(papyrus, settings, files.saveEditor, appendLog);
  useScriptPex(script, settings.setSource, appendLog);

  const written = mode === 'decompile' ? writtenSource(run.result) : '';
  const sendToCompiler = written ? async () => {
    const pex = run.ranSource.trim().replace(/^"|"$/g, '');
    const plan = planCompile(written, run.result, pex, settings.output);
    if (plan.mayReplace && !await dialogs.confirm({
      title: 'Compile may replace the original script', danger: true, confirmLabel: 'Send anyway',
      message: `Compile writes ${plan.target}. You decompiled ${pex}. If those are the same file (links, short names and mapped drives can hide it), Compile replaces it. Set another output folder to keep the original.`,
    })) return;
    settings.setSource(written);
    if (plan.namespaceRoot) settings.setOutput(plan.namespaceRoot);
    settings.setMode('compile');
    run.clearResult();
  } : undefined;

  const onPanelKeyDown = (e: ReactKeyboardEvent<HTMLDivElement>) => {
    if (mode === 'analyze' && (e.ctrlKey || e.metaKey) && e.key.toLowerCase() === 't') { e.preventDefault(); wsInput.current?.focus(); }
  };

  const requestClose = async () => {
    if (doc.dirty && !await dialogs.confirm({
      title: 'Discard unsaved edits?', danger: true, confirmLabel: 'Discard',
      message: `${doc.bufferPath ? baseName(doc.bufferPath) : 'The untitled buffer'} has unsaved changes. Closing the panel discards them.`,
    })) return;
    onClose();
  };

  const banner = run.result ? (mode === 'lookup' ? makeLookupBanner(run.result) : makeBanner(run.result, mode)) : null;

  return (
    <div className="papyrus-overlay" onClick={requestClose}>
      <div className="papyrus-modal glass-panel" onClick={e => e.stopPropagation()} onKeyDown={onPanelKeyDown}>
        <PapyrusHeader mode={mode} setMode={settings.setMode} onClose={requestClose} />

        {!papyrus && <div className="papyrus-warn">Papyrus bridge not available -- run the desktop app (not the browser dev server).</div>}

        <div className="papyrus-body">
          <PapyrusForm papyrus={papyrus} settings={settings} doc={doc} check={check} files={files} jumpTo={symbols.jumpTo}
            search={{ query: wsQuery, setQuery: setWsQuery, inputRef: wsInput, found: workspace }} run={run} appendLog={appendLog} />

          {mode === 'analyze' ? (
            <PapyrusAnalyzePane doc={doc} check={check} editor={editor} symbols={symbols} gutterRef={gutterRef} editorRef={editorRef} />
          ) : (
            <PapyrusOutputPane
              banner={banner} lastOutDir={run.lastOutDir} openOut={run.openOut} mode={mode}
              assembly={settings.assembly} result={run.result} log={log} onClearLog={clearLog}
              onSendToCompiler={sendToCompiler}
            />
          )}
        </div>
      </div>
    </div>
  );
}

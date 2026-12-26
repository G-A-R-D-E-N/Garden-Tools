import { Play, Save } from 'lucide-react';
import type { PapyrusHost } from '../../core/backend';
import { PapyrusAnalyzeFields, type SymbolSearch } from './PapyrusAnalyzeFields';
import { PapyrusCompileFields, PapyrusDecompileFields, PapyrusLookupFields } from './PapyrusOptionFields';
import { PapyrusSourceFields } from './PapyrusSourceFields';
import type { PapyrusAnalysis } from './usePapyrusAnalysis';
import type { PapyrusDocument } from './usePapyrusDocument';
import type { PapyrusFiles } from './usePapyrusFiles';
import type { PapyrusRun } from './usePapyrusRun';
import type { PapyrusSettings } from './usePapyrusSettings';
import type { PapyrusSymbols } from './usePapyrusSymbols';

interface Props {
  papyrus: PapyrusHost | undefined;
  settings: PapyrusSettings;
  doc: PapyrusDocument;
  check: PapyrusAnalysis;
  search: SymbolSearch;
  files: PapyrusFiles;
  jumpTo: PapyrusSymbols['jumpTo'];
  run: PapyrusRun;
  appendLog: (line: string) => void;
}

function ModeFields({ papyrus, settings, doc, check, search, files, jumpTo, run }: Props) {
  if (settings.mode === 'analyze') {
    return (
      <PapyrusAnalyzeFields source={settings.source} imports={settings.imports} setImports={settings.setImports}
        unavailable={!papyrus} search={search} doc={doc} check={check} loadIntoEditor={files.loadIntoEditor} jumpTo={jumpTo} />
    );
  }
  if (settings.mode === 'lookup') return <PapyrusLookupFields settings={settings} run={run.run} />;
  if (settings.mode === 'decompile') return <PapyrusDecompileFields settings={settings} />;
  return <PapyrusCompileFields papyrus={papyrus} settings={settings} />;
}

function nothingToRun({ settings, doc }: Props): boolean {
  if (settings.mode === 'lookup') return !(settings.lookupKind === 'function' ? settings.lookupFunction.trim() : settings.lookupScript.trim());
  if (settings.mode === 'analyze') return !(doc.dirty && doc.bufferPath);
  return !settings.source.trim();
}

function runLabel(busy: boolean, mode: PapyrusSettings['mode'], dirty: boolean): string {
  if (busy) return 'Working…';
  if (mode === 'decompile') return 'Decompile';
  if (mode === 'compile') return 'Compile';
  if (mode === 'analyze') return dirty ? 'Save' : 'Saved';
  return 'Look Up';
}

export function PapyrusForm(props: Props) {
  const { papyrus, settings, doc, files, run, appendLog } = props;
  const { mode } = settings;
  return (
    <div className="papyrus-form">
      {mode !== 'lookup' && (
        <PapyrusSourceFields papyrus={papyrus} settings={settings} loadIntoEditor={files.loadIntoEditor}
          appendLog={appendLog} onError={doc.setNote} />
      )}

      <ModeFields {...props} />

      <button className="papyrus-run" onClick={run.run} disabled={run.busy || !papyrus || nothingToRun(props)}>
        {mode === 'analyze' ? <Save size={14} /> : <Play size={14} />}
        {' '}
        {runLabel(run.busy, mode, doc.dirty)}
      </button>
    </div>
  );
}

import { useState } from 'react';
import type { PapyrusHost } from '../../core/backend';
import { recordModChange } from '../../core/modChangeLedger';
import { bannerKind, baseName, errorText, isLookupError } from './papyrusPanelHelpers';
import type { PapyrusSettings } from './usePapyrusSettings';

export function usePapyrusLog() {
  const [log, setLog] = useState<string[]>([]);
  const appendLog = (line: string) =>
    setLog(prev => [`[${new Date().toLocaleTimeString()}] ${line}`, ...prev].slice(0, 200));
  return { log, appendLog, clearLog: () => setLog([]) };
}

function logOutcome(text: string, name: string, settings: PapyrusSettings, appendLog: (line: string) => void) {
  const isErr = bannerKind(text) === 'error';
  if (settings.mode === 'decompile') {
    const kind = settings.assembly ? 'disassembled' : 'decompiled';
    const savedLine = text.split('\n').find(l => /^(SAVED ->|RESULT:)/.test(l)) || `${text.split('\n').length} lines`;
    appendLog(`${isErr ? '✗' : '✓'} ${kind} ${name} -- ${savedLine}`);
    return;
  }
  const r = text.split('\n').find(l => l.startsWith('RESULT:')) || (text.split('\n').find(l => l.trim()) ?? '');
  appendLog(`${isErr ? '✗' : '✓'} compiled ${name} -- ${r}`);
  if (isErr) return;
  recordModChange({
    category: 'script',
    label: name,
    detail: 'Compiled Papyrus script',
    sourcePath: settings.source.trim(),
    needsCompile: false,
  });
}

function invoke(papyrus: PapyrusHost, settings: PapyrusSettings) {
  const { source, output, assembly, write, imports, flags, all, optimize, release, compilerPath, engine } = settings;
  return settings.mode === 'decompile'
    ? papyrus.Decompile(source, output, assembly, write)
    : papyrus.Compile(source, output, imports, flags, all, optimize, release, compilerPath, engine);
}

export function usePapyrusRun(
  papyrus: PapyrusHost | undefined,
  settings: PapyrusSettings,
  save: () => Promise<void>,
  appendLog: (line: string) => void,
) {
  const [busy, setBusy] = useState(false);
  const [result, setResult] = useState('');
  const [lastOutDir, setLastOutDir] = useState('');
  const [ranSource, setRanSource] = useState('');

  const runLookup = async () => {
    if (!papyrus) return;
    const { lookupKind, lookupScript, lookupFunction } = settings;
    const query = lookupKind === 'function' ? lookupFunction.trim() : lookupScript.trim();
    if (!query) return;
    setBusy(true); setResult('Looking up…');
    try {
      const text = lookupKind === 'function'
        ? await papyrus.LookupFunction(lookupScript.trim(), lookupFunction.trim())
        : await papyrus.LookupScriptInfo(lookupScript.trim());
      setResult(text || '(no result)');
      appendLog(`${isLookupError(text) ? '✗' : '✓'} lookup -- ${query}`);
    } catch (e) {
      const msg = 'Error: ' + errorText(e);
      setResult(msg); appendLog(`✗ lookup ${query} -- ${msg}`);
    } finally { setBusy(false); }
  };

  const run = async () => {
    const { mode, source, output } = settings;
    if (mode === 'lookup') { await runLookup(); return; }

    if (mode === 'analyze') { await save(); return; }
    if (!papyrus || !source.trim()) return;
    setBusy(true); setResult('Working…'); setRanSource(source);
    const name = baseName(source);
    try {
      const text = await invoke(papyrus, settings) || '(no output)';
      setResult(text);

      const savedMatch = text.match(/(?:SAVED ->|OUTPUT:|output -> )\s*(.+)/);
      if (savedMatch) setLastOutDir(savedMatch[1].trim());
      else if (output.trim()) setLastOutDir(output.trim());

      logOutcome(text, name, settings, appendLog);
    } catch (e) {
      const msg = 'Error: ' + errorText(e);
      setResult(msg); appendLog(`✗ ${mode} ${name} -- ${msg}`);
    } finally { setBusy(false); }
  };

  const openOut = async () => { if (papyrus && lastOutDir) await papyrus.OpenFolder(lastOutDir); };
  const clearResult = () => { setResult(''); setLastOutDir(''); };

  return { busy, result, lastOutDir, ranSource, run, openOut, clearResult };
}

export type PapyrusRun = ReturnType<typeof usePapyrusRun>;

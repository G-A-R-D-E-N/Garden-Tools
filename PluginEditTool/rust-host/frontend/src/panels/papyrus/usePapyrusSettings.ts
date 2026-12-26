import { useEffect, useState } from 'react';
import type { Engine, LookupKind, Mode } from './papyrusPanelHelpers';

const LS = (k: string, d: string) => localStorage.getItem('papyrus.' + k) ?? d;
const LSB = (k: string, d: boolean) => { const v = localStorage.getItem('papyrus.' + k); return v === null ? d : v === '1'; };
const setLS = (k: string, v: string | boolean) => localStorage.setItem('papyrus.' + k, typeof v === 'boolean' ? (v ? '1' : '0') : v);

export function usePapyrusSettings(script?: string) {
  const [mode, setMode] = useState<Mode>(() => (script ? 'decompile' : LS('mode', 'decompile') as Mode));
  const [source, setSource] = useState(() => (script ? `${script}.pex` : LS('source', '')));
  const [output, setOutput] = useState(() => LS('output', ''));
  const [assembly, setAssembly] = useState(() => LSB('assembly', false));
  const [write, setWrite] = useState(() => LSB('write', true));
  const [imports, setImports] = useState(() => LS('imports', ''));
  const [flags, setFlags] = useState(() => LS('flags', ''));
  const [all, setAll] = useState(() => LSB('all', true));
  const [optimize, setOptimize] = useState(() => LSB('optimize', true));
  const [release, setRelease] = useState(() => LSB('release', false));
  const [compilerPath, setCompilerPath] = useState(() => LS('compilerPath', ''));
  const [engine, setEngine] = useState<Engine>(() => (LS('engine', 'auto') as Engine));
  const [lookupKind, setLookupKind] = useState<LookupKind>(() => (LS('lookupKind', 'function') as LookupKind));
  const [lookupScript, setLookupScript] = useState(() => LS('lookupScript', ''));
  const [lookupFunction, setLookupFunction] = useState(() => LS('lookupFunction', ''));

  useEffect(() => { setLS('mode', mode); setLS('source', source); setLS('output', output); }, [mode, source, output]);
  useEffect(() => { setLS('assembly', assembly); setLS('write', write); }, [assembly, write]);
  useEffect(() => { setLS('imports', imports); setLS('flags', flags); setLS('compilerPath', compilerPath); setLS('engine', engine); }, [imports, flags, compilerPath, engine]);
  useEffect(() => { setLS('all', all); setLS('optimize', optimize); setLS('release', release); }, [all, optimize, release]);
  useEffect(() => { setLS('lookupKind', lookupKind); setLS('lookupScript', lookupScript); setLS('lookupFunction', lookupFunction); }, [lookupKind, lookupScript, lookupFunction]);

  useEffect(() => {
    const settingsHost = window.chrome?.webview?.hostObjects?.settings;
    if (!settingsHost?.GetSettings) return;
    let cancelled = false;
    void settingsHost.GetSettings().then(raw => {
      if (cancelled) return;
      const parsed = JSON.parse(raw) as { PapyrusCompilerPath?: string; PapyrusBaseImports?: string };
      if (!localStorage.getItem('papyrus.compilerPath') && parsed.PapyrusCompilerPath) setCompilerPath(prev => prev || parsed.PapyrusCompilerPath || '');
      if (!localStorage.getItem('papyrus.imports') && parsed.PapyrusBaseImports) setImports(prev => prev || parsed.PapyrusBaseImports || '');
    }).catch(() => undefined);
    return () => { cancelled = true; };
  }, []);

  return {
    mode, setMode, source, setSource, output, setOutput, assembly, setAssembly, write, setWrite,
    imports, setImports, flags, setFlags, all, setAll, optimize, setOptimize, release, setRelease,
    compilerPath, setCompilerPath, engine, setEngine, lookupKind, setLookupKind,
    lookupScript, setLookupScript, lookupFunction, setLookupFunction,
  };
}

export type PapyrusSettings = ReturnType<typeof usePapyrusSettings>;

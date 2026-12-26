import type { PapyrusHost } from '../../core/backend';
import type { Engine } from './papyrusPanelHelpers';
import type { PapyrusSettings } from './usePapyrusSettings';

export function PapyrusLookupFields({ settings, run }: { settings: PapyrusSettings; run: () => void }) {
  const { lookupKind, setLookupKind, lookupScript, setLookupScript, lookupFunction, setLookupFunction } = settings;
  return (
    <>
      <div className="papyrus-opts">
        <label><input type="radio" checked={lookupKind === 'function'} onChange={() => setLookupKind('function')} /> Function</label>
        <label><input type="radio" checked={lookupKind === 'script'} onChange={() => setLookupKind('script')} /> Script overview</label>
      </div>
      <label className="papyrus-field">
        <span>Script {lookupKind === 'function' ? '(optional -- disambiguates a function defined on several scripts)' : ''}</span>
        <input value={lookupScript} onChange={e => setLookupScript(e.target.value)}
               placeholder="e.g. ActiveMagicEffect, ObjectReference…"
               onKeyDown={e => { if (e.key === 'Enter' && lookupKind === 'script') run(); }} />
      </label>
      {lookupKind === 'function' && (
        <label className="papyrus-field">
          <span>Function</span>
          <input value={lookupFunction} onChange={e => setLookupFunction(e.target.value)}
                 placeholder="e.g. GetBaseObject"
                 onKeyDown={e => { if (e.key === 'Enter') run(); }} />
        </label>
      )}
    </>
  );
}

export function PapyrusDecompileFields({ settings }: { settings: PapyrusSettings }) {
  const { write, setWrite, assembly, setAssembly } = settings;
  return (
    <div className="papyrus-opts">
      <label><input type="checkbox" checked={write} onChange={e => setWrite(e.target.checked)} /> Write files to disk</label>
      <label><input type="checkbox" checked={assembly} onChange={e => setAssembly(e.target.checked)} /> Assembly listing (.pas, inspect-only)</label>
    </div>
  );
}

function CompilerFlags({ settings }: { settings: PapyrusSettings }) {
  const { engine, all, setAll, optimize, setOptimize, release, setRelease } = settings;
  return (
    <>
      <div className="papyrus-opts">
        <label><input type="checkbox" checked={all} onChange={e => setAll(e.target.checked)} /> Compile all in folder</label>
        {engine !== 'builtin' && (
          <label><input type="checkbox" checked={optimize} onChange={e => setOptimize(e.target.checked)} /> Optimize (-op)</label>
        )}
        <label><input type="checkbox" checked={release} onChange={e => setRelease(e.target.checked)} /> Release (-r)</label>
      </div>
      {engine === 'builtin' && (
        <p className="papyrus-hint">
          The built-in compiler needs no PapyrusCompiler.exe, but it does need the vanilla base script
          sources on the import path -- set them once in Settings &gt; Papyrus base imports. It refuses
          rather than guessing when a script it calls into is not on the roots, because a call's length
          depends on that script's optional parameters, so a failure naming PAP0050 or PAP0051 is
          usually a missing import root and not bad source.
        </p>
      )}
    </>
  );
}

export function PapyrusCompileFields({ papyrus, settings }: { papyrus: PapyrusHost | undefined; settings: PapyrusSettings }) {
  const { imports, setImports, flags, setFlags, engine, setEngine, compilerPath, setCompilerPath } = settings;
  const browseCompiler = async () => { if (papyrus) { const p = await papyrus.BrowseForFile('Select PapyrusCompiler.exe', 'PapyrusCompiler|PapyrusCompiler.exe|Executables|*.exe'); if (p) setCompilerPath(p); } };
  return (
    <>
      <label className="papyrus-field">
        <span>Extra import roots (F4SE + base added automatically)</span>
        <input value={imports} onChange={e => setImports(e.target.value)} placeholder="e.g. E:\…\SomeFramework\Scripts\Source" />
      </label>
      <label className="papyrus-field">
        <span>Flags file (default: Institute_Papyrus_Flags.flg)</span>
        <input value={flags} onChange={e => setFlags(e.target.value)} placeholder="Institute_Papyrus_Flags.flg" />
      </label>
      <label className="papyrus-field">
        <span>Engine</span>
        <select value={engine} onChange={e => setEngine(e.target.value as Engine)}>
          <option value="auto">Auto -- Creation Kit if installed, otherwise built in</option>
          <option value="builtin">Built in -- no PapyrusCompiler.exe needed</option>
          <option value="creationkit">Creation Kit -- PapyrusCompiler.exe</option>
        </select>
      </label>
      {engine !== 'builtin' && (
        <label className="papyrus-field">
          <span>Compiler path (default: CK compiler)</span>
          <div className="papyrus-input-row">
            <input value={compilerPath} onChange={e => setCompilerPath(e.target.value)} placeholder="(auto-detect)" />
            <button className="sidebar-action-btn" onClick={browseCompiler} disabled={!papyrus}>Exe…</button>
          </div>
        </label>
      )}
      <CompilerFlags settings={settings} />
    </>
  );
}

import { useEffect, useRef } from 'react';
import { getNif } from '../../core/backend';
import { errorText } from './papyrusPanelHelpers';

async function findPex(script: string): Promise<string> {
  const reply = await getNif()?.ResolveAsset?.(`Scripts/${script.replace(/:/g, '/')}.pex`, true, 1);
  const found = reply ? JSON.parse(reply) as { ExtractedTo?: string | null; error?: string } : null;
  if (found?.error) throw new Error(found.error);
  return found?.ExtractedTo ?? '';
}

export function useScriptPex(script: string | undefined, setSource: (value: string) => void, appendLog: (line: string) => void) {
  const log = useRef(appendLog);
  useEffect(() => { log.current = appendLog; });
  useEffect(() => {
    if (!script) return;
    let cancelled = false;
    findPex(script).then(
      path => {
        if (cancelled) return;
        if (path) setSource(path);
        else log.current(`✗ decompile -- no compiled script found for ${script}; choose the .pex by hand`);
      },
      e => { if (!cancelled) log.current(`✗ decompile ${script} -- ${errorText(e)}`); });
    return () => { cancelled = true; };
  }, [script, setSource]);
}

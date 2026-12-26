import { useEffect, useRef, useState } from 'react';
import type { PapyrusAnalyzeResult, PapyrusCheckResult, PapyrusHost } from '../../core/backend';
import { errorText, type Mode } from './papyrusPanelHelpers';

export type LiveCheck = PapyrusCheckResult & { text: string };

interface Source {
  papyrus: PapyrusHost | undefined;
  mode: Mode;
  buffer: string;
  bufferPath: string;
}

function useOutline({ papyrus, mode, buffer, bufferPath }: Source) {
  const [analysis, setAnalysis] = useState<PapyrusAnalyzeResult | null>(null);
  const [analyzing, setAnalyzing] = useState(false);

  useEffect(() => {
    if (mode !== 'analyze' || !papyrus) return;
    let cancelled = false;
    const timer = setTimeout(async () => {
      if (!buffer.trim()) { setAnalysis(null); return; }
      setAnalyzing(true);
      try {
        const json = await papyrus.Analyze(buffer, bufferPath);
        if (!cancelled) setAnalysis(JSON.parse(json) as PapyrusAnalyzeResult);
      } catch (e) {
        if (!cancelled) setAnalysis({ error: errorText(e) });
      } finally {
        if (!cancelled) setAnalyzing(false);
      }
    }, 300);
    return () => { cancelled = true; clearTimeout(timer); };
  }, [buffer, bufferPath, mode, papyrus]);

  return { analysis, analyzing };
}

function useLiveCheck({ papyrus, mode, buffer, bufferPath }: Source, imports: string) {
  const [liveCheck, setLiveCheck] = useState<LiveCheck | null>(null);
  const checkRevision = useRef(0);

  useEffect(() => {
    if (mode !== 'analyze' || !papyrus) return;
    let cancelled = false;
    const timer = setTimeout(async () => {
      const revision = ++checkRevision.current;
      if (!buffer.trim()) { setLiveCheck(null); return; }
      const reply = (check: PapyrusCheckResult) => {
        if (!cancelled && revision === checkRevision.current) setLiveCheck({ ...check, text: buffer });
      };
      try {
        const check = JSON.parse(await papyrus.CheckText(buffer, bufferPath, revision, imports)) as PapyrusCheckResult;
        if (check.revision === revision || check.error) reply(check);
      } catch (e) {
        reply({ error: errorText(e) });
      }
    }, 350);
    return () => { cancelled = true; clearTimeout(timer); };
  }, [buffer, bufferPath, mode, papyrus, imports]);

  return liveCheck;
}

export function usePapyrusAnalysis(source: Source, imports: string) {
  const outline = useOutline(source);
  const liveCheck = useLiveCheck(source, imports);
  return { ...outline, liveCheck };
}

export type PapyrusAnalysis = ReturnType<typeof usePapyrusAnalysis>;

import { useCallback, useLayoutEffect, useRef, useState } from 'react';
import type { DialogApi } from '../core/useDialogs';
import type { BpDiagnostic, BpDocument, BpNodeDef } from './graphModel';
import type { GraphAction } from './graphReducer';
import { autoLayout } from './layout';
import type { GraphHost, useGraphValidation } from './panelHooks';
import type { useNodeDefs } from './useGraphEdits';
import type { useSavedDoc } from './useSavedDoc';

type Graph = NonNullable<GraphHost>;
type Validation = ReturnType<typeof useGraphValidation>;

async function readGraph(
  graph: Graph, path: string, isScript: boolean,
  setStatus: (status: string) => void, setValidation: Validation['setValidation'],
): Promise<BpDocument | null> {
  const raw = isScript ? await graph.LoadScript(path) : await graph.LoadGraph(path);
  if (raw.startsWith('Error:')) { setStatus(raw); return null; }
  if (!isScript) return JSON.parse(raw) as BpDocument;

  const parsed = JSON.parse(raw) as
    { ok: boolean; document: BpDocument | null; diagnostics: BpDiagnostic[] };
  setValidation({ diagnostics: parsed.diagnostics });
  if (!parsed.ok || !parsed.document) {
    setStatus('Could not read that script into a graph. See the problems list.');
    return null;
  }
  return parsed.document;
}

async function collectDefs(nodes: ReturnType<typeof useNodeDefs>, doc: BpDocument) {
  const loaded: Record<string, BpNodeDef> = { ...nodes.defs };
  for (const node of doc.nodes) {
    const def = await nodes.signature(node.def);
    if (def) loaded[def.type] = def;
  }
  return loaded;
}

function positionScript(
  doc: BpDocument, defs: Record<string, BpNodeDef>, dispatch: (action: GraphAction) => void,
) {
  const positions = autoLayout(doc, defs);
  if (Object.keys(positions).length > 0) dispatch({ type: 'SET_POSITIONS', positions });
}

export function useGraphFiles({ graph, doc, dispatch, nodes, saved, validation, confirm, setStatus, showSourceMode }: {
  graph: GraphHost;
  doc: BpDocument;
  dispatch: (action: GraphAction) => void;
  nodes: ReturnType<typeof useNodeDefs>;
  saved: ReturnType<typeof useSavedDoc>;
  validation: Validation;
  confirm: DialogApi['confirm'];
  setStatus: (status: string) => void;
  showSourceMode: () => void;
}) {
  const [source, setSource] = useState('');
  const [busy, setBusy] = useState(false);
  const currentDoc = useRef(doc);
  useLayoutEffect(() => { currentDoc.current = doc; }, [doc]);

  const run = useCallback(async (work: () => Promise<void>) => {
    setBusy(true);
    try {
      await work();
    } catch (e) {
      setStatus('Error: ' + (e instanceof Error ? e.message : String(e)));
    } finally {
      setBusy(false);
    }
  }, [setStatus]);

  const showResult = (parsed: { source: string | null; diagnostics: BpDiagnostic[] }) => {
    setSource(parsed.source ?? '');
    validation.setValidation({ diagnostics: parsed.diagnostics });
    validation.setValidatedDoc(doc);
  };

  const showSource = () => run(async () => {
    if (!graph) return;
    const raw = await graph.CompileToSource(JSON.stringify(doc));
    if (raw.startsWith('Error:')) { setStatus(raw); return; }
    showResult(JSON.parse(raw));
    showSourceMode();
  });

  const compile = () => run(async () => {
    if (!graph) return;
    const raw = await graph.CompileToPex(JSON.stringify(doc), '');
    if (raw.startsWith('Error:')) { setStatus(raw); return; }
    const parsed = JSON.parse(raw) as
      { source: string | null; diagnostics: BpDiagnostic[]; ok: boolean; written?: string };
    showResult(parsed);
    const done = parsed.written ? `Compiled: ${parsed.written}` : 'Compiled. No .pex file was written.';
    setStatus(parsed.ok ? done : 'Did not compile. See the problems list.');
  });

  const save = () => run(async () => {
    if (!graph) return;
    const path = await graph.BrowseForGraph(true);
    if (!path) return;
    const result = await graph.SaveGraph(path, JSON.stringify(doc));
    if (result.startsWith('Error:')) { setStatus(result); return; }
    saved.markSaved(doc);
    setStatus('Saved.');
  });

  const open = () => run(async () => {
    if (!graph) return;
    const originalDoc = doc;
    const path = await graph.BrowseForScript();
    if (!path) return;
    if (saved.dirty && !await confirm({
      title: 'Discard unsaved changes?', danger: true, confirmLabel: 'Discard',
      message: 'Opening another graph replaces the current one and discards its unsaved changes.',
    })) return;

    const isScript = /\.(psc|pex)$/i.test(path);
    const next = await readGraph(graph, path, isScript, setStatus, validation.setValidation);
    if (!next) return;

    const loaded = await collectDefs(nodes, next);
    if (currentDoc.current !== originalDoc) {
      setStatus('Open cancelled because the graph changed.');
      return;
    }
    dispatch({ type: 'LOAD', doc: next });
    if (isScript) {
      positionScript(next, loaded, dispatch);
      setStatus(`Opened ${path.split(/[\\/]/).pop()} as a graph.`);
    } else {
      saved.markSaved(next);
      setStatus('Opened.');
    }
  });

  return { source, busy, showSource, compile, save, open };
}

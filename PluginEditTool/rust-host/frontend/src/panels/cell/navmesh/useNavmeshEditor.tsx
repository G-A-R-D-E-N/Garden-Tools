import { useCallback, useEffect, useRef, useState, type ReactNode } from 'react';
import { DEFAULT_GENERATE, isMasterNavmesh, type GenerateSettings, type NavmeshProblem } from './navmeshApi';
import NavmeshPanel from './NavmeshPanel';
import type { NavmeshController, NavTool } from './navmeshShared';
import { useNavmeshAnalysisCommands, useNavmeshEditCommands, useNavmeshMeshCommands } from './useNavmeshCommands';
import { useNavmeshDraft } from './useNavmeshDraft';
import { useNavmeshOverlay, useToggleShortcut, type NavmeshOverlayHandle } from './useNavmeshOverlay';
import { useNavmeshCellSync, useNavmeshLoad, useNavmeshRun, type NavmeshSection } from './useNavmeshSession';

export type { NavmeshController } from './navmeshShared';

export default function useNavmeshEditor(section: NavmeshSection) {
  const { cell, cellKey, patchPlugin, appendLog } = section;
  const [active, setActive] = useState(false);
  const [shown, setShown] = useState(false);
  const [tool, setTool] = useState<NavTool>('vertex');
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState('');
  const [problems, setProblems] = useState<NavmeshProblem[]>([]);
  const [settings, setSettings] = useState<GenerateSettings>(DEFAULT_GENERATE);
  const overlayRef = useRef<NavmeshOverlayHandle | null>(null);
  const draft = useNavmeshDraft({ active, shown, busy, tool });
  const { model, past, future, selection, dirty } = draft;

  const say = useCallback((text: string) => { setMessage(text); appendLog('• navmesh: ' + text); }, [appendLog]);
  const fail = useCallback((text: string) => { setMessage(text); appendLog('✗ navmesh: ' + text); }, [appendLog]);

  useEffect(() => { overlayRef.current?.refresh(); }, [active, shown, tool, model, selection]);
  useToggleShortcut(setActive);

  const load = useNavmeshLoad({ cell, cellKey, draft, fail, setProblems });
  const runner = useNavmeshRun({ section, draft, load, setBusy, say, fail });
  const { current, navmeshes } = load;
  const patchName = patchPlugin || runner.patch;
  const master = current !== null && (patchName === '' || isMasterNavmesh(current, patchName));
  useNavmeshCellSync({ active, shown, cellKey, draft, load, save: runner.save });

  const edits = useNavmeshEditCommands({ draft, busy, fail, setMessage, setTool });
  const meshes = useNavmeshMeshCommands({ cellKey, draft, load, runner, settings, master, fail });
  const analysis = useNavmeshAnalysisCommands({ cell, cellKey, draft, load, runner, say, fail, setProblems });
  const controller: NavmeshController = {
    active, tool, navmeshes, current, master, model, selection, dirty, busy, message, problems, settings,
    canUndo: past.length > 0, canRedo: future.length > 0,
    setActive, setTool, setSettings,
    readOnly: !!cell && typeof cell.CreateNavmesh !== 'function' && typeof cell.SetNavmeshGeometry !== 'function',
    ...edits, ...meshes, ...analysis,
  };
  const onSceneReady = useNavmeshOverlay({ controller, draft, fail, overlayRef });

  const panel: ReactNode = active ? <NavmeshPanel c={controller} /> : null;
  return { active, setShown, onSceneReady, panel, controller };
}

export function useSceneAttach<H>(first: (host: H) => () => void, second: (host: H) => () => void) {
  return useCallback((host: H) => {
    const detachFirst = first(host);
    const detachSecond = second(host);
    return () => { detachSecond(); detachFirst(); };
  }, [first, second]);
}

import { useRef, useState } from 'react';
import WorldSectionView from './WorldSectionView';
import { parseWorldProperties } from './cellValidate';
import { errorText } from '../../../core/errors';
import { callCellMethod } from '../patch/cellPatchTarget';
import type { CellHost, WorldPropertiesResult, WorldPropertyChanges } from '../../../core/backend';
import type { ConfirmRequest } from '../../../core/useDialogs';

type Section = {
  cell?: CellHost | null;
  appendLog: (line: string) => void;
  ensurePatch: () => Promise<string | null>;
  exclusive: (run: () => Promise<boolean>) => Promise<boolean>;
  mutate: (label: string, patch: string, from: string | null,
    act: (c: CellHost, sessionId: number | null) => Promise<string | null>, reloadRefs?: boolean) => Promise<string | null>;
  onWorldspace: (key: string | null) => void;
  confirm?: (req: ConfirmRequest) => Promise<boolean>;
};

export default function useWorldPropertiesSection({ cell, appendLog, ensurePatch, exclusive, mutate, onWorldspace, confirm }: Section) {
  const [properties, setProperties] = useState<WorldPropertiesResult | null>(null);
  const [settled, setSettled] = useState(false);
  const [regionReload, setRegionReload] = useState(0);
  const keyRef = useRef<string | null>(null);

  const load = async (world: string, live: () => boolean) => {
    if (!cell) return;
    try {
      const parsed = parseWorldProperties(await cell.GetWorldProperties(world));
      if (live()) {
        setProperties(parsed);
        keyRef.current = world;
      }
    } catch (e) {
      if (live()) {
        setProperties(null);
        keyRef.current = null;
        appendLog('✗ worldspace properties: ' + errorText(e));
      }
    }
  };

  const reset = () => {
    keyRef.current = null;
    setProperties(null);
    setSettled(false);
  };

  const reload = async (live: () => boolean) => {
    if (!keyRef.current) return;
    await load(keyRef.current, live);
    if (live()) setRegionReload(n => n + 1);
  };

  const loadFor = async (cellFormKey: string, live: () => boolean) => {
    if (!cell) return;
    try {
      const reply = JSON.parse(await cell.ResolveWorldspace(cellFormKey)) as { worldspaceFormKey?: string | null };
      if (!live()) return;
      onWorldspace(reply.worldspaceFormKey ?? null);
      if (reply.worldspaceFormKey) await load(reply.worldspaceFormKey, live);
      else setProperties(null);
    } catch (e) {
      if (live()) {
        onWorldspace(null);
        setProperties(null);
        keyRef.current = null;
        appendLog('✗ worldspace lookup: ' + errorText(e));
      }
    }
    if (live()) setSettled(true);
  };

  const edit = async (changes: WorldPropertyChanges): Promise<string | null> => {
    const worldKey = keyRef.current;
    if (!worldKey) return 'Load a cell in a worldspace first.';
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) {
        appendLog('x worldspace properties not saved -- no patch plugin chosen.');
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await mutate(`set worldspace ${Object.keys(changes).join(', ')}`, patch, null, async (c, sessionId) => {
        await callCellMethod(c, 'SetWorldProperties', [worldKey, patch, changes], sessionId);
        return null;
      }, false);
      return failure === null;
    });
    return failure;
  };

  const mutateRegion = async (label: string, act: (c: CellHost, patch: string, sessionId?: number | null) => Promise<unknown>,
    reloadView = false): Promise<string | null> => {
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) {
        appendLog(`x ${label} not saved -- no patch plugin chosen.`);
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await mutate(label, patch, null, async (c, sessionId) => {
        await act(c, patch, sessionId);
        return null;
      }, reloadView);
      return failure === null;
    });
    return failure;
  };

  const element = properties ? (
    <WorldSectionView
      properties={properties} cell={cell} confirm={confirm} ensurePatch={ensurePatch} appendLog={appendLog}
      regionReload={regionReload} onEdit={edit} mutateRegion={mutateRegion}
    />
  ) : null;
  return { loadFor, reload, reset, settled, element };
}

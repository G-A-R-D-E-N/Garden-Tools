import { useCallback, useEffect, useMemo, useRef, useState, type Dispatch, type SetStateAction } from 'react';
import LandscapePanel from './LandscapePanel';
import {
  LAND_CELL_SIZE, hexToColor, parseLandPaint, type LandPaintData, type LandscapeTexture, type QuadrantSlots,
} from './landModel';
import type { Brush, LandTool } from './landBrush';
import {
  LandscapeSession, type LandscapeCallbacks, type LandscapeChange, type LandscapeData, type LandscapeHost,
  type LandscapeSettings,
} from './landSession';
import { createLandTextureLoader, landTextureSources } from './landTextures';
import { errorText } from '../../../core/errors';
import { markWorldTerrainChanged } from '../viewport/cellTerrain';
import { callCellMethod } from '../patch/cellPatchTarget';
import type { CellHost, CellLandResult } from '../../../core/backend';

type Section = {
  cell?: CellHost | null;
  appendLog: (line: string) => void;
  ensurePatch: () => Promise<string | null>;
  exclusive: (run: () => Promise<boolean>) => Promise<boolean>;
  mutate: (label: string, patch: string, from: string | null,
    act: (c: CellHost, sessionId: number | null) => Promise<string | null>, reloadRefs?: boolean) => Promise<string | null>;
};

export type LandscapeAttach = (host: LandscapeHost) => () => void;

type LoadedPaint = { land: unknown; paint: LandPaintData };
type EditedLand = { land: unknown; heights: number[]; paint: LandPaintData | null };

function useLandPaint(cell: CellHost | null | undefined, land: CellLandResult | null, setNotice: Dispatch<SetStateAction<string | null>>) {
  const [loaded, setLoaded] = useState<LoadedPaint | null>(null);
  const cellKey = land?.cellFormKey ?? null;
  useEffect(() => {
    if (!cell || !cellKey || typeof cell.GetCellLandPaint !== 'function') return;
    let live = true;
    void Promise.resolve().then(() => cell.GetCellLandPaint(cellKey)).then(raw => {
      if (live) setLoaded({ land, paint: parseLandPaint(raw) });
    }).catch(error => {
      if (live) setNotice('Texture and colour data could not be read: ' + errorText(error));
    });
    return () => { live = false; };
  }, [cell, cellKey, land, setNotice]);
  return loaded;
}

function useLandData(land: CellLandResult | null, gridX: number | null | undefined, gridY: number | null | undefined,
  loaded: LoadedPaint | null, edited: EditedLand | null) {
  return useMemo<LandscapeData | null>(() => {
    if (!land || typeof gridX !== 'number' || typeof gridY !== 'number') return null;
    const mine = edited !== null && edited.land === land ? edited : null;
    const fresh = loaded !== null && loaded.land === land && loaded.paint.cellFormKey === land.cellFormKey ? loaded.paint : null;
    return {
      origin: { x: gridX * LAND_CELL_SIZE, y: gridY * LAND_CELL_SIZE },
      heights: mine?.heights ?? land.heights,
      paint: mine ? mine.paint : fresh,
    };
  }, [land, gridX, gridY, loaded, edited]);
}

function useLandTextureLoader(cell: CellHost | null | undefined) {
  const textureLoader = useMemo(() => createLandTextureLoader(landTextureSources(cell)), [cell]);
  useEffect(() => () => textureLoader.dispose(), [textureLoader]);
  const loaderRef = useRef(textureLoader);
  useEffect(() => { loaderRef.current = textureLoader; }, [textureLoader]);
  return loaderRef;
}

interface LandscapeSessionArgs {
  settings: { active: boolean; tool: LandTool; brush: Brush; texture: LandscapeTexture | null; color: string };
  data: LandscapeData | null;
  commit: LandscapeCallbacks['commit'];
  toggle: () => void;
  loaderRef: { readonly current: ReturnType<typeof createLandTextureLoader> };
  setSlots: Dispatch<SetStateAction<QuadrantSlots[]>>;
  setNotice: Dispatch<SetStateAction<string | null>>;
}

function useLandscapeSession({ settings, data, commit, toggle, loaderRef, setSlots, setNotice }: LandscapeSessionArgs) {
  const { active, tool, brush, texture, color } = settings;
  const sessionRef = useRef<LandscapeSession | null>(null);
  const dataRef = useRef<LandscapeData | null>(null);
  const settingsRef = useRef<LandscapeSettings>({ active, tool, brush, texture: null, color: [128, 128, 128] });
  const callsRef = useRef<{ commit: LandscapeCallbacks['commit']; toggle: () => void }>({
    commit: async () => 'Landscape editor is not ready.', toggle: () => {},
  });

  useEffect(() => {
    callsRef.current = { commit, toggle };
  });

  useEffect(() => {
    settingsRef.current = { active, tool, brush, texture: texture ? { key: texture.key, name: texture.name } : null, color: hexToColor(color) };
    sessionRef.current?.refresh();
  }, [active, tool, brush, texture, color]);

  useEffect(() => {
    dataRef.current = data;
    sessionRef.current?.setData(data);
  }, [data]);

  return useCallback<LandscapeAttach>(host => {
    const session = new LandscapeSession(host, {
      settings: () => settingsRef.current,
      commit: change => callsRef.current.commit(change),
      slots: setSlots,
      notify: setNotice,
      toggle: () => callsRef.current.toggle(),
      texture: key => loaderRef.current.load(key),
    });
    sessionRef.current = session;
    session.setData(dataRef.current);
    return () => {
      session.dispose();
      if (sessionRef.current === session) sessionRef.current = null;
    };
  }, [loaderRef, setSlots, setNotice]);
}

export default function useLandscapeEditor(
  { section, land, gridX, gridY, onActivate }: {
    section: Section;
    land: CellLandResult | null;
    gridX: number | null | undefined;
    gridY: number | null | undefined;
    onActivate: () => void;
  },
) {
  const { cell, appendLog, ensurePatch, exclusive, mutate } = section;
  const [active, setActive] = useState(false);
  const [tool, setTool] = useState<LandTool>('raise');
  const [brush, setBrush] = useState<Brush>({ radius: 512, falloff: 0.5, strength: 0.5 });
  const [color, setColor] = useState('#808080');
  const [texture, setTexture] = useState<LandscapeTexture | null>(null);
  const [edited, setEdited] = useState<EditedLand | null>(null);
  const [slots, setSlots] = useState<QuadrantSlots[]>([]);
  const [notice, setNotice] = useState<string | null>(null);

  const loaded = useLandPaint(cell, land, setNotice);
  const data = useLandData(land, gridX, gridY, loaded, edited);
  const loaderRef = useLandTextureLoader(cell);

  const commit = async (change: LandscapeChange): Promise<string | null> => {
    const cellFormKey = land?.cellFormKey;
    if (!cellFormKey) return 'Load a cell with terrain first.';
    let failure: string | null = 'Another edit is running.';
    await exclusive(async () => {
      const patch = await ensurePatch();
      if (!patch) {
        appendLog('x terrain not saved -- no patch plugin chosen.');
        failure = 'No patch plugin chosen.';
        return false;
      }
      failure = await mutate(change.kind === 'heights' ? 'sculpt terrain' : 'paint terrain', patch, null, async (c, sessionId) => {
        if (change.kind === 'heights') await callCellMethod(c, 'SetCellLand', [cellFormKey, patch, change.heights], sessionId);
        else await callCellMethod(c, 'SetCellLandPaint', [cellFormKey, patch, change.payload], sessionId);
        markWorldTerrainChanged();
        return null;
      }, false);
      return failure === null;
    });
    if (failure === null) {
      setNotice(null);
      setEdited(previous => {
        const same = previous !== null && previous.land === land;
        if (change.kind === 'heights') return { land, heights: change.heights, paint: same ? previous.paint : data?.paint ?? null };
        return { land, heights: same ? previous.heights : data?.heights ?? [], paint: change.paint };
      });
    }
    return failure;
  };

  const toggle = () => {
    const next = !active;
    if (next && typeof cell?.SetCellLand !== 'function') {
      appendLog('x terrain editing is not available in this host yet.');
      return;
    }
    setActive(next);
    if (next) onActivate();
  };

  const attach = useLandscapeSession({
    settings: { active, tool, brush, texture, color }, data, commit, toggle, loaderRef, setSlots, setNotice,
  });

  const element = data
    ? (
      <LandscapePanel
        active={active} onToggle={toggle} tool={tool} onTool={setTool} brush={brush} onBrush={setBrush}
        color={color} onColor={setColor} texture={texture} onTexture={setTexture}
        slots={slots} hasPaint={data.paint !== null} notice={notice}
      />
    )
    : null;

  return { attach, element, active };
}

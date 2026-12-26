import { useEffect, useRef, useState } from 'react';
import type { getLod, getNif } from '../../core/backend';
import type { NifGeo } from '../nif/nifGeo';
import {
  adoptGenerated, commitLedger, describeCandidates, describeGenerate, describeVerify, generateScopedTiles,
  generateTiles, generateWorldTiles, levelOptions, listCandidates, loadWorlds, parseProgress, planRebakes,
  previewTile, tileKey, verifyProblems, verifyTiles, verifyWorldTiles, type LodScopedProgress, type LodTilePlan,
} from './lodClient';
import type { lodFlags } from './lodFlags';
import type { useLodInputs, useLodResults, useLodRunner, useLodWorlds } from './useLodState';

export interface LodSession {
  lod: ReturnType<typeof getLod>;
  nif: ReturnType<typeof getNif>;
  inputs: ReturnType<typeof useLodInputs>;
  results: ReturnType<typeof useLodResults>;
  worlds: ReturnType<typeof useLodWorlds>;
  runner: ReturnType<typeof useLodRunner>;
  flags: ReturnType<typeof lodFlags>;
  tiles: LodTilePlan[];
}

export function useLodLookups({ lod, nif, inputs, results, worlds, runner, flags, tiles }: LodSession) {
  const { pluginPaths, dataDir, archivePaths, ledger } = inputs;
  const { setPlan, setReport, setGeo, setSelected, setCandidates, setPreviewPath, selected } = results;
  const { world, level, setWorlds, setWorld, setLevel } = worlds;
  const { run, appendLog, setBanner } = runner;

  const load = () =>
    !lod ? undefined : run('worlds', async () => {
      const found = await loadWorlds(pluginPaths, dataDir, archivePaths);
      setWorlds(found);
      const first = found.length > 0 ? found[0] : null;
      setWorld(first ? first.name : '');
      if (first) {
        const options = levelOptions(first);
        setLevel(options.length > 0 ? options[options.length - 1] : first.levelMin);
      }
      setPlan(null);
      setReport(null);
      setGeo(null);
      appendLog(`• ${found.length} worldspace(s) with LOD settings`);
      if (found.length === 0) {
        setBanner({ kind: 'error', text: 'No worldspace carries LOD settings in this load order.' });
      }
    });

  const makePlan = () =>
    !lod || !flags.canPlan ? undefined : run('plan', async () => {
      const version = results.version();
      const next = await planRebakes(pluginPaths, dataDir, archivePaths, ledger);
      if (version !== results.version()) return;
      setPlan(next);
      setReport(null);
      setSelected('');
      appendLog(`• planned ${next.plan.length} tile(s)`);
      if (next.plan.length === 0) setBanner({ kind: 'error', text: 'The planner found no tiles for this load order.' });
    });

  const preview = () =>
    !lod || !flags.canPreview ? undefined : run('preview', async () => {
      const tile = tiles.find(item => tileKey(item) === selected);
      if (!tile) return;
      const path = await previewTile(pluginPaths, dataDir, archivePaths, tile.world, tile.level, tile.x, tile.y,
                                     tile.kind === 'object');
      setPreviewPath(path);
      if (nif) {
        const parsed = JSON.parse(await nif.Geo(path)) as NifGeo & { error?: string };
        if (parsed.error) throw new Error(parsed.error);
        setGeo(parsed);
      }
      appendLog(`• previewed ${tile.kind} level ${tile.level} at ${tile.x},${tile.y}`);
    }, () => setGeo(null));

  const listObjectCandidates = () =>
    !lod || !flags.canCandidates ? undefined : run('candidates', async () => {
      const found = await listCandidates(pluginPaths, dataDir, archivePaths, world, level);
      setCandidates(found);
      setBanner({ kind: 'ok', text: describeCandidates(found) });
      appendLog(`• ${found.included} of ${found.referencesSeen} object(s) at level ${found.level}`);
    }, () => setCandidates(null));

  return { load, makePlan, preview, listObjectCandidates };
}

export function useLodBake({ lod, inputs, results, worlds, runner, flags }: LodSession) {
  const { pluginPaths, dataDir, archivePaths, saveLedger } = inputs;
  const { plan, setPlan, setReport } = results;
  const { world } = worlds;
  const { run, appendLog, setBanner } = runner;
  const { canDryRun, canWrite, canWriteWorld } = flags;

  const record = () =>
    !lod || !plan ? undefined : run('ledger', async () => {
      const merged = await commitLedger(plan.ledger, plan.commit);
      saveLedger(merged);
      setPlan({ plan: plan.plan.map(tile => ({ ...tile, rebuild: false })), ledger: merged, commit: '' });
      setBanner({ kind: 'ok', text: 'Recorded the baked tiles in the ledger.' });
      appendLog('✓ ledger updated');
    }, undefined, false);

  const generate = (apply: boolean) =>
    !lod || !plan || !canDryRun || (apply && !canWrite) ? undefined : run('generate', async () => {
      const result = await generateTiles(pluginPaths, dataDir, archivePaths, plan.ledger, apply);
      setReport(result.report);
      if (apply) {
        saveLedger(result.ledger);
        setPlan(adoptGenerated(plan, result));
      }
      setBanner({ kind: result.report.failed > 0 ? 'error' : 'ok', text: describeGenerate(result.report) });
      if (!apply) appendLog('• generate dry run');
      else if (result.report.failed > 0) appendLog(`✗ generate -- ${result.report.failed} tile(s) failed`);
      else appendLog('✓ generate applied');
    }, () => setReport(null));

  const generateForWorld = () =>
    !lod || !plan || !canWriteWorld ? undefined : run(`generate ${world}`, async () => {
      const result = await generateWorldTiles(pluginPaths, dataDir, archivePaths, world, plan.ledger, true);
      setReport(result.report);
      saveLedger(result.ledger);
      setPlan(adoptGenerated(plan, result));
      setBanner({ kind: result.report.failed > 0 ? 'error' : 'ok', text: describeGenerate(result.report) });
      appendLog(result.report.failed > 0 ? `✗ generate ${world} -- ${result.report.failed} tile(s) failed`
                                         : `✓ generate ${world}`);
    }, () => setReport(null));

  return { record, generate, generateForWorld };
}

export function useLodScopedGenerate({ lod, inputs, results, worlds, runner, flags }: LodSession) {
  const [scoped, setScoped] = useState<LodScopedProgress | null>(null);
  const [scopedRunning, setScopedRunning] = useState(false);
  const active = useRef(false);
  const pollRef = useRef<number | null>(null);

  useEffect(() => () => {
    active.current = false;
    if (pollRef.current !== null) window.clearInterval(pollRef.current);
  }, []);

  const generateLevel = async () => {
    const { pluginPaths, dataDir, archivePaths, saveLedger } = inputs;
    const { plan, setPlan, setReport } = results;
    const { world, level } = worlds;
    const { run, appendLog, setBanner } = runner;
    if (!lod || !plan || !flags.canWriteWorld) return;
    active.current = true;
    setScoped(null);
    setScopedRunning(true);
    const poll = window.setInterval(() => {
      void lod.Progress().then(text => {
        if (!active.current) return;
        const parsed = parseProgress(text);
        if (parsed.total > 0) setScoped(parsed);
      }).catch(() => undefined);
    }, 250);
    pollRef.current = poll;
    try {
      await run(`generate ${world} level ${level}`, async () => {
        const result = await generateScopedTiles(pluginPaths, dataDir, archivePaths, world, plan.ledger, true, level,
                                                 level);
        setReport(result.report);
        saveLedger(result.ledger);
        setPlan(adoptGenerated(plan, result));
        setBanner({ kind: result.report.failed > 0 ? 'error' : 'ok', text: describeGenerate(result.report) });
        appendLog(result.report.cancelled
          ? `• generate ${world} level ${level} cancelled`
          : `✓ generate ${world} level ${level}`);
      }, () => setReport(null));
    } finally {
      active.current = false;
      window.clearInterval(poll);
      if (pollRef.current === poll) pollRef.current = null;
      setScoped(null);
      setScopedRunning(false);
    }
  };

  const cancel = () => {
    try {
      void Promise.resolve(lod?.CancelScoped()).catch(() => undefined);
    } catch {
      return;
    }
  };

  return { scoped, scopedRunning, generateLevel, cancel };
}

export function useLodVerify({ lod, inputs, results, worlds, runner, flags }: LodSession) {
  const { pluginPaths, dataDir, archivePaths, ledger } = inputs;
  const { setVerify } = results;
  const { world } = worlds;
  const { run, appendLog, setBanner } = runner;

  return (scope: string) =>
    !lod || !flags.canVerify || (scope.length > 0 && world.length === 0) ? undefined
      : run(scope.length > 0 ? `verify ${scope}` : 'verify', async () => {
        const found = scope.length > 0
          ? await verifyWorldTiles(pluginPaths, dataDir, archivePaths, scope, ledger)
          : await verifyTiles(pluginPaths, dataDir, archivePaths, ledger);
        setVerify(found);
        const broken = verifyProblems(found).length + found.texturesMissing + found.texturesStale;
        setBanner({ kind: broken > 0 ? 'error' : 'ok', text: describeVerify(found) });
        appendLog(scope.length > 0 ? `• verified ${scope}: ${found.tiles.length} tile(s)`
                                   : `• verified ${found.tiles.length} tile(s)`);
      }, () => setVerify(null));
}

import { useEffect, useRef, useState } from 'react';
import { getNif } from '../../core/backend';
import { bridgeErrorText } from '../../core/errors';
import { parseGeoReply } from '../nif/sliderStudioClient';
import type { NifShapeGeo } from '../nif/nifGeo';
import './weaponHost';
import { useClipBatch } from './useClipBatch';
import { useClipSearch } from './useClipSearch';
import {
  assetClip, buildRequest, defaultOutput, DEFAULT_OPTIONS, pairedBase, parseReport, parseSheet, ZERO_OFFSET,
  type ClipFrame, type ClipRef, type ClipSearch, type ClipSourceFields, type RequestMode, type WeaponOptions,
  type SheetReply, type WeaponPaths, type WeaponReport, type WeaponTab,
} from './weaponModel';

const PREVIEW_DELAY_MS = 60;
const PLAY_STEP = 1 / 30;
const NO_PATHS: WeaponPaths = { weapon: '', attachment: '', skeleton: '', animation: '', body: '', baseClip: '' };

export interface LoadedScene {
  paths: WeaponPaths;
  weapon: NifShapeGeo[];
  attachment: NifShapeGeo[];
  body: NifShapeGeo[] | null;
}

const inputArgs = (p: WeaponPaths) => [p.weapon, p.attachment, p.skeleton, p.animation, p.body] as const;

const trimmedPaths = (p: WeaponPaths): WeaponPaths => ({
  weapon: p.weapon.trim(), attachment: p.attachment.trim(), skeleton: p.skeleton.trim(),
  animation: p.animation.trim(), body: p.body.trim(), baseClip: p.baseClip.trim(),
});

const usesGameData = (p: WeaponPaths) => [p.animation, p.baseClip].some(path => path.startsWith('asset:'));

function useContactSheet() {
  const [sheet, setSheet] = useState<SheetReply | null>(null);
  const [drawing, setDrawing] = useState(false);
  const [error, setError] = useState('');
  const run = useRef(0);

  const reset = () => {
    run.current += 1;
    setSheet(null);
    setDrawing(false);
    setError('');
  };

  const draw = async (call: () => Promise<string>) => {
    const mine = ++run.current;
    setDrawing(true);
    setError('');
    try {
      const reply = parseSheet(await call());
      if (mine === run.current) setSheet(reply);
    } catch (failure) {
      if (mine === run.current) setError(bridgeErrorText(failure));
    } finally {
      if (mine === run.current) setDrawing(false);
    }
  };

  return { sheet, drawing, error, draw, reset };
}

export function useWeaponFit() {
  const nif = getNif();
  const [tab, setTab] = useState<WeaponTab>('scope');
  const [paths, setPaths] = useState<WeaponPaths>(NO_PATHS);
  const [options, setOptions] = useState<WeaponOptions>(DEFAULT_OPTIONS);
  const [scene, setScene] = useState<LoadedScene | null>(null);
  const [report, setReport] = useState<WeaponReport | null>(null);
  const [proposal, setProposal] = useState<WeaponReport['proposal'] | null>(null);
  const [clipping, setClipping] = useState<{ frames: ClipFrame[]; bodyChecked: boolean; warnings: string[] } | null>(null);
  const [playing, setPlaying] = useState(false);
  const [busy, setBusy] = useState('');
  const [actionError, setActionError] = useState('');
  const [previewError, setPreviewError] = useState('');
  const [log, setLog] = useState('');
  const [output, setOutput] = useState('');
  const [overwrite, setOverwrite] = useState(false);
  const loadSeq = useRef(0);
  const previewSeq = useRef(0);
  const revision = useRef(0);
  const baseManual = useRef(false);
  const animationManual = useRef(false);
  const pathsRef = useRef(paths);
  useEffect(() => { pathsRef.current = paths; }, [paths]);
  const latest = useRef({ tab, animation: paths.animation });
  useEffect(() => {
    latest.current = { tab, animation: paths.animation };
  }, [tab, paths.animation]);
  const search = useClipSearch();
  const batch = useClipBatch();
  const contact = useContactSheet();
  const sources = scene && usesGameData(scene.paths) ? search.sources : '';

  const invalidateResults = () => {
    revision.current += 1;
    batch.reset();
    contact.reset();
    setClipping(null);
    setProposal(null);
    setLog('');
  };

  const update = (patch: Partial<WeaponOptions>) => {
    const timeOnly = Object.keys(patch).every(key => key === 'time');
    if (!timeOnly) invalidateResults();
    setOptions(current => ({ ...current, ...patch }));
  };

  const dropScene = () => {
    loadSeq.current += 1;
    previewSeq.current += 1;
    invalidateResults();
    setScene(null);
    setReport(null);
    setPlaying(false);
    setActionError('');
    setPreviewError('');
    setBusy('');
  };

  const setPath = (key: keyof WeaponPaths, value: string) => {
    dropScene();
    if (key === 'baseClip') baseManual.current = value !== '';
    if (key === 'animation') animationManual.current = value !== '';
    const dropsBase = key === 'animation' && !baseManual.current;
    setPaths(current => {
      const next = { ...current, [key]: value, ...(dropsBase ? { baseClip: '' } : {}) };
      pathsRef.current = next;
      return next;
    });
    if (key === 'weapon' || key === 'attachment') {
      setOptions(current => ({ ...current, offset: ZERO_OFFSET, parts: {}, connectPoint: null, target: '', time: 0 }));
      setOutput('');
    }
  };

  const chooseClip = (key: 'animation' | 'baseClip', value: string, found: ClipSearch | null = search.found, fromAuto = false) => {
    const change: Partial<WeaponPaths> = { [key]: value };
    if (key === 'baseClip') baseManual.current = value !== '';
    else {
      animationManual.current = !fromAuto && value !== '';
      if (!baseManual.current) change.baseClip = pairedBase(found, value);
    }
    if (key === 'baseClip') invalidateResults();
    else {
      revision.current += 1;
      setClipping(null);
      setLog('');
    }
    setPaths(current => {
      const next = { ...current, ...change };
      pathsRef.current = next;
      return next;
    });
    setScene(current => current && { ...current, paths: { ...current.paths, ...change } });
  };

  const findClips = async () => {
    const reply = await search.find();
    if (!reply) return;
    const pick = latest.current.tab === 'scope' ? reply.aim : reply.ready;
    if (!pick || animationManual.current) return;
    chooseClip('animation', assetClip(pick), reply, true);
  };

  const setSourceField = (key: keyof ClipSourceFields, value: string) => {
    invalidateResults();
    search.setField(key, value);
  };

  const changeTab = (next: WeaponTab) => {
    if (next === tab) return;
    invalidateResults();
    previewSeq.current += 1;
    setReport(null);
    setTab(next);
    setOutput('');
    setOptions(current => ({ ...current, offset: ZERO_OFFSET, parts: {}, connectPoint: null, target: '' }));
  };

  const browse = async (key: keyof WeaponPaths, title: string, filter: string) => {
    if (!nif) return;
    setActionError('');
    try {
      const chosen = await nif.BrowseForFile(title, filter);
      if (chosen) setPath(key, chosen);
    } catch (failure) {
      setActionError(bridgeErrorText(failure));
    }
  };

  const browseOutput = async () => {
    if (!nif) return;
    setActionError('');
    try {
      const chosen = await nif.BrowseForSave('Export NIF', 'NIF mesh (*.nif)|*.nif');
      if (chosen) setOutput(chosen);
    } catch (failure) {
      setActionError(bridgeErrorText(failure));
    }
  };

  const load = async () => {
    if (!nif) return;
    dropScene();
    const seq = loadSeq.current;
    const wanted = trimmedPaths(paths);
    setBusy('Loading meshes...');
    try {
      const shapes = async (path: string) => parseGeoReply(await nif.Geo(path)).shapes;
      const [weapon, attachment] = await Promise.all([shapes(wanted.weapon), shapes(wanted.attachment)]);
      let body: NifShapeGeo[] | null = null;
      if (wanted.body) {
        if (!nif.GeoSkinned) throw new Error('this host build cannot read a skinned body');
        body = parseGeoReply(await nif.GeoSkinned(wanted.body)).shapes;
      }
      if (seq !== loadSeq.current) return;
      const currentClips = trimmedPaths(pathsRef.current);
      setOptions(current => ({ ...current, time: 0 }));
      setScene({
        paths: { ...wanted, animation: currentClips.animation, baseClip: currentClips.baseClip },
        weapon, attachment, body,
      });
    } catch (failure) {
      if (seq === loadSeq.current) setActionError(bridgeErrorText(failure));
    } finally {
      if (seq === loadSeq.current) setBusy('');
    }
  };

  useEffect(() => {
    const host = getNif();
    if (!host?.WeaponReport || !scene) return;
    const seq = ++previewSeq.current;
    const timer = setTimeout(() => {
      host.WeaponReport!(...inputArgs(scene.paths), buildRequest(tab, options), scene.paths.baseClip, sources)
        .then(raw => {
          if (seq !== previewSeq.current) return;
          setReport(parseReport(raw));
          setPreviewError('');
        })
        .catch(failure => {
          if (seq !== previewSeq.current) return;
          setReport(null);
          setPlaying(false);
          setPreviewError(bridgeErrorText(failure));
        });
    }, PREVIEW_DELAY_MS);
    return () => clearTimeout(timer);
  }, [scene, tab, options, sources]);

  const duration = report?.rig?.animated ? report.rig.duration : 0;

  // Invariant: the next frame is asked for only after the previous one arrived, so playback cannot starve itself.
  useEffect(() => {
    if (!playing || duration <= 0) return;
    const timer = setTimeout(
      () => setOptions(current => ({ ...current, time: (current.time + PLAY_STEP) % duration })),
      PLAY_STEP * 1000,
    );
    return () => clearTimeout(timer);
  }, [playing, report, duration]);

  const ask = async (mode: RequestMode, label: string, apply: (reply: WeaponReport) => void) => {
    const host = getNif();
    if (!host?.WeaponReport || !scene) return;
    const started = revision.current;
    setBusy(label);
    setActionError('');
    try {
      const reply = parseReport(await host.WeaponReport(
        ...inputArgs(scene.paths), buildRequest(mode, options), scene.paths.baseClip, sources));
      if (started === revision.current) apply(reply);
    } catch (failure) {
      if (started === revision.current) setActionError(bridgeErrorText(failure));
    } finally {
      setBusy('');
    }
  };

  const propose = () => ask('propose', 'Proposing an alignment...', reply => {
    update({ offset: reply.offset ?? ZERO_OFFSET });
    setProposal(reply.proposal ?? null);
  });

  const checkClipping = () => ask('clipping', 'Checking for clipping...', reply => {
    setClipping({ frames: reply.frames ?? [], bodyChecked: !!reply.body_checked, warnings: reply.warnings ?? [] });
  });

  const checkAllClips = (clips: ClipRef[]) => {
    const host = getNif();
    if (!host?.WeaponReport || !scene) return;
    const request = buildRequest('clipping', options);
    void batch.start(clips, async clip => {
      const animation = assetClip(clip.path);
      const baseClip = baseManual.current ? scene.paths.baseClip : pairedBase(search.found, animation);
      const paths = { ...scene.paths, animation, baseClip };
      return parseReport(await host.WeaponReport!(...inputArgs(paths), request, paths.baseClip, search.sources));
    });
  };

  const target = output.trim() || (scene ? defaultOutput(scene.paths.attachment, tab) : '');

  const exportNif = async () => {
    const host = getNif();
    if (!host?.WeaponSave || !scene || !report?.source || !target) return;
    setBusy('Exporting...');
    setActionError('');
    setLog('');
    try {
      setLog(await host.WeaponSave(
        ...inputArgs(scene.paths), buildRequest(tab, options), target, report.source, overwrite,
        scene.paths.baseClip, sources));
    } catch (failure) {
      setActionError(bridgeErrorText(failure));
    } finally {
      setBusy('');
    }
  };

  const drawSheet = (png: string, replace: boolean) => {
    const host = getNif();
    if (!host?.WeaponSheet || !scene) return;
    const { weapon, attachment } = scene.paths;
    const request = buildRequest('fit', options);
    void contact.draw(() => host.WeaponSheet!(weapon, attachment, request, png, replace));
  };

  const error = actionError || previewError;

  return {
    unavailable: !nif, tab, changeTab, paths, setPath, browse, load, scene, options, update, report, proposal,
    clipping, playing, setPlaying, busy: busy || batch.progress, error, log, output: target, setOutput, browseOutput,
    overwrite, setOverwrite, propose, checkClipping, exportNif, search, findClips, setSourceField, chooseClip,
    batch, checkAllClips, contact, drawSheet,
  };
}

export type WeaponSession = ReturnType<typeof useWeaponFit>;

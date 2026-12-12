import { useEffect, useMemo, useRef, useState } from 'react';
import { ChevronDown, ChevronRight, Dices, RotateCcw, SlidersHorizontal, Undo2, X } from 'lucide-react';
import { getNif, type NifHost } from '../../core/backend';
import { errorText } from '../../core/errors';
import {
  NO_FILES, batchBuild, describeStudioReport, formatBox, listCategories, listPresets, listSliders, presetWeights,
  runConform, parseGeoReply, previewGeo, previewKey, runSliders, savePreset,
  type BatchReport, type ConformMode, type PresetSize, type SliderCategory, type SliderFiles, type SliderListing,
  type SliderPreset, type PreviewSide, type StudioReport, type StudioSlider,
} from './sliderStudioClient';
import {
  PERCENT, allWeights, changedFromDefault, clampPercent, defaultValues, editClock, filterPresets, groupSliders, loadSettings,
  parseGroupList, presetGroups, randomItem, setValue, sizesDiffer, storeSettings, valueOf, weightsFor,
  type StudioSettings, type ValueMap,
} from './sliderStudioModel';
import NifViewport from './NifViewport';
import type { NifGeo } from './nifGeo';
import '../papyrus/PapyrusPanel.css';
import './NifPanel.css';
import './SliderStudioPanel.css';

const NIF_OPEN = 'NIF mesh (*.nif)|*.nif|All files|*.*';
const NIF_SAVE = 'NIF mesh (*.nif)|*.nif';
const OSP_OPEN = 'Outfit Studio project (*.osp)|*.osp|All files|*.*';
const OSD_OPEN = 'Outfit Studio slider data (*.osd)|*.osd|All files|*.*';
const TRI_OPEN = 'Morph file (*.tri)|*.tri|All files|*.*';
const PRESET_OPEN = 'BodySlide slider presets (*.xml)|*.xml|All files|*.*';
const PRESET_SAVE = 'BodySlide slider presets (*.xml)|*.xml';
const PREVIEW_DELAY_MS = 250;
const UNDO_LIMIT = 60;
const UNDO_MERGE_MS = 800;
const EMPTY_LISTING: SliderListing = { shapes: [], sets: [], set: '', sliders: [] };

type Tab = 'sliders' | 'outfit' | 'batch';
const SIZE_LABEL: Record<PresetSize, string> = { small: 'Low', big: 'High' };

function PreviewTable({ report, title }: { report: StudioReport | null; title: string }) {
  if (report === null) return null;
  return (
    <table className="slider-studio-table" aria-label={title}>
      <thead>
        <tr><th>Shape</th><th>Moved</th><th>Largest move</th><th>UVs moved</th><th>Triangles zapped</th><th>Bounds after</th></tr>
      </thead>
      <tbody>
        {report.shapes.length === 0 ? <tr><td colSpan={6}>No vertex moves</td></tr> : null}
        {report.shapes.map(shape => (
          <tr key={shape.block}>
            <td>{shape.name}</td>
            <td>{shape.moved}</td>
            <td>{shape.maxMove.toFixed(3)}</td>
            <td>{shape.uvMoved}</td>
            <td>{shape.removedTriangles}</td>
            <td>{formatBox(shape.afterMin, shape.afterMax)}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

function sliderTag(slider: StudioSlider): string {
  if (!slider.usable) return 'not applied';
  return [slider.kind === 'morph' ? '' : slider.kind, slider.invert ? 'inverted' : '', slider.hidden ? 'hidden' : '']
    .filter(Boolean).join(', ');
}

const batchKey = (osp: string, set: string) => `${osp}::${set}`;

interface SliderRowProps {
  slider: StudioSlider;
  display: string;
  values: ValueMap;
  sizes: PresetSize[];
  disabled: boolean;
  onMove: (name: string, size: PresetSize, percent: number) => void;
  onReset: (slider: StudioSlider) => void;
}

function SliderRow({ slider, display, values, sizes, disabled, onMove, onReset }: SliderRowProps) {
  const tag = sliderTag(slider);
  const off = disabled || !slider.usable;
  const changed = changedFromDefault(slider, values);
  return (
    <li className={`slider-studio-row${changed ? ' changed' : ''}${slider.usable ? '' : ' unusable'}`}
        title={slider.usable ? `${slider.name}: moves ${slider.shapes.join(', ')}` : slider.refusal}>
      <span className="slider-studio-name">
        {display}
        {tag ? <span className="slider-studio-tag"> ({tag})</span> : null}
      </span>
      <span className="slider-studio-controls">
        {sizes.map(size => {
          const label = sizes.length > 1 ? ` ${SIZE_LABEL[size]}` : '';
          const value = valueOf(values, slider.name, size);
          return slider.kind === 'zap' ? (
            <label key={size} className="slider-studio-zap">
              <input type="checkbox" checked={value > 0} disabled={off} aria-label={`Zap ${display}${label}`}
                     onChange={e => onMove(slider.name, size, e.target.checked ? PERCENT : 0)} />
              {sizes.length > 1 ? SIZE_LABEL[size] : 'zap'}
            </label>
          ) : (
            <span key={size} className="slider-studio-pair">
              {sizes.length > 1 ? <span className="slider-studio-size">{SIZE_LABEL[size]}</span> : null}
              <input type="range" min={0} max={PERCENT} step={1} value={value} disabled={off}
                     aria-label={`Slider ${display}${label}`} onChange={e => onMove(slider.name, size, Number(e.target.value))} />
              <input type="number" className="nif-in slider-studio-num" min={0} max={PERCENT} step={1} value={value}
                     disabled={off} aria-label={`Value ${display}${label}`}
                     onChange={e => onMove(slider.name, size, Number(e.target.value))} />
            </span>
          );
        })}
      </span>
      <button className="slider-studio-reset" disabled={off || !changed} onClick={() => onReset(slider)}
              aria-label={`Reset ${display}`} title="Back to the .osp default"><RotateCcw size={12} /></button>
    </li>
  );
}

function BatchTable({ report, chosen, onToggle, disabled }: {
  report: BatchReport | null;
  chosen: ReadonlySet<string>;
  onToggle: (key: string) => void;
  disabled: boolean;
}) {
  if (report === null) return null;
  return (
    <table className="slider-studio-table" aria-label="Batch result">
      <thead>
        <tr><th>Build</th><th>Set</th><th>Output</th><th>Result</th></tr>
      </thead>
      <tbody>
        {report.sets.map(entry => {
          const key = batchKey(entry.osp, entry.set);
          return (
            <tr key={key}>
              <td>
                <input type="checkbox" checked={chosen.has(key)} disabled={disabled || !entry.ok}
                       aria-label={`Build ${entry.set}`} onChange={() => onToggle(key)} />
              </td>
              <td>{entry.set}</td>
              <td>{entry.output}</td>
              <td>{entry.ok ? `${entry.moved} vertices moved` : entry.error}</td>
            </tr>
          );
        })}
        {report.missingSets.map(set => <tr key={`missing:${set}`}><td /><td>{set}</td><td /><td>not in any .osp</td></tr>)}
      </tbody>
    </table>
  );
}

export default function SliderStudioPanel({ onClose }: { onClose: () => void }) {
  const nif = getNif();
  const [settings, setSettings] = useState<StudioSettings>(loadSettings);
  const [tab, setTab] = useState<Tab>('sliders');
  const [bodyPath, setBodyPath] = useState('');
  const [bodyBlock, setBodyBlock] = useState(-1);
  const [files, setFiles] = useState<SliderFiles>(NO_FILES);
  const [listing, setListing] = useState<SliderListing>(EMPTY_LISTING);
  const [values, setValues] = useState<ValueMap>({});
  const [history, setHistory] = useState<ValueMap[]>([]);
  const [previewSize, setPreviewSize] = useState<PresetSize>('big');
  const [query, setQuery] = useState('');
  const [showHidden, setShowHidden] = useState(false);
  const [changedOnly, setChangedOnly] = useState(false);
  const [collapsed, setCollapsed] = useState<ReadonlySet<string>>(new Set());
  const [categories, setCategories] = useState<SliderCategory[]>([]);
  const [bodyPreview, setBodyPreview] = useState<StudioReport | null>(null);
  const [outfitPath, setOutfitPath] = useState('');
  const [outfit, setOutfit] = useState<SliderListing>(EMPTY_LISTING);
  const [outfitBlocks, setOutfitBlocks] = useState<number[]>([]);
  const [mode, setMode] = useState<ConformMode>('push_out');
  const [offset, setOffset] = useState(0);
  const [maxDistance, setMaxDistance] = useState(0);
  const [fitPreview, setFitPreview] = useState<StudioReport | null>(null);
  const [bodyGeo, setBodyGeo] = useState<NifGeo | null>(null);
  const [slidGeo, setSlidGeo] = useState<NifGeo | null>(null);
  const [outfitGeo, setOutfitGeo] = useState<NifGeo | null>(null);
  const [fitGeo, setFitGeo] = useState<NifGeo | null>(null);
  const [hiddenShapes, setHiddenShapes] = useState<ReadonlySet<string>>(new Set());
  const [viewError, setViewError] = useState('');
  const [presets, setPresets] = useState<SliderPreset[]>([]);
  const [presetName, setPresetName] = useState('');
  const [presetQuery, setPresetQuery] = useState('');
  const [presetGroup, setPresetGroup] = useState('');
  const [saveAs, setSaveAs] = useState(false);
  const [newPresetName, setNewPresetName] = useState('');
  const [newPresetGroups, setNewPresetGroups] = useState('');
  const [replacePreset, setReplacePreset] = useState(false);
  const [batchOsps, setBatchOsps] = useState<string[]>([]);
  const [batchOverwrite, setBatchOverwrite] = useState(false);
  const [batchSize, setBatchSize] = useState<PresetSize>('big');
  const [batchReport, setBatchReport] = useState<BatchReport | null>(null);
  const [batchChosen, setBatchChosen] = useState<ReadonlySet<string>>(new Set());
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const previewSeq = useRef(0);
  const fitSeq = useRef(0);
  const previewTimer = useRef<ReturnType<typeof setTimeout> | undefined>(undefined);
  const lastEdit = useRef({ name: '', at: 0 });
  const restored = useRef(false);

  useEffect(() => () => clearTimeout(previewTimer.current), []);

  const dual = settings.dualSize;
  const sizes: PresetSize[] = dual ? ['small', 'big'] : ['big'];
  const shownSize: PresetSize = dual ? previewSize : 'big';

  const updateSettings = (change: Partial<StudioSettings>) => setSettings(current => {
    const next = { ...current, ...change };
    storeSettings(next);
    return next;
  });

  const shownBody = slidGeo ?? bodyGeo;
  const shownOutfit = fitGeo ?? outfitGeo;
  const drawn = useMemo(() => previewGeo(shownBody, shownOutfit, hiddenShapes), [shownBody, shownOutfit, hiddenShapes]);

  const groups = useMemo(
    () => groupSliders(listing.sliders, categories, { query, showHidden, changedOnly, values }),
    [listing.sliders, categories, query, showHidden, changedOnly, values],
  );
  const shownPresets = useMemo(
    () => filterPresets(presets, { query: presetQuery, group: presetGroup, set: files.set, hideOutfit: settings.hideOutfitPresets }),
    [presets, presetQuery, presetGroup, files.set, settings.hideOutfitPresets],
  );
  const knownGroups = useMemo(() => presetGroups(presets), [presets]);
  const currentPreset = presets.find(p => p.name === presetName);
  const hiddenCount = listing.sliders.filter(s => s.hidden).length;
  const changedCount = listing.sliders.filter(s => changedFromDefault(s, values)).length;

  const clearFit = () => {
    fitSeq.current += 1;
    setFitPreview(null);
    setFitGeo(null);
  };

  const loadGeometry = async (host: NifHost, path: string): Promise<NifGeo | null> => {
    try {
      const geo = parseGeoReply(await host.Geo(path));
      setViewError('');
      return geo;
    } catch (failure) {
      setViewError(errorText(failure));
      return null;
    }
  };

  const toggleIn = (set: ReadonlySet<string>, key: string): ReadonlySet<string> => {
    const next = new Set(set);
    if (!next.delete(key)) next.add(key);
    return next;
  };

  const guard = async (work: () => Promise<void>) => {
    setBusy(true);
    setError('');
    try {
      await work();
    } catch (failure) {
      setError(errorText(failure));
    } finally {
      setBusy(false);
    }
  };

  const showBodyPreview = (path: string, nextFiles: SliderFiles, sliders: StudioSlider[], nextValues: ValueMap,
                           size: PresetSize) => {
    clearTimeout(previewTimer.current);
    const seq = ++previewSeq.current;
    const weights = weightsFor(sliders, nextValues, size);
    if (!nif || path === '' || weights.length === 0) {
      setBodyPreview(null);
      setSlidGeo(null);
      return;
    }
    previewTimer.current = setTimeout(() => {
      runSliders(nif, path, '', nextFiles, weights, true).then(
        report => { if (seq === previewSeq.current) { setBodyPreview(report); setSlidGeo(report.geometry); setError(''); } },
        failure => { if (seq === previewSeq.current) { setBodyPreview(null); setSlidGeo(null); setError(errorText(failure)); } },
      );
    }, PREVIEW_DELAY_MS);
  };

  const applyValues = (next: ValueMap, remember: boolean) => {
    if (remember) setHistory(past => [...past.slice(-(UNDO_LIMIT - 1)), values]);
    setValues(next);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, next, shownSize);
  };

  const loadBody = (path: string, nextFiles: SliderFiles) => guard(async () => {
    if (!nif) return;
    const loaded = await listSliders(nif, path, nextFiles);
    const defaults = defaultValues(loaded.sliders);
    const kept: ValueMap = {};
    for (const slider of loaded.sliders) kept[slider.name] = values[slider.name] ?? defaults[slider.name];
    const geo = path === bodyPath ? bodyGeo : await loadGeometry(nif, path);
    const resolved = { ...nextFiles, set: nextFiles.set === '' ? loaded.set : nextFiles.set };
    setBodyGeo(geo);
    setBodyPath(path);
    setFiles(resolved);
    setListing(loaded);
    setValues(kept);
    setHistory([]);
    setBodyBlock(loaded.shapes.some(s => s.block === bodyBlock) ? bodyBlock : (loaded.shapes[0]?.block ?? -1));
    const usable = loaded.sliders.filter(s => s.usable).length;
    const hidden = loaded.sliders.filter(s => s.hidden).length;
    setNotice(`${loaded.shapes.length} shapes, ${usable} usable sliders${hidden > 0 ? `, ${hidden} hidden` : ''}`);
    clearFit();
    showBodyPreview(path, resolved, loaded.sliders, kept, shownSize);
  });

  const pick = async (title: string, filter: string) => (nif ? nif.BrowseForFile(title, filter) : '');

  const chooseBody = () => guard(async () => {
    const picked = await pick('Select the body NIF', NIF_OPEN);
    if (picked) await loadBody(picked, files);
  });

  const chooseFile = (key: 'osp' | 'osd' | 'tri', title: string, filter: string) => guard(async () => {
    const picked = await pick(title, filter);
    if (!picked || bodyPath === '') return;
    await loadBody(bodyPath, { ...files, [key]: picked, set: key === 'osp' ? '' : files.set });
  });

  const chooseSet = (set: string) => guard(async () => {
    if (bodyPath !== '') await loadBody(bodyPath, { ...files, set });
  });

  const moveSlider = (name: string, size: PresetSize, percent: number) => {
    const now = editClock();
    const remember = lastEdit.current.name !== `${name}:${size}` || now - lastEdit.current.at > UNDO_MERGE_MS;
    lastEdit.current = { name: `${name}:${size}`, at: now };
    applyValues(setValue(values, name, size, percent, !dual), remember);
  };

  const resetSlider = (slider: StudioSlider) => {
    lastEdit.current = { name: '', at: 0 };
    applyValues({ ...values, [slider.name]: defaultValues([slider])[slider.name] }, true);
  };

  const resetAll = (zero: boolean) => {
    lastEdit.current = { name: '', at: 0 };
    const next = defaultValues(listing.sliders);
    if (zero) for (const name of Object.keys(next)) next[name] = { small: 0, big: 0 };
    applyValues(next, true);
    setNotice(zero ? 'All sliders set to 0' : 'All sliders back to their .osp defaults');
  };

  const copySize = (from: PresetSize) => {
    const to: PresetSize = from === 'big' ? 'small' : 'big';
    const next: ValueMap = {};
    for (const [name, v] of Object.entries(values)) next[name] = { ...v, [to]: v[from] };
    lastEdit.current = { name: '', at: 0 };
    applyValues(next, true);
  };

  const undo = () => {
    const previous = history[history.length - 1];
    if (!previous) return;
    lastEdit.current = { name: '', at: 0 };
    setHistory(history.slice(0, -1));
    setValues(previous);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, previous, shownSize);
  };

  const switchDual = (on: boolean) => {
    updateSettings({ dualSize: on });
    if (!on) {
      setPreviewSize('big');
      if (sizesDiffer(values)) {
        const next: ValueMap = {};
        for (const [name, v] of Object.entries(values)) next[name] = { small: v.big, big: v.big };
        setHistory(past => [...past.slice(-(UNDO_LIMIT - 1)), values]);
        setValues(next);
        clearFit();
        showBodyPreview(bodyPath, files, listing.sliders, next, 'big');
        setNotice('Single size: every slider now uses its High value for both sizes');
        return;
      }
    }
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, values, on ? previewSize : 'big');
  };

  const choosePreviewSize = (size: PresetSize) => {
    setPreviewSize(size);
    clearFit();
    showBodyPreview(bodyPath, files, listing.sliders, values, size);
  };

  const readCategories = async (host: NifHost, path: string) => {
    const loaded = await listCategories(host, path);
    setCategories(loaded.categories);
    setCollapsed(new Set(loaded.categories.filter(c => c.hidden).map(c => c.name)));
    updateSettings({ categoryPath: path });
    const failed = loaded.failed.length > 0 ? `; could not read ${loaded.failed.map(f => f.file).join(', ')}` : '';
    setNotice(`${loaded.categories.length} slider categories from ${loaded.files.length} files${failed}`);
  };

  const readPresets = async (host: NifHost, path: string) => {
    const loaded = await listPresets(host, path);
    setPresets(loaded);
    setPresetName(name => (loaded.some(p => p.name === name) ? name : ''));
    updateSettings({ presetPath: path });
    setNotice(`${loaded.length} presets in ${path}`);
  };

  useEffect(() => {
    if (restored.current || !nif) return;
    restored.current = true;
    const { categoryPath, presetPath } = loadSettings();
    void (async () => {
      // A folder from the last session may be gone; the studio then starts without it instead of showing an error.
      if (categoryPath !== '') await readCategories(nif, categoryPath).catch(() => updateSettings({ categoryPath: '' }));
      if (presetPath !== '') await readPresets(nif, presetPath).catch(() => updateSettings({ presetPath: '' }));
    })();
    // Runs once, when the panel opens with a NIF bridge.
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [nif]);

  const chooseCategories = () => guard(async () => {
    const picked = nif ? await nif.BrowseForFolder('Select the BodySlide SliderCategories folder') : '';
    if (nif && picked) await readCategories(nif, picked);
  });

  const choosePresets = () => guard(async () => {
    const picked = await pick('Select a BodySlide slider preset file', PRESET_OPEN);
    if (nif && picked) await readPresets(nif, picked);
  });

  const applyPreset = (name: string) => guard(async () => {
    setPresetName(name);
    if (!nif || name === '' || bodyPath === '') return;
    const [small, big] = await Promise.all([
      presetWeights(nif, bodyPath, files, settings.presetPath, name, 'small'),
      presetWeights(nif, bodyPath, files, settings.presetPath, name, 'big'),
    ]);
    const next: ValueMap = defaultValues(listing.sliders);
    for (const w of small.weights) next[w.name] = { ...(next[w.name] ?? { small: 0, big: 0 }), small: clampPercent(w.weight * PERCENT) };
    for (const w of big.weights) next[w.name] = { ...(next[w.name] ?? { small: 0, big: 0 }), big: clampPercent(w.weight * PERCENT) };
    const split = !dual && sizesDiffer(next);
    if (!dual) for (const v of Object.values(next)) v.small = v.big;
    lastEdit.current = { name: '', at: 0 };
    applyValues(next, true);
    const left = [...big.unknown.map(n => `${n} (unknown)`), ...big.skipped.map(n => `${n} (moves no shape)`)];
    setNotice(`Loaded preset ${name}${left.length > 0 ? `; not applied: ${left.join(', ')}` : ''}${
      split ? '; it has different Low and High values, turn on Low and High to see both' : ''}`);
  });

  const randomPreset = () => {
    const pool = shownPresets.filter(p => p.name !== presetName);
    const chosen = randomItem(pool);
    if (chosen) void applyPreset(chosen.name);
  };

  const writePreset = (name: string, groups: string[] | null, overwrite: boolean) => guard(async () => {
    if (!nif) return;
    const target = settings.presetPath !== '' ? settings.presetPath : await nif.BrowseForSave('Save the preset to', PRESET_SAVE);
    if (!target) return;
    const saved = await savePreset(nif, {
      presetPath: target, name, set: files.set, groups, overwrite,
      small: allWeights(listing.sliders, values, dual ? 'small' : 'big'),
      big: allWeights(listing.sliders, values, 'big'),
    });
    await readPresets(nif, saved);
    setPresetName(name);
    setSaveAs(false);
    setNotice(`Saved preset ${name} to ${saved}`);
  });

  const addBatchOsp = () => guard(async () => {
    const picked = await pick('Add an Outfit Studio .osp project to the batch', OSP_OPEN);
    if (picked && !batchOsps.includes(picked)) setBatchOsps([...batchOsps, picked]);
    setBatchReport(null);
    setBatchChosen(new Set());
  });

  const chooseFolder = (title: string, key: 'shapeData' | 'dataDir') => guard(async () => {
    const picked = nif ? await nif.BrowseForFolder(title) : '';
    if (!picked) return;
    updateSettings({ [key]: picked });
    if (key === 'shapeData') {
      setBatchReport(null);
      setBatchChosen(new Set());
    }
  });

  const runBatch = (dryRun: boolean) => guard(async () => {
    if (!nif) return;
    const chosenSets = batchReport === null ? [] : batchReport.sets.filter(s => batchChosen.has(batchKey(s.osp, s.set))).map(s => batchKey(s.osp, s.set));
    if (!dryRun && batchReport !== null && chosenSets.length === 0) return;
    const report = await batchBuild(nif, {
      osps: batchOsps, sets: dryRun ? [] : [...new Set(chosenSets)], shapeData: settings.shapeData, dataDir: settings.dataDir,
      presetPath: presetName === '' ? '' : settings.presetPath, preset: presetName, size: dual ? batchSize : 'big',
      overwrite: batchOverwrite,
    }, dryRun);
    setBatchReport(report);
    if (dryRun || batchReport === null) setBatchChosen(new Set(report.sets.filter(s => s.ok).map(s => batchKey(s.osp, s.set))));
    setNotice(`${dryRun ? 'Previewed' : 'Built'} ${report.built} sets${report.failed > 0 ? `, ${report.failed} failed` : ''}`);
  });

  const chooseBatch = (which: 'all' | 'none' | 'invert') => {
    if (!batchReport) return;
    const keys = batchReport.sets.filter(s => s.ok).map(s => batchKey(s.osp, s.set));
    setBatchChosen(which === 'all' ? new Set(keys) : which === 'none' ? new Set() : new Set(keys.filter(k => !batchChosen.has(k))));
  };

  const saveBody = () => guard(async () => {
    if (!nif) return;
    const out = await nif.BrowseForSave('Save the slid body as', NIF_SAVE);
    if (!out) return;
    const report = await runSliders(nif, bodyPath, out, files, weightsFor(listing.sliders, values, shownSize), false);
    setNotice(describeStudioReport(report));
  });

  const chooseOutfit = () => guard(async () => {
    if (!nif) return;
    const picked = await pick('Select the outfit NIF', NIF_OPEN);
    if (!picked) return;
    const loaded = await listSliders(nif, picked, NO_FILES);
    setOutfitGeo(await loadGeometry(nif, picked));
    setOutfitPath(picked);
    setOutfit(loaded);
    setOutfitBlocks(loaded.shapes.map(s => s.block));
    clearFit();
    setNotice(`${loaded.shapes.length} outfit shapes`);
  });

  const toggleBlock = (block: number) => {
    setOutfitBlocks(blocks => (blocks.includes(block) ? blocks.filter(b => b !== block) : [...blocks, block]));
    clearFit();
  };

  const conformChoice = () => ({
    bodyPath, bodyBlock, blocks: outfitBlocks, mode, offset, maxDistance, files,
    weights: weightsFor(listing.sliders, values, shownSize),
  });

  const previewFit = () => guard(async () => {
    if (!nif) return;
    const seq = fitSeq.current;
    const report = await runConform(nif, outfitPath, '', conformChoice(), true);
    if (seq !== fitSeq.current) return;
    setFitPreview(report);
    setFitGeo(report.geometry);
  });

  const saveFit = () => guard(async () => {
    if (!nif) return;
    const out = await nif.BrowseForSave('Save the conformed outfit as', NIF_SAVE);
    if (!out) return;
    const seq = fitSeq.current;
    const report = await runConform(nif, outfitPath, out, conformChoice(), false);
    if (seq === fitSeq.current) setFitPreview(report);
    setNotice(describeStudioReport(report));
  });

  const shapeToggles = (side: PreviewSide, geo: NifGeo | null) => (geo?.shapes ?? []).map((shape, index) => {
    const key = previewKey(side, shape, index);
    return (
      <label key={key}>
        <input type="checkbox" checked={!hiddenShapes.has(key)} onChange={() => setHiddenShapes(h => toggleIn(h, key))}
               aria-label={`Show ${side} shape ${shape.name}`} />
        {` ${side}: ${shape.name}`}
      </label>
    );
  });

  const canFit = !busy && bodyPath !== '' && bodyBlock >= 0 && outfitPath !== '' && outfitBlocks.length > 0;
  const hasSliders = listing.sliders.length > 0;
  const slid = weightsFor(listing.sliders, values, shownSize).length > 0;
  const chosenCount = batchReport === null ? 0 : batchReport.sets.filter(s => batchChosen.has(batchKey(s.osp, s.set))).length;
  const batchReady = batchOsps.length > 0 && settings.shapeData !== '';

  const slidersTab = (
    <section className="slider-studio-pane" aria-label="Sliders">
      <div className="slider-studio-bar" aria-label="Presets">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void choosePresets()}
                title={settings.presetPath || 'Choose a BodySlide SliderPresets .xml file'}>Preset file</button>
        <input className="nif-in slider-studio-search" value={presetQuery} placeholder="Find preset" aria-label="Find preset"
               onChange={e => setPresetQuery(e.target.value)} disabled={presets.length === 0} />
        {knownGroups.length > 0 ? (
          <select className="nif-in" value={presetGroup} aria-label="Preset group" onChange={e => setPresetGroup(e.target.value)}>
            <option value="">All groups</option>
            {knownGroups.map(g => <option key={g} value={g}>{g}</option>)}
          </select>
        ) : null}
        <select className="nif-in slider-studio-presets" value={presetName} aria-label="Preset"
                disabled={busy || presets.length === 0 || bodyPath === ''} onChange={e => void applyPreset(e.target.value)}>
          <option value="">{presets.length === 0 ? 'no presets' : `${shownPresets.length} of ${presets.length} presets`}</option>
          {presetName !== '' && !shownPresets.some(p => p.name === presetName) ? <option value={presetName}>{presetName}</option> : null}
          {shownPresets.map(p => <option key={p.name} value={p.name}>{p.name}</option>)}
        </select>
        <button className="sidebar-action-btn" disabled={busy || bodyPath === '' || shownPresets.length < 2}
                onClick={randomPreset} aria-label="Random preset" title="Load a random preset from the list shown">
          <Dices size={13} />
        </button>
        <label className="nif-flabel" title="Hide presets meant for outfits, like refit, bikini or armor presets">
          <input type="checkbox" checked={settings.hideOutfitPresets}
                 onChange={e => updateSettings({ hideOutfitPresets: e.target.checked })} /> hide outfit presets
        </label>
        <button className="sidebar-action-btn" disabled={busy || !hasSliders || presetName === '' || settings.presetPath === ''}
                onClick={() => void writePreset(presetName, null, true)}
                title={currentPreset ? `Overwrite ${presetName}, keeping its groups` : 'Choose a preset first'}>Save</button>
        <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => {
          setSaveAs(open => !open);
          setNewPresetName(presetName);
          setNewPresetGroups(currentPreset?.groups.join(', ') ?? '');
        }}>Save as</button>
      </div>
      {saveAs ? (
        <div className="slider-studio-bar" aria-label="Save preset as">
          <input className="nif-in" value={newPresetName} placeholder="Preset name" aria-label="New preset name"
                 onChange={e => setNewPresetName(e.target.value)} />
          <input className="nif-in" value={newPresetGroups} placeholder="Groups, comma separated" aria-label="Preset groups"
                 onChange={e => setNewPresetGroups(e.target.value)} />
          <label className="nif-flabel">
            <input type="checkbox" checked={replacePreset} onChange={e => setReplacePreset(e.target.checked)} /> replace
          </label>
          <button className="sidebar-action-btn" disabled={busy || newPresetName.trim() === ''}
                  onClick={() => void writePreset(newPresetName.trim(), parseGroupList(newPresetGroups), replacePreset)}>
            Save preset
          </button>
          <span className="nif-flabel">{settings.presetPath || 'you will pick the file'}</span>
        </div>
      ) : null}
      <div className="slider-studio-bar" aria-label="Slider tools">
        <input className="nif-in slider-studio-search" value={query} placeholder="Filter sliders" aria-label="Filter sliders"
               onChange={e => setQuery(e.target.value)} />
        <label className="nif-flabel">
          <input type="checkbox" checked={changedOnly} onChange={e => setChangedOnly(e.target.checked)} /> changed ({changedCount})
        </label>
        {hiddenCount > 0 ? (
          <label className="nif-flabel">
            <input type="checkbox" checked={showHidden} onChange={e => setShowHidden(e.target.checked)} /> hidden ({hiddenCount})
          </label>
        ) : null}
        <label className="nif-flabel" title="Edit the Low and High body sizes apart, like BodySlide; off keeps both the same">
          <input type="checkbox" checked={dual} onChange={e => switchDual(e.target.checked)} /> Low and High
        </label>
        {dual ? (
          <>
            <select className="nif-in" value={previewSize} aria-label="Preview size"
                    onChange={e => choosePreviewSize(e.target.value === 'small' ? 'small' : 'big')}>
              <option value="big">Show High</option>
              <option value="small">Show Low</option>
            </select>
            <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => copySize('small')}>Low to High</button>
            <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => copySize('big')}>High to Low</button>
          </>
        ) : null}
        <span className="slider-studio-spacer" />
        <button className="sidebar-action-btn" disabled={busy || history.length === 0} onClick={undo} title="Undo the last slider change">
          <Undo2 size={13} /> Undo
        </button>
        <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => resetAll(false)}>Defaults</button>
        <button className="sidebar-action-btn" disabled={busy || !hasSliders} onClick={() => resetAll(true)}>Zero all</button>
      </div>
      <div className="slider-studio-list">
        {!hasSliders ? (
          <span className="nif-flabel">Choose a body NIF and its .osp (or .tri) to get sliders.</span>
        ) : groups.length === 0 ? (
          <span className="nif-flabel">No slider matches the filter.</span>
        ) : groups.map(group => {
          const closed = collapsed.has(group.name) && query === '';
          return (
            <div key={group.name} className="slider-studio-group">
              <button className="slider-studio-group-head" aria-expanded={!closed}
                      onClick={() => setCollapsed(c => toggleIn(c, group.name))}>
                {closed ? <ChevronRight size={13} /> : <ChevronDown size={13} />}
                {group.name}
                <span className="slider-studio-count">{group.sliders.length}</span>
              </button>
              {closed ? null : (
                <ul className="slider-studio-sliders">
                  {group.sliders.map(({ slider, display }) => (
                    <SliderRow key={`${slider.source}:${slider.name}`} slider={slider} display={display} values={values}
                               sizes={sizes} disabled={busy} onMove={moveSlider} onReset={resetSlider} />
                  ))}
                </ul>
              )}
            </div>
          );
        })}
      </div>
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseCategories()}
                title="BodySlide's SliderCategories folder groups and names the sliders">Slider categories</button>
        <span className="nif-flabel">{settings.categoryPath || 'no categories: sliders show in one list'}</span>
        <span className="slider-studio-spacer" />
        <button className="sidebar-action-btn" disabled={busy || bodyPath === '' || !slid} onClick={() => void saveBody()}>
          {dual ? `Save slid body (${SIZE_LABEL[shownSize]}) as new NIF` : 'Save slid body as new NIF'}
        </button>
      </div>
    </section>
  );

  const outfitTab = (
    <section className="slider-studio-pane" aria-label="Outfit">
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseOutfit()}>Choose outfit NIF</button>
        <span className="nif-flabel">{outfitPath || 'no outfit chosen'}</span>
      </div>
      <p className="nif-flabel">
        The outfit is fitted to the body as the sliders shape it{dual ? ` (${SIZE_LABEL[shownSize]} size)` : ''}.
      </p>
      <div className="slider-studio-bar">
        <select className="nif-in" value={bodyBlock} aria-label="Body shape" disabled={busy || listing.shapes.length === 0}
                onChange={e => { setBodyBlock(Number(e.target.value)); clearFit(); }}>
          {listing.shapes.map(s => <option key={s.block} value={s.block}>{s.name} (block {s.block})</option>)}
        </select>
        <select className="nif-in" value={mode} aria-label="Conform mode" disabled={busy}
                onChange={e => { setMode(e.target.value === 'snap' ? 'snap' : 'push_out'); clearFit(); }}>
          <option value="push_out">Push out</option>
          <option value="snap">Snap</option>
        </select>
        <label className="nif-flabel">offset
          <input className="nif-in nif-num" type="number" step={0.05} value={offset} aria-label="Offset"
                 title="Distance kept from the body surface" onChange={e => { setOffset(Number(e.target.value)); clearFit(); }} />
        </label>
        <label className="nif-flabel">max distance
          <input className="nif-in nif-num" type="number" min={0} step={0.5} value={maxDistance} aria-label="Max distance"
                 title="0 means no limit" onChange={e => { setMaxDistance(Math.max(0, Number(e.target.value))); clearFit(); }} />
        </label>
      </div>
      <ul className="slider-studio-shapes">
        {outfit.shapes.map(s => (
          <li key={s.block}>
            <label>
              <input type="checkbox" checked={outfitBlocks.includes(s.block)} disabled={busy}
                     onChange={() => toggleBlock(s.block)} /> {s.name} ({s.vertices} vertices)
            </label>
          </li>
        ))}
      </ul>
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!canFit} onClick={() => void previewFit()}>Preview conform</button>
        <button className="sidebar-action-btn" disabled={!canFit} onClick={() => void saveFit()}>Conform and save as new NIF</button>
      </div>
      <PreviewTable report={fitPreview} title="Conform preview" />
    </section>
  );

  const batchTab = (
    <section className="slider-studio-pane" aria-label="Batch build">
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void addBatchOsp()}>Add .osp</button>
        <button className="sidebar-action-btn" disabled={!nif || busy}
                onClick={() => void chooseFolder('Select the BodySlide ShapeData folder', 'shapeData')}>ShapeData folder</button>
        <button className="sidebar-action-btn" disabled={!nif || busy}
                onClick={() => void chooseFolder('Select the Data folder to build into', 'dataDir')}>Data folder</button>
        <label className="nif-flabel">
          <input type="checkbox" checked={batchOverwrite} onChange={e => setBatchOverwrite(e.target.checked)} /> replace built NIFs
        </label>
        {dual ? (
          <select className="nif-in" value={batchSize} aria-label="Build size"
                  onChange={e => setBatchSize(e.target.value === 'small' ? 'small' : 'big')}>
            <option value="big">Build High</option>
            <option value="small">Build Low</option>
          </select>
        ) : null}
      </div>
      <ul className="slider-studio-shapes">
        {batchOsps.map(osp => (
          <li key={osp}>
            {osp} <button className="sidebar-action-btn" disabled={busy} aria-label={`Remove ${osp}`}
                          onClick={() => { setBatchOsps(batchOsps.filter(o => o !== osp)); setBatchReport(null); setBatchChosen(new Set()); }}>Remove</button>
          </li>
        ))}
      </ul>
      <span className="nif-flabel">
        {`ShapeData: ${settings.shapeData || 'not chosen'}  |  Data: ${settings.dataDir || 'not chosen'}  |  Preset: ${
          presetName || '.osp defaults'}${presetName && dual ? ` (${SIZE_LABEL[batchSize]})` : ''}`}
      </span>
      {presetName !== '' ? (
        <span className="nif-flabel">The batch reads the preset as saved in its file; save first to build slider changes.</span>
      ) : null}
      <div className="slider-studio-bar">
        <button className="sidebar-action-btn" disabled={busy || !batchReady} onClick={() => void runBatch(true)}>Preview batch</button>
        {batchReport !== null ? (
          <>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('all')}>All</button>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('none')}>None</button>
            <button className="sidebar-action-btn" disabled={busy} onClick={() => chooseBatch('invert')}>Invert</button>
            <button className="sidebar-action-btn" disabled={busy || !batchReady || settings.dataDir === '' || chosenCount === 0}
                    onClick={() => void runBatch(false)}>{`Build ${chosenCount} chosen`}</button>
          </>
        ) : (
          <button className="sidebar-action-btn" disabled={busy || !batchReady || settings.dataDir === ''}
                  onClick={() => void runBatch(false)}>Build all</button>
        )}
      </div>
      <BatchTable report={batchReport} chosen={batchChosen} disabled={busy}
                  onToggle={key => setBatchChosen(c => toggleIn(c, key))} />
    </section>
  );

  return (
    <div className="papyrus-overlay">
      <div className="papyrus-modal glass-panel slider-studio">
        <div className="papyrus-header">
          <span className="papyrus-title"><SlidersHorizontal size={16} /> Slider Studio</span>
          <div className="papyrus-modes" role="tablist" aria-label="Slider Studio parts">
            {([['sliders', 'Body sliders'], ['outfit', 'Outfit conform'], ['batch', 'Batch build']] as const).map(([id, label]) => (
              <button key={id} role="tab" aria-selected={tab === id} className={`papyrus-mode${tab === id ? ' active' : ''}`}
                      onClick={() => setTab(id)}>{label}</button>
            ))}
          </div>
          <button className="papyrus-close" onClick={onClose} title="Close"><X size={16} /></button>
        </div>
        {!nif ? <div className="papyrus-warn">NIF bridge not available -- run the desktop app (not the browser dev server).</div> : null}
        <div className="slider-studio-files" aria-label="Body">
          <button className="sidebar-action-btn" disabled={!nif || busy} onClick={() => void chooseBody()}>Choose body NIF</button>
          <span className="nif-flabel slider-studio-path" title={bodyPath}>{bodyPath || 'no body chosen'}</span>
          <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.osp || 'no .osp chosen'}
                  onClick={() => void chooseFile('osp', 'Select the Outfit Studio .osp project', OSP_OPEN)}>.osp</button>
          <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.osd || 'no .osd chosen'}
                  onClick={() => void chooseFile('osd', 'Select the Outfit Studio .osd slider data', OSD_OPEN)}>.osd</button>
          <button className="sidebar-action-btn" disabled={bodyPath === '' || busy} title={files.tri || 'no .tri chosen'}
                  onClick={() => void chooseFile('tri', 'Select the .tri morph file', TRI_OPEN)}>.tri</button>
          {listing.sets.length > 1 ? (
            <select className="nif-in" value={files.set} aria-label="Slider set" disabled={busy}
                    onChange={e => void chooseSet(e.target.value)}>
              {listing.sets.map(set => <option key={set} value={set}>{set}</option>)}
            </select>
          ) : null}
          <span className="nif-flabel slider-studio-path">
            {[files.osp, files.osd, files.tri].filter(Boolean).join('  |  ') || 'no slider files chosen'}
          </span>
        </div>
        <div className="slider-studio-body">
          <div className="slider-studio-main">
            {tab === 'sliders' ? slidersTab : tab === 'outfit' ? outfitTab : batchTab}
          </div>
          <section className="slider-studio-view" aria-label="3D preview">
            {viewError ? <div className="papyrus-warn" role="alert">3D view: {viewError}</div> : null}
            {drawn ? (
              <div className="slider-studio-viewport">
                <NifViewport data={drawn} wireframe={false} textured={false} keepView />
              </div>
            ) : <span className="nif-flabel slider-studio-empty">Nothing to draw yet: choose a body NIF or an outfit NIF.</span>}
            <div className="slider-studio-toggles">
              {shapeToggles('body', shownBody)}
              {shapeToggles('outfit', shownOutfit)}
            </div>
            <PreviewTable report={bodyPreview} title="Body preview" />
          </section>
        </div>
        <div className="slider-studio-status">
          {error ? <div className="papyrus-warn" role="alert">{error}</div> : null}
          {notice ? <div className="nif-flabel" role="status">{notice}</div> : null}
        </div>
      </div>
    </div>
  );
}

import { useEffect, useId, useState, useRef } from 'react';
import { FolderOpen } from 'lucide-react';
import type {
  ArchiveHost, GradientStyle, ImageFormat, ImageToolsHost, PaletteRequest, PaletteResult, PaletteVariantSpec, PaletteZoneEdit,
} from '../../core/backend';
import { holdUnsaved } from '../../core/unsavedWork';
import { useImageTask, useStored } from './imageToolsHooks';
import { Check, ErrorBanner, PathRow } from './ImageFields';
import ArchiveRow from './ArchiveRow';
import { DDS_DIALOG_FILTER, formatLabel, GRADIENT_STYLES, IMAGE_DIALOG_FILTER, PALETTE_FORMATS } from './imageToolsModel';
import PalettePreview from './PalettePreview';
import PaletteVariants from './PaletteVariants';
import {
  GRADIENT_WIDTHS, MAX_ZONES, paletteFormValid, paletteRequest, strokeEdits, ZONE_COLOURS, type Point,
} from './paletteModel';

interface Shown {
  result: PaletteResult;
  key: string;
}

export default function PaletteTab({ host, files }: { host?: ImageToolsHost; files?: ArchiveHost }) {
  const [input, setInput] = useStored('palette.input');
  const [remap, setRemap] = useStored('palette.remap');
  const [gradient, setGradient] = useStored('palette.gradient');
  const [zones, setZones] = useStored('palette.zones', '4');
  const [merge, setMerge] = useStored('palette.merge', '0');
  const [gradientWidth, setGradientWidth] = useStored('palette.gradientWidth', '256');
  const [rowHeight, setRowHeight] = useStored('palette.rowHeight', '4');
  const [archive, setArchive] = useStored('palette.archive');
  const [style, setStyle] = useStored('palette.style', 'shaded');
  const [remapFormat, setRemapFormat] = useStored('palette.remapFormat', 'rgba8');
  const [gradientFormat, setGradientFormat] = useStored('palette.gradientFormat', 'rgba8');
  const entriesId = useId();
  const [manual, setManual] = useState(false);
  const [overwrite, setOverwrite] = useState(false);
  const [op, setOp] = useState<PaletteZoneEdit['op']>('brush');
  const [zone, setZone] = useState(1);
  const [radius, setRadius] = useState(4);
  const [tolerance, setTolerance] = useState(10);
  const [strokes, setStrokes] = useState<PaletteZoneEdit[][]>([]);
  const [variants, setVariants] = useState<PaletteVariantSpec[]>([]);
  const [shown, setShown] = useState<Shown | null>(null);
  const preview = useImageTask<PaletteResult>();
  const save = useImageTask<PaletteResult>();
  const [savedEdits, setSavedEdits] = useState('');
  const edits = JSON.stringify([archive, input, strokes, variants]);
  const dirty = (strokes.length > 0 || variants.length > 0) && edits !== savedEdits;
  useEffect(() => (dirty ? holdUnsaved('image-tools', 'palette edits') : undefined), [dirty]);

  const fromArchive = archive.trim() !== '';
  const form = {
    input, archive, manual, zones, merge, gradientWidth, rowHeight,
    style: style as GradientStyle,
    remapFormat: remapFormat as ImageFormat,
    gradientFormat: gradientFormat as ImageFormat,
  };
  const request = paletteRequest(form, strokes, variants);
  const ready = !!host?.Palette && paletteFormValid(form);
  const stale = shown !== null && shown.key !== JSON.stringify(request);
  const canSave = ready && !save.busy && remap.trim() !== '' && gradient.trim() !== '';

  const sourceGeneration = useRef(0);
  const resetSave = () => { if (!save.busy) save.reset(); };

  const show = async (next: PaletteRequest) => {
    if (!host?.Palette) return;
    resetSave();
    const result = await preview.run(() => host.Palette(next));
    if (result) setShown({ result, key: JSON.stringify(next) });
  };

  const changeStrokes = (next: PaletteZoneEdit[][]) => {
    setStrokes(next);
    if (ready) void show(paletteRequest(form, next, variants));
  };

  const addStroke = (points: Point[]) => {
    const brush = { op, zone, radius: radius / 100, tolerance: tolerance / 100 };
    changeStrokes([...strokes, strokeEdits(brush, points)]);
  };

  const discardPreview = () => {
    setStrokes([]);
    setShown(null);
    preview.reset();
    resetSave();
    sourceGeneration.current += 1;
  };
  const changeInput = (path: string) => {
    setInput(path);
    discardPreview();
  };
  const changeArchive = (path: string) => {
    setArchive(path);
    discardPreview();
  };

  const saveTextures = async () => {
    if (!host?.Palette || !canSave) return;
    const generation = sourceGeneration.current;
    const written = await save.run(() => host.Palette({
      ...request, write: true, overwrite, output_remap: remap.trim(), output_gradient: gradient.trim(),
    }));
    if (!written) return;
    if (generation === sourceGeneration.current) {
      setShown({ result: written, key: JSON.stringify(request) });
      setSavedEdits(edits);
    }
  };

  const browseInput = async () => {
    const path = await files?.BrowseForFile('Select the source texture', IMAGE_DIALOG_FILTER);
    if (path) changeInput(path);
  };
  const browseOutput = async (title: string, apply: (path: string) => void) => {
    const path = await files?.BrowseForSave(title, DDS_DIALOG_FILTER);
    if (path) apply(path);
  };

  return (
    <>
      <ArchiveRow host={host} files={files} archive={archive} onArchive={changeArchive} entriesId={entriesId} />
      <PathRow label="Source texture" value={input} onChange={changeInput} list={entriesId}
        placeholder={fromArchive ? 'Entry path inside the archive…' : 'Diffuse .dds or .png to turn into a palette swap…'}>
        {!fromArchive && <button className="sidebar-action-btn" onClick={browseInput}><FolderOpen size={13} /> Source…</button>}
      </PathRow>
      <div className="archive-toolbar">
        <label>Zones{' '}
          <select value={manual ? 'manual' : 'auto'} onChange={e => setManual(e.target.value === 'manual')}>
            <option value="auto">Find automatically</option>
            <option value="manual">Paint by hand</option>
          </select>
        </label>
        <label>Zone count{' '}
          <input className="image-tools-number" value={zones} onChange={e => setZones(e.target.value)} disabled={manual} inputMode="numeric" />
        </label>
        <label>Merge similar{' '}
          <input className="image-tools-number" value={merge} onChange={e => setMerge(e.target.value)} disabled={manual}
            title="0 keeps every zone; larger values join zones with close colours (0 to 1)" inputMode="decimal" />
        </label>
        <label>Shading{' '}
          <select aria-label="Shading" value={style} onChange={e => setStyle(e.target.value)}>
            {GRADIENT_STYLES.map(({ id, label }) => <option key={id} value={id}>{label}</option>)}
          </select>
        </label>
        <label>Palette width{' '}
          <select value={gradientWidth} onChange={e => setGradientWidth(e.target.value)}>
            {GRADIENT_WIDTHS.map(width => <option key={width} value={width}>{width}</option>)}
          </select>
        </label>
        <label>Row height{' '}
          <input className="image-tools-number" value={rowHeight} onChange={e => setRowHeight(e.target.value)} inputMode="numeric" />
        </label>
        <button className="papyrus-run" onClick={() => show(request)} disabled={!ready || preview.busy}>
          {preview.busy ? 'Working…' : 'Preview'}
        </button>
      </div>
      {(shown !== null || strokes.length > 0) && (
        <div className="archive-toolbar">
          <label>Tool{' '}
            <select value={op} onChange={e => setOp(e.target.value as PaletteZoneEdit['op'])}>
              <option value="brush">Brush</option>
              <option value="flood">Fill similar</option>
              <option value="erase">Erase</option>
            </select>
          </label>
          <label>Paint zone{' '}
            <select value={zone} onChange={e => setZone(Number(e.target.value))} disabled={op === 'erase'}>
              {Array.from({ length: MAX_ZONES }, (_, id) => <option key={id} value={id}>{id}</option>)}
            </select>
          </label>
          <span className="image-tools-swatch" style={{ background: ZONE_COLOURS[zone] }} />
          <label>Brush size{' '}
            <input type="range" min={1} max={25} value={radius} onChange={e => setRadius(Number(e.target.value))} disabled={op === 'flood'} />
          </label>
          <label>Fill tolerance{' '}
            <input type="range" min={0} max={100} value={tolerance} onChange={e => setTolerance(Number(e.target.value))} disabled={op !== 'flood'} />
          </label>
          <button className="sidebar-action-btn" onClick={() => changeStrokes(strokes.slice(0, -1))} disabled={strokes.length === 0}>Undo</button>
          <button className="sidebar-action-btn" onClick={() => changeStrokes([])} disabled={strokes.length === 0}>Clear painting</button>
        </div>
      )}
      <div className="archive-body">
        <ErrorBanner error={preview.error} />
        {stale && <div className="archive-meta">Settings changed: press Preview to see them.</div>}
        {shown === null && !preview.error && (
          <div className="nif-view-empty">Pick a texture and press Preview. Then paint on the previews to adjust its zones.</div>
        )}
        {shown && (
          <PalettePreview result={shown.result} radius={radius / 100} single={op === 'flood'} onStroke={addStroke} />
        )}
        <PaletteVariants zones={shown?.result.zones ?? []} variants={variants} onChange={setVariants} />
        <PathRow label="Remap texture output" value={remap} onChange={setRemap} placeholder="Greyscale diffuse output .dds…">
          <button className="sidebar-action-btn" onClick={() => browseOutput('Save the greyscale diffuse as', setRemap)}>Save as…</button>
        </PathRow>
        <PathRow label="Palette texture output" value={gradient} onChange={setGradient} placeholder="Palette (gradient) output .dds…">
          <button className="sidebar-action-btn" onClick={() => browseOutput('Save the palette texture as', setGradient)}>Save as…</button>
        </PathRow>
        <div className="archive-toolbar">
          <label>Remap format{' '}
            <select aria-label="Remap format" value={remapFormat} onChange={e => setRemapFormat(e.target.value)}
              title="RGBA8 is lossless; block formats can shift the greyscale values the palette is looked up with">
              {PALETTE_FORMATS.map(format => <option key={format} value={format}>{formatLabel(format)}</option>)}
            </select>
          </label>
          <label>Palette format{' '}
            <select aria-label="Palette format" value={gradientFormat} onChange={e => setGradientFormat(e.target.value)}>
              {PALETTE_FORMATS.map(format => <option key={format} value={format}>{formatLabel(format)}</option>)}
            </select>
          </label>
          <Check label="Replace existing textures" checked={overwrite} onChange={setOverwrite} />
          <button className="papyrus-run" onClick={saveTextures} disabled={!canSave}>{save.busy ? 'Saving…' : 'Save textures'}</button>
        </div>
        <ErrorBanner error={save.error} />
        {save.result?.remapPath && (
          <div className="papyrus-banner ok">
            <span className="image-tools-banner-text">
              Saved {save.result.remapPath} ({save.result.remap_format}) and {save.result.gradientPath} ({save.result.gradient_format}).
              In the material, use the first as the diffuse, the second as the greyscale texture, turn on grayscale to palette colour
              and set the palette scale of the variant you want.
            </span>
          </div>
        )}
      </div>
    </>
  );
}

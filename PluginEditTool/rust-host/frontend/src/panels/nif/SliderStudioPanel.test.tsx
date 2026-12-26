import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { NifHost } from '../../core/backend';
import type { NifGeo } from './nifGeo';
import SliderStudioPanel from './SliderStudioPanel';
import {
  NO_FILES, batchBuild, describeStudioReport, formatBox, listCategories, listPresets, listSliders, parseBatchReport,
  parseCategories, parseGeometry, parseListing, parsePresetWeights, parsePresets, parseStudioReport, presetWeights,
  runConform, runSliders, savePreset, type SliderPreset, type StudioSlider,
} from './sliderStudioClient';
import {
  defaultValues, filterPresets, groupSliders, isOutfitPreset, parseGroupList, parseSettings, randomItem, setValue,
  weightsFor,
} from './sliderStudioModel';

const BODY = 'C:\\mods\\body.nif';
const OUTFIT = 'C:\\mods\\outfit.nif';
const SAVED = 'C:\\mods\\body_slid.nif';
const PRESETS = 'C:\\mods\\SliderPresets\\Mine.xml';
const CATEGORIES = 'C:\\BodySlide\\SliderCategories';
const OSP = 'C:\\mods\\SliderSets\\Body.osp';

const hostRef = vi.hoisted(() => ({ current: undefined as unknown }));
vi.mock('../../core/backend', () => ({ getNif: () => hostRef.current, getDataFiles: () => undefined }));
vi.mock('./NifViewport', () => ({
  default: ({ data }: { data: NifGeo }) => (
    <div data-testid="viewport">{data.shapes.map(shape => `${shape.name}=${shape.verts[0]}`).join('|')}</div>
  ),
}));

const geo = (marks: Array<[string, number, number]>) => JSON.stringify({
  fo4: true,
  shapes: marks.map(([name, block, mark]) => ({ name, block, verts: [mark, 0, 0], tris: [0, 0, 0], normals: [], uvs: [] })),
});
const BODY_GEO = geo([['body', 3, 0]]);
const SLID_GEO = geo([['body', 3, 1]]);
const OUTFIT_GEO = geo([['top', 5, 2], ['cape', 6, 2]]);
const FIT_GEO = geo([['top', 5, 3], ['cape', 6, 2]]);
const drawn = () => screen.getByTestId('viewport').textContent;

const listing = (shapes: Array<[number, string]>, sliders: object[] = []) => JSON.stringify({
  shapes: shapes.map(([block, name]) => ({ block, name, vertices: 4, type: 'BSTriShape' })),
  sets: ['Body'], set: 'Body', sliders,
});
const bodyListing = listing([[3, 'body']], [
  { name: 'Breasts', source: 'osp', shapes: ['body'], small: 0, big: 0, usable: true, refusal: '' },
  { name: 'Flip', source: 'osp', shapes: [], small: 0, big: 0, usable: false, refusal: 'no data for any shape' },
  { name: 'Lean', source: 'osp', shapes: ['body'], small: 0, big: 0, kind: 'morph', invert: true, usable: true, refusal: '' },
  { name: 'Cut', source: 'osp', shapes: ['body'], small: 0, big: 0, kind: 'zap', usable: true, refusal: '' },
]);
const plainBodyListing = listing([[3, 'body']], [
  { name: 'Breasts', source: 'osp', shapes: ['body'], small: 0, big: 0, usable: true, refusal: '' },
]);
const defaultsListing = listing([[3, 'body']], [
  { name: 'Breasts', source: 'osp', shapes: ['body'], small: 0, big: 0, usable: true, refusal: '' },
  { name: 'Waist', source: 'osp', shapes: ['body'], small: 20, big: 60, usable: true, refusal: '' },
  { name: 'Secret', source: 'osp', shapes: ['body'], small: 0, big: 0, hidden: true, usable: true, refusal: '' },
]);
const outfitListing = listing([[5, 'top'], [6, 'cape']]);
const report = (saved: string, dryRun: boolean, geometry?: string) => JSON.stringify({
  ok: true, dry_run: dryRun, saved, moved: 2, ...(geometry ? { geometry: JSON.parse(geometry) } : {}),
  shapes: [{ block: 3, name: 'body', moved: 2, max_move: 0.5, before_min: [0, 0, 0], before_max: [1, 1, 0],
             after_min: [0, 0, 0], after_max: [1, 1, 0.5] }],
});
const presetFile = (presets: object[]) => JSON.stringify({ ok: true, presets });
const categoriesReply = JSON.stringify({
  ok: true, files: [`${CATEGORIES}\\CBBE.xml`], failed: [],
  categories: [
    { name: 'Breasts', hidden: false, sliders: [{ name: 'Breasts', display: 'Breast size' }] },
    { name: 'Zaps', hidden: true, sliders: [{ name: 'Cut', display: 'Cut out' }] },
  ],
});

const Geo = vi.fn<(path: string) => Promise<string>>();
const SliderList = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderApply = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderConform = vi.fn<(...args: unknown[]) => Promise<string>>();
const BrowseForFile = vi.fn<(title: string, filter: string) => Promise<string>>();
const BrowseForSave = vi.fn<(title: string, filter: string) => Promise<string>>();
const BrowseForFolder = vi.fn<(title: string) => Promise<string>>();
const SliderPresets = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderPresetWeights = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderSavePreset = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderBatchBuild = vi.fn<(...args: unknown[]) => Promise<string>>();
const SliderCategories = vi.fn<(...args: unknown[]) => Promise<string>>();

beforeEach(() => {
  localStorage.clear();
  SliderList.mockImplementation(async (path) => (path === OUTFIT ? outfitListing : bodyListing));
  Geo.mockImplementation(async path => (path === OUTFIT ? OUTFIT_GEO : BODY_GEO));
  SliderApply.mockImplementation(async (_nif, out) => report(out as string, out === '', out === '' ? SLID_GEO : undefined));
  SliderConform.mockImplementation(async (_o, out) => report(out as string, out === '', out === '' ? FIT_GEO : undefined));
  BrowseForFile.mockResolvedValue(BODY);
  BrowseForSave.mockResolvedValue(SAVED);
  SliderPresets.mockResolvedValue(presetFile([
    { name: 'Curvy', set: 'Body', groups: ['CBBE'], sliders: [{ name: 'Breasts', small: 30, big: 80 }] },
    { name: 'Slim', set: 'Body', groups: [], sliders: [] },
  ]));
  SliderPresetWeights.mockImplementation(async (...args) => JSON.stringify({
    ok: true, weights: [{ name: 'Breasts', weight: args[3] === 'small' ? 0.3 : 0.8 }, { name: 'Lean', weight: 0 }],
    unknown: ['Nope'], skipped: ['Flip'],
  }));
  SliderSavePreset.mockImplementation(async (path) => JSON.stringify({ ok: true, saved: path, presets: 3 }));
  SliderBatchBuild.mockImplementation(async (...args) => JSON.stringify({
    ok: true, dry_run: args[7], built: 1, failed: 1, missing_sets: [],
    sets: [{ osp: OSP, set: 'Body', output: 'meshes/armor/Body.nif', ok: true, moved: 4 },
           { osp: OSP, set: 'Feet', output: 'meshes/armor/Feet.nif', ok: true, moved: 2 },
           { osp: OSP, set: 'Hands', output: 'meshes/armor/Hands.nif', ok: false, error: 'cannot open Hands.nif' }],
  }));
  SliderCategories.mockResolvedValue(categoriesReply);
  hostRef.current = {
    Geo, SliderList, SliderApply, SliderConform, BrowseForFile, BrowseForSave, BrowseForFolder, SliderPresets,
    SliderPresetWeights, SliderSavePreset, SliderBatchBuild, SliderCategories,
  } as unknown as NifHost;
});

afterEach(() => {
  cleanup();
  vi.clearAllMocks();
  vi.restoreAllMocks();
  vi.useRealTimers();
});

const input = (label: string) => screen.getByLabelText(label) as HTMLInputElement;
const button = (text: string) => screen.getByText(text) as HTMLButtonElement;

async function loadBody() {
  fireEvent.click(screen.getByText('Choose body NIF'));
  await screen.findByLabelText('Slider Breasts');
}

async function openPresetFile() {
  BrowseForFile.mockResolvedValue(PRESETS);
  fireEvent.click(screen.getByText('Preset file'));
  await screen.findByRole('option', { name: 'Slim' });
}

describe('SliderStudioPanel', () => {
  it('lists the sliders and disables one the host refused, showing why (catches a refused slider being offered as usable)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    expect(SliderList).toHaveBeenCalledWith(BODY, '', '', '', '');
    expect(input('Slider Breasts').disabled).toBe(false);
    expect(input('Slider Flip').disabled).toBe(true);
    expect(input('Slider Flip').closest('li')?.getAttribute('title')).toBe('no data for any shape');
  });

  it('shows values in BodySlide percent and sends the native side weights (catches a 0 to 1 range drawn as the slider scale)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    expect(input('Slider Breasts').max).toBe('100');
    fireEvent.change(input('Value Breasts'), { target: { value: '50' } });
    await screen.findByLabelText('Body preview');
    expect(input('Slider Breasts').value).toBe('50');
    expect(SliderApply).toHaveBeenCalledWith(BODY, '', '', '', '', 'Body',
      [{ name: 'Breasts', weight: 0.5 }, { name: 'Lean', weight: 0 }], true, false, '', true);
    expect(BrowseForSave).not.toHaveBeenCalled();
  });

  it('marks invert and zap sliders and zaps with a checkbox (catches a zap slider drawn as a partial range)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    expect(input('Slider Lean').closest('li')?.textContent).toContain('(inverted)');
    expect(input('Zap Cut').closest('li')?.textContent).toContain('(zap)');
    fireEvent.click(input('Zap Cut'));
    await screen.findByLabelText('Body preview');
    expect(SliderApply).toHaveBeenLastCalledWith(BODY, '', '', '', '', 'Body',
      [{ name: 'Lean', weight: 0 }, { name: 'Cut', weight: 1 }], true, false, '', true);
  });

  it('starts at the .osp defaults, hides hidden sliders, and resets one slider or all of them (catches every slider starting at 0)', async () => {
    SliderList.mockResolvedValue(defaultsListing);
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    expect(input('Slider Waist').value).toBe('60');
    expect(screen.queryByLabelText('Slider Secret')).toBeNull();
    fireEvent.click(screen.getByText(/hidden \(1\)/));
    expect(screen.getByLabelText('Slider Secret')).toBeTruthy();

    fireEvent.change(input('Slider Waist'), { target: { value: '10' } });
    expect((screen.getByLabelText('Reset Waist') as HTMLButtonElement).disabled).toBe(false);
    fireEvent.click(screen.getByLabelText('Reset Waist'));
    expect(input('Slider Waist').value).toBe('60');

    fireEvent.click(screen.getByText('Zero all'));
    expect(input('Slider Waist').value).toBe('0');
    fireEvent.click(screen.getByText('Defaults'));
    expect(input('Slider Waist').value).toBe('60');
  });

  it('undoes slider changes one step at a time, merging one continuous drag (catches an undo that skips back to the start)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    expect(button('Undo').closest('button')?.disabled).toBe(true);
    fireEvent.change(input('Slider Breasts'), { target: { value: '20' } });
    fireEvent.change(input('Slider Breasts'), { target: { value: '40' } });
    fireEvent.click(input('Zap Cut'));
    fireEvent.click(screen.getByText('Undo'));
    expect(input('Zap Cut').checked).toBe(false);
    expect(input('Slider Breasts').value).toBe('40');
    fireEvent.click(screen.getByText('Undo'));
    expect(input('Slider Breasts').value).toBe('0');
  });

  it('filters sliders by name and shows only changed ones on request (catches a long slider list with no way to find one)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.change(input('Filter sliders'), { target: { value: 'lea' } });
    expect(screen.getByLabelText('Slider Lean')).toBeTruthy();
    expect(screen.queryByLabelText('Slider Breasts')).toBeNull();
    fireEvent.change(input('Filter sliders'), { target: { value: 'nothing' } });
    expect(screen.getByText('No slider matches the filter.')).toBeTruthy();
    fireEvent.change(input('Filter sliders'), { target: { value: '' } });
    fireEvent.change(input('Slider Breasts'), { target: { value: '30' } });
    fireEvent.click(screen.getByText(/changed \(1\)/));
    expect(screen.getByLabelText('Slider Breasts')).toBeTruthy();
    expect(screen.queryByLabelText('Slider Lean')).toBeNull();
  });

  it('groups sliders by BodySlide categories with their display names and remembers the folder (catches categories lost on reopen)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    BrowseForFolder.mockResolvedValue(CATEGORIES);
    fireEvent.click(screen.getByText('Slider categories'));
    await screen.findByLabelText('Slider Breast size');
    expect(SliderCategories).toHaveBeenCalledWith(CATEGORIES);
    const zaps = screen.getByRole('button', { name: /Zaps/ });
    expect(zaps.getAttribute('aria-expanded')).toBe('false');
    expect(screen.queryByLabelText('Zap Cut out')).toBeNull();
    fireEvent.click(zaps);
    expect(screen.getByLabelText('Zap Cut out')).toBeTruthy();
    expect(screen.getByRole('button', { name: /Other/ })).toBeTruthy();
    fireEvent.change(input('Filter sliders'), { target: { value: 'breasts' } });
    expect(screen.getByLabelText('Slider Breast size')).toBeTruthy();
    expect(screen.queryByLabelText('Slider Lean')).toBeNull();

    cleanup();
    SliderCategories.mockClear();
    render(<SliderStudioPanel onClose={() => {}} />);
    await waitFor(() => expect(SliderCategories).toHaveBeenCalledWith(CATEGORIES));
  });

  it('starts clean when the remembered category folder is gone (catches an error on every open after a folder move)', async () => {
    localStorage.setItem('fo4ide.sliderStudio', JSON.stringify({ categoryPath: 'C:\\gone' }));
    SliderCategories.mockResolvedValue(JSON.stringify({ error: 'no such folder' }));
    render(<SliderStudioPanel onClose={() => {}} />);
    await waitFor(() => expect(SliderCategories).toHaveBeenCalledWith('C:\\gone'));
    await waitFor(() => expect(screen.getByText('no categories: sliders show in one list')).toBeTruthy());
    expect(screen.queryByRole('alert')).toBeNull();
  });

  it('loads a preset into both sizes and says when single-size mode hides a split (catches a preset read at one size only)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    await openPresetFile();
    fireEvent.change(screen.getByLabelText('Preset'), { target: { value: 'Curvy' } });
    await waitFor(() => expect(input('Slider Breasts').value).toBe('80'));
    expect(SliderPresetWeights).toHaveBeenCalledWith(BODY, PRESETS, 'Curvy', 'small', '', '', '', 'Body');
    expect(SliderPresetWeights).toHaveBeenCalledWith(BODY, PRESETS, 'Curvy', 'big', '', '', '', 'Body');
    const status = (await screen.findByRole('status')).textContent;
    expect(status).toContain('Nope (unknown), Flip (moves no shape)');
    expect(status).toContain('different Low and High values');

    fireEvent.click(screen.getByText('Low and High'));
    expect(input('Slider Breasts Low').value).toBe('80');
  });

  it('edits Low and High apart and saves both sizes with groups (catches a saved preset losing one size)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.click(screen.getByText('Low and High'));
    fireEvent.change(input('Slider Breasts Low'), { target: { value: '25' } });
    fireEvent.change(input('Slider Breasts High'), { target: { value: '75' } });
    fireEvent.change(screen.getByLabelText('Preview size'), { target: { value: 'small' } });
    await waitFor(() => expect(SliderApply).toHaveBeenLastCalledWith(BODY, '', '', '', '', 'Body',
      [{ name: 'Breasts', weight: 0.25 }, { name: 'Lean', weight: 0 }], true, false, '', true));

    BrowseForSave.mockResolvedValue(PRESETS);
    fireEvent.click(screen.getByText('Save as'));
    fireEvent.change(input('New preset name'), { target: { value: 'Mine' } });
    fireEvent.change(input('Preset groups'), { target: { value: 'CBBE, Mine, CBBE' } });
    fireEvent.click(screen.getByText('Save preset'));
    await waitFor(() => expect(SliderSavePreset).toHaveBeenCalledTimes(1));
    expect(SliderSavePreset).toHaveBeenCalledWith(PRESETS, 'Mine', 'big', 'Body',
      [{ name: 'Breasts', weight: 0.75 }, { name: 'Lean', weight: 0 }, { name: 'Cut', weight: 0 }], false,
      [{ name: 'Breasts', weight: 0.25 }, { name: 'Lean', weight: 0 }, { name: 'Cut', weight: 0 }], ['CBBE', 'Mine']);
    await waitFor(() => expect((screen.getByLabelText('Preset') as HTMLSelectElement).value).toBe('Mine'));

    fireEvent.click(screen.getByText('Low and High'));
    expect(input('Slider Breasts').value).toBe('75');
    expect((await screen.findByRole('status')).textContent).toContain('uses its High value for both sizes');
  });

  it('overwrites the chosen preset with Save and keeps its groups (catches Save dropping the preset groups)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    await openPresetFile();
    fireEvent.change(screen.getByLabelText('Preset'), { target: { value: 'Curvy' } });
    await waitFor(() => expect(input('Slider Breasts').value).toBe('80'));
    fireEvent.change(input('Slider Breasts'), { target: { value: '90' } });
    fireEvent.click(screen.getByText('Save'));
    await waitFor(() => expect(SliderSavePreset).toHaveBeenCalledTimes(1));
    const call = SliderSavePreset.mock.calls[0];
    expect(call.slice(0, 4)).toEqual([PRESETS, 'Curvy', 'big', 'Body']);
    expect(call[5]).toBe(true);
    expect(call[7]).toBeNull();
    expect(call[6]).toEqual(call[4]);
  });

  it('filters presets by name, group and outfit words, and picks a random one from what is shown (catches a random outfit preset)', async () => {
    SliderPresets.mockResolvedValue(presetFile([
      { name: 'Curvy', set: 'Body', groups: ['CBBE'], sliders: [] },
      { name: 'Curvy-Refit', set: 'Body', groups: ['CBBE'], sliders: [] },
      { name: 'Bikini Fit', set: 'Body', groups: ['CBBE'], sliders: [] },
      { name: 'Athletic', set: 'Body', groups: ['Mine'], sliders: [] },
      { name: 'Other Body', set: 'OtherSet', groups: ['Mine'], sliders: [] },
    ]));
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    BrowseForFile.mockResolvedValue(PRESETS);
    fireEvent.click(screen.getByText('Preset file'));
    await screen.findByRole('option', { name: 'Athletic' });
    const options = () => within(screen.getByLabelText('Preset')).getAllByRole('option').slice(1).map(o => o.textContent);
    expect(options()).toEqual(['Curvy', 'Curvy-Refit', 'Bikini Fit', 'Athletic']);
    fireEvent.click(screen.getByText('hide outfit presets'));
    expect(options()).toEqual(['Curvy', 'Athletic']);
    fireEvent.change(screen.getByLabelText('Preset group'), { target: { value: 'Mine' } });
    expect(options()).toEqual(['Athletic']);
    fireEvent.change(screen.getByLabelText('Preset group'), { target: { value: '' } });
    fireEvent.change(input('Find preset'), { target: { value: 'cur' } });
    expect(options()).toEqual(['Curvy']);
    fireEvent.change(input('Find preset'), { target: { value: '' } });

    vi.spyOn(Math, 'random').mockReturnValue(0.99);
    fireEvent.click(screen.getByLabelText('Random preset'));
    await waitFor(() => expect(SliderPresetWeights).toHaveBeenCalledWith(BODY, PRESETS, 'Athletic', 'big', '', '', '', 'Body'));
  });

  it('builds only the sets ticked after a preview, and never a failed one (catches a batch that builds every set)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Batch build'));
    BrowseForFile.mockResolvedValue(OSP);
    fireEvent.click(screen.getByText('Add .osp'));
    await screen.findByText(new RegExp('Body\\.osp'));
    BrowseForFolder.mockResolvedValueOnce('C:\\BodySlide\\ShapeData').mockResolvedValueOnce('C:\\Game\\Data');
    fireEvent.click(screen.getByText('ShapeData folder'));
    await waitFor(() => expect(button('Preview batch').disabled).toBe(false));
    expect(button('Build all').disabled).toBe(true);
    fireEvent.click(screen.getByText('Preview batch'));
    await screen.findByLabelText('Batch result');
    expect(SliderBatchBuild).toHaveBeenLastCalledWith([OSP], [], 'C:\\BodySlide\\ShapeData', '', '', '', 'big', true, false);
    expect(input('Build Hands').disabled).toBe(true);
    fireEvent.click(input('Build Feet'));
    fireEvent.click(screen.getByText('Data folder'));
    await waitFor(() => expect(button('Build 1 chosen').disabled).toBe(false));
    fireEvent.click(screen.getByText('None'));
    expect(button('Build 0 chosen').disabled).toBe(true);
    fireEvent.click(screen.getByText('Invert'));
    fireEvent.click(input('Build Body'));
    fireEvent.click(screen.getByText('Build 1 chosen'));
    await waitFor(() => expect(SliderBatchBuild).toHaveBeenCalledTimes(2));
    expect(SliderBatchBuild).toHaveBeenLastCalledWith([OSP], [`${OSP}::Feet`], 'C:\\BodySlide\\ShapeData', 'C:\\Game\\Data', '', '',
      'big', false, false);
    expect(await screen.findByText('cannot open Hands.nif')).toBeTruthy();
    fireEvent.click(screen.getByText('Build 1 chosen'));
    await waitFor(() => expect(SliderBatchBuild).toHaveBeenCalledTimes(3));
    expect(SliderBatchBuild).toHaveBeenLastCalledWith([OSP], [`${OSP}::Feet`], 'C:\\BodySlide\\ShapeData', 'C:\\Game\\Data', '', '',
      'big', false, false);
  });

  it('saves the slid body only to the path the user picked, never the source (catches an in-place save)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.change(input('Slider Breasts'), { target: { value: '100' } });
    await screen.findByLabelText('Body preview');
    SliderApply.mockClear();
    fireEvent.click(screen.getByText('Save slid body as new NIF'));
    await waitFor(() => expect(SliderApply).toHaveBeenCalledTimes(1));
    const call = SliderApply.mock.calls[0];
    expect(call[1]).toBe(SAVED);
    expect(call[1]).not.toBe(call[0]);
    expect(call[7]).toBe(false);
    expect(call[10]).toBe(false);
    expect((await screen.findByRole('status')).textContent).toContain(`saved ${SAVED}`);
  });

  it('does not save when the save dialog is cancelled (catches a save with an empty path)', async () => {
    BrowseForSave.mockResolvedValue('');
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.change(input('Slider Breasts'), { target: { value: '100' } });
    await screen.findByLabelText('Body preview');
    SliderApply.mockClear();
    fireEvent.click(screen.getByText('Save slid body as new NIF'));
    await waitFor(() => expect(BrowseForSave).toHaveBeenCalled());
    expect(SliderApply).not.toHaveBeenCalled();
  });

  it('shows a host error instead of a stale preview (catches a swallowed error reply)', async () => {
    SliderApply.mockResolvedValue(JSON.stringify({ error: 'slider Breasts moves no shape', type: 'SliderStudioFailed' }));
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.change(input('Slider Breasts'), { target: { value: '100' } });
    expect((await screen.findByRole('alert')).textContent).toContain('slider Breasts moves no shape');
    expect(screen.queryByLabelText('Body preview')).toBeNull();
  });

  it('conforms only the ticked outfit shapes, with the slid weights and a chosen new file (catches a wrong block list)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.change(input('Slider Breasts'), { target: { value: '50' } });
    await screen.findByLabelText('Body preview');
    fireEvent.click(screen.getByText('Outfit conform'));
    BrowseForFile.mockResolvedValue(OUTFIT);
    fireEvent.click(screen.getByText('Choose outfit NIF'));
    await screen.findByText(/top \(4 vertices\)/);
    fireEvent.click(screen.getByLabelText(/cape \(\d+ vertices\)/));
    fireEvent.change(input('Offset'), { target: { value: '0.1' } });
    fireEvent.change(screen.getByLabelText('Conform mode'), { target: { value: 'snap' } });

    fireEvent.click(screen.getByText('Preview conform'));
    await screen.findByLabelText('Conform preview');
    expect(SliderConform).toHaveBeenLastCalledWith(OUTFIT, '', BODY, 3, [5], 'snap', 0.1, 0, '', '', '', 'Body',
      [{ name: 'Breasts', weight: 0.5 }, { name: 'Lean', weight: 0 }], true, false, '', true);

    fireEvent.click(screen.getByText('Conform and save as new NIF'));
    await waitFor(() => expect(SliderConform).toHaveBeenCalledTimes(2));
    const call = SliderConform.mock.calls[1];
    expect(call[1]).toBe(SAVED);
    expect(call[13]).toBe(false);
    expect(call[16]).toBe(false);
  });

  it('keeps the conform buttons off until a body shape and an outfit shape are chosen (catches a conform with no outfit)', async () => {
    render(<SliderStudioPanel onClose={() => {}} />);
    await loadBody();
    fireEvent.click(screen.getByText('Outfit conform'));
    expect(button('Preview conform').disabled).toBe(true);
    expect(button('Conform and save as new NIF').disabled).toBe(true);
  });

  it('says so when the desktop bridge is missing (catches a silent dead panel)', () => {
    hostRef.current = undefined;
    render(<SliderStudioPanel onClose={() => {}} />);
    expect(screen.getByText(/NIF bridge not available/)).toBeTruthy();
    expect(button('Choose body NIF').disabled).toBe(true);
  });

  describe('3D preview', () => {
    beforeEach(() => {
      SliderList.mockImplementation(async (path) => (path === OUTFIT ? outfitListing : plainBodyListing));
    });

    async function loadBoth() {
      render(<SliderStudioPanel onClose={() => {}} />);
      await loadBody();
      fireEvent.click(screen.getByText('Outfit conform'));
      BrowseForFile.mockResolvedValue(OUTFIT);
      fireEvent.click(screen.getByText('Choose outfit NIF'));
      await screen.findByText(/top \(4 vertices\)/);
    }

    it('draws the body and the outfit together from their own geometry (catches an outfit or body missing from the view)', async () => {
      await loadBoth();
      expect(Geo).toHaveBeenCalledWith(BODY);
      expect(Geo).toHaveBeenCalledWith(OUTFIT);
      expect(drawn()).toBe('body=0|top=2|cape=2');
    });

    it('keeps the view beside the sliders and swaps in the slid geometry (catches a view that ignores the sliders)', async () => {
      await loadBoth();
      fireEvent.click(screen.getByText('Body sliders'));
      const slider = input('Slider Breasts');
      fireEvent.change(slider, { target: { value: '50' } });
      await waitFor(() => expect(drawn()).toBe('body=1|top=2|cape=2'));
      fireEvent.change(slider, { target: { value: '0' } });
      await waitFor(() => expect(drawn()).toBe('body=0|top=2|cape=2'));
    });

    it('shows the conformed outfit after a conform preview and drops it when an input changes (catches a stale fit left drawn)', async () => {
      await loadBoth();
      fireEvent.click(screen.getByText('Preview conform'));
      await waitFor(() => expect(drawn()).toBe('body=0|top=3|cape=2'));
      fireEvent.change(input('Offset'), { target: { value: '0.2' } });
      expect(drawn()).toBe('body=0|top=2|cape=2');
      expect(screen.queryByLabelText('Conform preview')).toBeNull();
    });

    it('drops the conformed outfit when the slider files change (catches a fit drawn against the old body)', async () => {
      await loadBoth();
      fireEvent.click(screen.getByText('Preview conform'));
      await waitFor(() => expect(drawn()).toBe('body=0|top=3|cape=2'));
      BrowseForFile.mockResolvedValue('C:\\mods\\body.osp');
      fireEvent.click(screen.getByText('.osp'));
      await waitFor(() => expect(SliderList).toHaveBeenLastCalledWith(BODY, 'C:\\mods\\body.osp', '', '', ''));
      await waitFor(() => expect(drawn()).toBe('body=0|top=2|cape=2'));
      expect(screen.queryByLabelText('Conform preview')).toBeNull();
    });

    it('ignores a conform preview that returns after an input changed (catches a late reply drawing a stale fit)', async () => {
      await loadBoth();
      let reply: (text: string) => void = () => {};
      SliderConform.mockImplementationOnce(() => new Promise<string>(resolve => { reply = resolve; }));
      fireEvent.click(screen.getByText('Preview conform'));
      await waitFor(() => expect(SliderConform).toHaveBeenCalledTimes(1));
      fireEvent.change(input('Offset'), { target: { value: '0.2' } });
      reply(report('', true, FIT_GEO));
      await waitFor(() => expect(button('Preview conform').disabled).toBe(false));
      expect(drawn()).toBe('body=0|top=2|cape=2');
      expect(screen.queryByLabelText('Conform preview')).toBeNull();
    });

    it('hides and shows one shape from its own toggle without touching the others (catches a toggle that hides a whole side)', async () => {
      await loadBoth();
      fireEvent.click(screen.getByLabelText('Show outfit shape cape'));
      expect(drawn()).toBe('body=0|top=2');
      fireEvent.click(screen.getByLabelText('Show body shape body'));
      expect(drawn()).toBe('top=2');
      fireEvent.click(screen.getByLabelText('Show outfit shape cape'));
      expect(drawn()).toBe('top=2|cape=2');
    });

    it('keeps the toggles on a shape through a slider preview (catches a hidden shape reappearing on every update)', async () => {
      await loadBoth();
      fireEvent.click(screen.getByLabelText('Show outfit shape top'));
      fireEvent.click(screen.getByText('Body sliders'));
      fireEvent.change(input('Slider Breasts'), { target: { value: '50' } });
      await waitFor(() => expect(drawn()).toBe('body=1|cape=2'));
    });

    it('reports a geometry failure but still lists the sliders (catches a dead panel when the viewer geometry cannot load)', async () => {
      Geo.mockRejectedValue(new Error('geometry read failed'));
      render(<SliderStudioPanel onClose={() => {}} />);
      await loadBody();
      expect((await screen.findByRole('alert')).textContent).toContain('geometry read failed');
      expect(screen.queryByTestId('viewport')).toBeNull();
    });
  });
});

const slider = (name: string, usable: boolean, invert = false, small = 0, big = 0): StudioSlider => ({
  name, source: 'osp', shapes: ['body'], small, big, kind: 'morph', invert, hidden: false, usable,
  refusal: usable ? '' : 'flagged',
});

const reportJson = JSON.stringify({
  ok: true, dry_run: true, saved: '', moved: 2,
  shapes: [{ block: 3, name: 'body', moved: 2, max_move: 0.5, before_min: [0, 0, 0], before_max: [1, 1, 0],
             after_min: [0, 0, 0], after_max: [1, 1, 0.5] }],
});

describe('sliderStudioModel', () => {
  it('sends usable sliders above zero and every invert slider, as 0 to 1 weights (catches an idle invert slider, which moves fully, being dropped)', () => {
    const sliders = [slider('A', true), slider('B', false), slider('C', true), slider('D', true, true)];
    const values = { A: { small: 10, big: 50 }, B: { small: 100, big: 100 }, C: { small: 0, big: 0 } };
    expect(weightsFor(sliders, values, 'big')).toEqual([{ name: 'A', weight: 0.5 }, { name: 'D', weight: 0 }]);
    expect(weightsFor(sliders, values, 'small')).toEqual([{ name: 'A', weight: 0.1 }, { name: 'D', weight: 0 }]);
    expect(weightsFor(sliders.slice(0, 3), {}, 'big')).toEqual([]);
  });

  it('keeps both sizes equal in single-size mode and clamps typed values into 0 to 100 (catches a typed 150 reaching the native side)', () => {
    expect(setValue({}, 'A', 'big', 40, true)).toEqual({ A: { small: 40, big: 40 } });
    expect(setValue({ A: { small: 10, big: 20 } }, 'A', 'small', 150, false)).toEqual({ A: { small: 100, big: 20 } });
    expect(setValue({}, 'A', 'big', Number.NaN, true)).toEqual({ A: { small: 0, big: 0 } });
    expect(defaultValues([slider('W', true, false, 20, 60.4)])).toEqual({ W: { small: 20, big: 60 } });
  });

  it('places a slider in the first category naming it and leaves the rest under Other (catches a slider listed twice)', () => {
    const sliders = [slider('A', true), slider('B', true), slider('C', true)];
    const categories = [
      { name: 'One', hidden: false, sliders: [{ name: 'A', display: 'Alpha' }] },
      { name: 'Two', hidden: true, sliders: [{ name: 'A', display: 'Again' }, { name: 'B', display: '' }] },
    ];
    const groups = groupSliders(sliders, categories, { query: '', showHidden: false, changedOnly: false, values: {} });
    expect(groups.map(g => [g.name, g.hidden, g.sliders.map(s => s.display)])).toEqual([
      ['One', false, ['Alpha']], ['Two', true, ['B']], ['Other', false, ['C']],
    ]);
    const byCategory = groupSliders(sliders, categories, { query: 'two', showHidden: false, changedOnly: false, values: {} });
    expect(byCategory.flatMap(g => g.sliders.map(s => s.slider.name))).toEqual(['B']);
  });

  it('flags outfit and refit presets the way OBody leaves them out of random picks (catches a refit preset offered as a body)', () => {
    expect(['Curvy-Refit', 'CBBE Outfit', 'NeverNude', 'Push-Up', 'Heavy Armor'].map(isOutfitPreset)).toEqual([true, true, true, true, true]);
    expect(['Curvy', 'Athletic', 'Refitted'].map(isOutfitPreset)).toEqual([false, false, false]);
    const presets: SliderPreset[] = [
      { name: 'A', set: 'Body', groups: ['G'], sliders: [] },
      { name: 'B', set: '', groups: [], sliders: [] },
      { name: 'C', set: 'Other', groups: ['G'], sliders: [] },
    ];
    expect(filterPresets(presets, { query: '', group: '', set: 'Body', hideOutfit: false }).map(p => p.name)).toEqual(['A', 'B']);
    expect(filterPresets(presets, { query: '', group: 'G', set: '', hideOutfit: false }).map(p => p.name)).toEqual(['A', 'C']);
    expect(randomItem(['x', 'y'], () => 0.6)).toBe('y');
    expect(randomItem([], () => 0)).toBeUndefined();
    expect(parseGroupList(' CBBE, ,Mine,CBBE ')).toEqual(['CBBE', 'Mine']);
  });

  it('reads stored settings and falls back on garbage (catches a corrupt setting breaking the panel)', () => {
    expect(parseSettings('{"categoryPath":"C:\\\\x","dualSize":true,"presetPath":5}')).toMatchObject({
      categoryPath: 'C:\\x', dualSize: true, presetPath: '', hideOutfitPresets: false,
    });
    expect(parseSettings('not json').categoryPath).toBe('');
    expect(parseSettings(null).dualSize).toBe(false);
  });
});

describe('sliderStudioClient geometry', () => {
  it('keeps the geometry a dry run returns and reports none for a saved reply (catches a preview whose geometry is dropped by the parser)', () => {
    const geometry = { fo4: true, shapes: [{ name: 'body', block: 3, verts: [0, 0, 0], tris: [], normals: [], uvs: [] }] };
    expect(parseStudioReport(JSON.stringify({ ok: true, dry_run: true, saved: '', moved: 1, shapes: [], geometry })).geometry).toEqual(geometry);
    expect(parseStudioReport(reportJson).geometry).toBeNull();
  });

  it('ignores a geometry field that is not a shape list (catches a viewer fed garbage)', () => {
    expect(parseGeometry({ shapes: 'no' })).toBeNull();
    expect(parseGeometry('text')).toBeNull();
    expect(parseGeometry(null)).toBeNull();
  });
});

describe('sliderStudioClient', () => {
  it('reads the listing and keeps a refused slider visible with its reason', () => {
    const listing = parseListing(JSON.stringify({
      shapes: [{ block: 3, name: 'body', vertices: 4, type: 'BSTriShape' }],
      sets: ['Body'], set: 'Body',
      sliders: [{ name: 'Breasts', source: 'osp', shapes: ['body'], small: 0, big: 1, usable: true, refusal: '' },
                { name: 'Flip', source: 'tri', shapes: [], small: 0, big: 0, usable: false, refusal: 'no shape' }],
    }));
    expect(listing.shapes[0]).toEqual({ block: 3, name: 'body', vertices: 4, type: 'BSTriShape' });
    expect(listing.sliders.map(s => [s.name, s.source, s.usable])).toEqual([['Breasts', 'osp', true], ['Flip', 'tri', false]]);
    expect(listing.sliders[1].refusal).toBe('no shape');
  });

  it('throws the host error text instead of showing an empty result (catches an error reply read as success)', () => {
    expect(() => parseListing(JSON.stringify({ error: 'no such file', type: 'SliderStudioFailed' }))).toThrow('no such file');
    expect(() => parseStudioReport(JSON.stringify({ error: 'weight out of range' }))).toThrow('weight out of range');
    expect(() => parseStudioReport('not json')).toThrow('not JSON');
    expect(() => parseStudioReport('[]')).toThrow('not an object');
    expect(() => parseCategories(JSON.stringify({ error: 'bad xml' }))).toThrow('bad xml');
  });

  it('reads the report and describes it', () => {
    const report = parseStudioReport(reportJson);
    expect(report.dryRun).toBe(true);
    expect(report.shapes[0].maxMove).toBe(0.5);
    expect(describeStudioReport(report)).toBe('2 vertices moved in 1 shape');
    expect(describeStudioReport({ ...report, saved: 'C:\\out.nif' })).toBe('2 vertices moved in 1 shape; saved C:\\out.nif');
    expect(describeStudioReport({ dryRun: true, saved: '', moved: 0, removedTriangles: 0, shapes: [], geometry: null }))
      .toBe('no vertex moved');
    expect(describeStudioReport({ ...report, removedTriangles: 3 })).toBe('2 vertices moved in 1 shape, 3 triangles zapped');
    expect(formatBox([0, 0, 0], [1, 1, 0.5])).toBe('0.00, 0.00, 0.00 to 1.00, 1.00, 0.50');
    expect(formatBox([], [])).toBe('');
  });

  it('reads slider kinds, zap counts, preset groups, categories and batch results (catches a new field read as zero)', () => {
    const listing = parseListing(JSON.stringify({ shapes: [], sets: [], set: '', sliders: [
      { name: 'U', kind: 'uv', invert: true, hidden: true, usable: true }, { name: 'M', kind: 'other', usable: true }] }));
    expect(listing.sliders.map(s => [s.kind, s.invert, s.hidden])).toEqual([['uv', true, true], ['morph', false, false]]);
    const zapped = parseStudioReport(JSON.stringify({ moved: 0, removed_triangles: 2,
      shapes: [{ block: 1, uv_moved: 3, zapped_vertices: 1, removed_triangles: 2 }] }));
    expect([zapped.removedTriangles, zapped.shapes[0].uvMoved, zapped.shapes[0].zappedVertices]).toEqual([2, 3, 1]);
    expect(parsePresetWeights(JSON.stringify({ weights: [{ name: 'A', weight: 0.4 }], unknown: ['X'], skipped: [] })))
      .toEqual({ weights: [{ name: 'A', weight: 0.4 }], unknown: ['X'], skipped: [] });
    expect(parsePresets(presetFile([{ name: 'P', set: 'S', groups: ['G', ''], sliders: [{ name: 'A', small: null, big: 50 }] }])))
      .toEqual([{ name: 'P', set: 'S', groups: ['G'], sliders: [{ name: 'A', small: null, big: 50 }] }]);
    expect(parseCategories(JSON.stringify({ categories: [{ name: 'C', hidden: true, sliders: [{ name: 'A', display: 'Al' }, { name: '' }] }],
      files: ['a.xml'], failed: [{ file: 'b.xml', error: 'broken' }] })))
      .toEqual({ categories: [{ name: 'C', hidden: true, sliders: [{ name: 'A', display: 'Al' }] }], files: ['a.xml'],
                 failed: [{ file: 'b.xml', error: 'broken' }] });
    expect(parseBatchReport(JSON.stringify({ built: 0, failed: 1, missing_sets: ['Gone'],
      sets: [{ set: 'S', ok: false, error: 'boom' }] })).sets[0]).toEqual({ osp: '', set: 'S', output: '', ok: false, error: 'boom', moved: 0 });
    expect(() => parseBatchReport(JSON.stringify({ error: 'shape_data_dir is required' }))).toThrow('shape_data_dir is required');
  });

  it('calls the host with the arguments in the order the native side reads them', async () => {
    const SliderList = vi.fn(async () => JSON.stringify({ shapes: [], sets: [], set: '', sliders: [] }));
    const SliderApply = vi.fn(async () => reportJson);
    const SliderConform = vi.fn(async () => reportJson);
    const host = { SliderList, SliderApply, SliderConform } as unknown as NifHost;
    const files = { osp: 'a.osp', osd: 'a.osd', tri: 'a.tri', set: 'Body' };
    const weights = [{ name: 'A', weight: 0.5 }];

    await listSliders(host, 'body.nif', files);
    expect(SliderList).toHaveBeenCalledWith('body.nif', 'a.osp', 'a.osd', 'a.tri', 'Body');

    await runSliders(host, 'body.nif', '', files, weights, true);
    expect(SliderApply).toHaveBeenCalledWith('body.nif', '', 'a.osp', 'a.osd', 'a.tri', 'Body', weights, true, false, '', true);

    await runConform(host, 'outfit.nif', 'out.nif',
      { bodyPath: 'body.nif', bodyBlock: 3, blocks: [5], mode: 'snap', offset: 0.1, maxDistance: 2, files, weights }, false);
    expect(SliderConform).toHaveBeenCalledWith('outfit.nif', 'out.nif', 'body.nif', 3, [5], 'snap', 0.1, 2,
      'a.osp', 'a.osd', 'a.tri', 'Body', weights, false, false, '', false);

    await runConform(host, 'outfit.nif', '',
      { bodyPath: 'body.nif', bodyBlock: 3, blocks: null, mode: 'push_out', offset: 0, maxDistance: 0, files: NO_FILES, weights: [] }, true);
    expect(SliderConform).toHaveBeenLastCalledWith('outfit.nif', '', 'body.nif', 3, null, 'push_out', 0, 0,
      '', '', '', '', null, true, false, '', true);
  });

  it('calls the preset, category and batch host methods in the order the native side reads them', async () => {
    const empty = async () => JSON.stringify({ ok: true, presets: [], weights: [], sets: [], categories: [], saved: 'p.xml' });
    const host = {
      SliderPresets: vi.fn(empty), SliderPresetWeights: vi.fn(empty), SliderSavePreset: vi.fn(empty), SliderBatchBuild: vi.fn(empty),
      SliderCategories: vi.fn(empty),
    };
    const files = { osp: 'a.osp', osd: 'a.osd', tri: 'a.tri', set: 'Body' };
    const nifHost = host as unknown as NifHost;
    await listPresets(nifHost, 'p.xml');
    expect(host.SliderPresets).toHaveBeenCalledWith('p.xml');
    await listCategories(nifHost, 'Cats');
    expect(host.SliderCategories).toHaveBeenCalledWith('Cats');
    await presetWeights(nifHost, 'body.nif', files, 'p.xml', 'Curvy', 'small');
    expect(host.SliderPresetWeights).toHaveBeenCalledWith('body.nif', 'p.xml', 'Curvy', 'small', 'a.osp', 'a.osd', 'a.tri', 'Body');
    const small = [{ name: 'A', weight: 0.2 }];
    const big = [{ name: 'A', weight: 1 }];
    expect(await savePreset(nifHost, { presetPath: 'p.xml', name: 'Mine', set: 'Body', small, big, groups: ['G'], overwrite: true }))
      .toBe('p.xml');
    expect(host.SliderSavePreset).toHaveBeenCalledWith('p.xml', 'Mine', 'big', 'Body', big, true, small, ['G']);
    const choice = { osps: ['a.osp'], sets: ['Body'], shapeData: 'SD', dataDir: 'Data', presetPath: 'p.xml', preset: 'Curvy',
                     size: 'big' as const, overwrite: true };
    await batchBuild(nifHost, choice, true);
    expect(host.SliderBatchBuild).toHaveBeenLastCalledWith(['a.osp'], ['Body'], 'SD', '', 'p.xml', 'Curvy', 'big', true, true);
    await batchBuild(nifHost, choice, false);
    expect(host.SliderBatchBuild).toHaveBeenLastCalledWith(['a.osp'], ['Body'], 'SD', 'Data', 'p.xml', 'Curvy', 'big', false, true);
  });
});

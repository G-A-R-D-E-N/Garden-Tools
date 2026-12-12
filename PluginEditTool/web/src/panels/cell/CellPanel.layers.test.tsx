import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';
import { LIGHTING_SETTINGS_STORAGE_KEY } from './viewport/cellLighting';

const bridge = vi.hoisted(() => ({
  load: vi.fn<(...args: unknown[]) => Promise<string>>(),
  sky: vi.fn<(key: string) => Promise<string>>(),
  viewport: vi.fn<(props: { skyData?: { weathers: { editorId: string }[] } | null }) => void>(),
}));

vi.mock('../../core/backend', () => ({
  getCell: () => ({
    GetPlugins: async () => '["Fallout4.esm"]',
    SearchCells: async () => '[]',
    SearchWorldspaces: async () => '[]',
    GetPlacedReferencesAtGrid: bridge.load,
    GetReferenceDetails: async () => '{}',
    GetCellSky: bridge.sky,
  }),
  getBackend: () => ({}),
}));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: vi.fn() }) }));
vi.mock('./viewport/CellViewport', () => ({ default: (props: Parameters<typeof bridge.viewport>[0]) => { bridge.viewport(props); return null; } }));

const ref = {
  formKey: '00000ABC:Plugin.esp',
  editorId: 'Ref1',
  recordType: 'REFR',
  baseType: 'STAT',
  baseFormKey: '00012345:Base.esm',
  baseEditorId: 'Rock01',
  modelPath: null,
  position: { x: 1, y: 2, z: 3 },
  rotation: { x: 0, y: 0, z: 0 },
  scale: 1,
};

async function loadCell() {
  render(<CellPanel onClose={() => {}} />);
  const inputs = screen.getAllByRole('spinbutton') as HTMLInputElement[];
  await waitFor(() => expect(inputs.every(input => !input.disabled)).toBe(true));
  fireEvent.keyDown(inputs[0], { key: 'Enter' });
  await screen.findByRole('tab', { name: 'Cell' });
}

const storedLayers = () => JSON.parse(localStorage.getItem(LIGHTING_SETTINGS_STORAGE_KEY) ?? '{}').layers;

beforeEach(() => {
  vi.resetAllMocks();
  localStorage.clear();
  localStorage.setItem('cell.pickMode', 'grid');
  localStorage.setItem('cell.worldspace', '00003C:Fallout4.esm');
  localStorage.setItem('cell.gridX', '1');
  localStorage.setItem('cell.gridY', '0');
  bridge.load.mockResolvedValue(JSON.stringify({ references: [ref] }));
  bridge.sky.mockResolvedValue('{"weathers":[]}');
});

afterEach(() => {
  cleanup();
  localStorage.clear();
});

describe('Cell Viewer Layers tab', () => {
  it('moves the layer list out of the Info tab into its own Layers tab', async () => {
    await loadCell();
    expect(screen.queryByRole('button', { name: /^Layers \(/ })).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    expect(await screen.findByRole('button', { name: 'Layers (1)' })).toBeTruthy();
    expect(screen.getByText('(markers)')).toBeTruthy();
    expect(screen.getByRole('checkbox', { name: 'Room bounds' })).toBeTruthy();
    expect(screen.getByRole('checkbox', { name: 'Cell fog' })).toBeTruthy();
  });

  it('hiding a record type from the Layers tab offers Show all', async () => {
    await loadCell();
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    fireEvent.click(screen.getByText('(markers)'));
    expect(screen.getByRole('button', { name: 'Show all' })).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Show all' }));
    expect(screen.queryByRole('button', { name: 'Show all' })).toBeNull();
  });

  it('category toggles update the stored lighting settings', async () => {
    await loadCell();
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    fireEvent.click(screen.getByRole('checkbox', { name: 'Triggers' }));
    expect(storedLayers().trigger).toBe(false);
    fireEvent.click(screen.getByRole('checkbox', { name: 'Triggers' }));
    expect(storedLayers().trigger).toBe(true);
  });

  it('the Neutral toggle persists through the stored lighting settings', async () => {
    await loadCell();
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    fireEvent.click(screen.getByRole('button', { name: 'Neutral lighting' }));
    expect(JSON.parse(localStorage.getItem(LIGHTING_SETTINGS_STORAGE_KEY) ?? '{}').neutral).toBe(true);
  });

  it('reads the loaded cell sky, hands it to the viewport and offers the weather picker', async () => {
    const colours = Array.from({ length: 4 }, () => [10, 20, 30]);
    bridge.load.mockResolvedValue(JSON.stringify({ cellFormKey: '000777:Fallout4.esm', interior: false, references: [ref] }));
    bridge.sky.mockResolvedValue(JSON.stringify({
      climateFormKey: '000100:Fallout4.esm', timing: null,
      weathers: [{
        formKey: '00000A:Fallout4.esm', editorId: 'CommonwealthClear', chance: 1, fog: null,
        colors: { skyUpper: colours, skyLower: colours, horizon: colours, ambient: colours, sunlight: colours },
      }],
    }));
    await loadCell();
    await waitFor(() => expect(bridge.viewport.mock.calls.at(-1)?.[0].skyData?.weathers[0].editorId).toBe('CommonwealthClear'));
    expect(bridge.sky.mock.calls.every(call => call[0] === '000777:Fallout4.esm')).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    const weather = await screen.findByRole('combobox', { name: 'Weather' });
    fireEvent.change(weather, { target: { value: '00000A:Fallout4.esm' } });
    expect(JSON.parse(localStorage.getItem(LIGHTING_SETTINGS_STORAGE_KEY) ?? '{}').skyWeather).toBe('00000A:Fallout4.esm');
  });

  it('keeps an interior cell on its own lighting', async () => {
    bridge.load.mockResolvedValue(JSON.stringify({ cellFormKey: '000888:Fallout4.esm', interior: true, references: [ref] }));
    await loadCell();
    fireEvent.click(screen.getByRole('button', { name: 'Layers' }));
    expect(await screen.findByText('Interior cells keep their own lighting.')).toBeTruthy();
    expect(screen.queryByRole('combobox', { name: 'Weather' })).toBeNull();
  });
});

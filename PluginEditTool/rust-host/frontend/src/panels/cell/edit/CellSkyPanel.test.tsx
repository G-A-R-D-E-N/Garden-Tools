import { cleanup, fireEvent, render, renderHook, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import CellSkyPanel from './CellSkyPanel';
import { DEFAULT_LIGHTING_SETTINGS, type LightingSettings } from '../viewport/cellLighting';
import { useCellSky } from '../viewport/useCellSky';
import type { CellHost } from '../../../core/backend';

const colours = Array.from({ length: 4 }, () => [10, 20, 30]);
const weather = (formKey: string, editorId: string) => ({
  formKey, editorId, chance: 10, fog: [1000, 9000, 500, 8000],
  colors: { skyUpper: colours, skyLower: colours, horizon: colours, ambient: colours, sunlight: colours },
});
const reply = JSON.stringify({
  cellFormKey: '000001:Fallout4.esm', climateFormKey: '000100:Fallout4.esm',
  timing: { sunriseBegin: 5, sunriseEnd: 9, sunsetBegin: 17, sunsetEnd: 21 },
  weathers: [weather('000A:Fallout4.esm', 'CommonwealthClear'), weather('000B:Fallout4.esm', 'CommonwealthRain')],
});
const emptyReply = '{"cellFormKey":"000002:Fallout4.esm","climateFormKey":null,"timing":null,"weathers":[]}';

afterEach(cleanup);

describe('useCellSky', () => {
  it('asks the host once per loaded cell and exposes the parsed weathers', async () => {
    const GetCellSky = vi.fn(async (key: string) => (key === '000001:Fallout4.esm' ? reply : emptyReply));
    const cell = { GetCellSky } as unknown as CellHost;
    const { result, rerender } = renderHook(({ key }) => useCellSky(cell, key), { initialProps: { key: '000001:Fallout4.esm' } });
    await waitFor(() => expect(result.current?.weathers.map(w => w.editorId)).toEqual(['CommonwealthClear', 'CommonwealthRain']));
    rerender({ key: '000001:Fallout4.esm' });
    expect(GetCellSky).toHaveBeenCalledTimes(1);

    rerender({ key: '000002:Fallout4.esm' });
    expect(result.current).toBeNull();
    await waitFor(() => expect(result.current?.weathers).toEqual([]));
    expect(GetCellSky).toHaveBeenCalledTimes(2);
  });

  it('treats a host without GetCellSky as no sky and reports a rejected call', async () => {
    const missing = renderHook(() => useCellSky({} as CellHost, '000001:Fallout4.esm'));
    const rejected = renderHook(() => useCellSky(
      { GetCellSky: async () => { throw new Error('CellNotFound'); } } as unknown as CellHost, '000001:Fallout4.esm'));
    await waitFor(() => expect(missing.result.current).toBeNull());
    await waitFor(() => expect(rejected.result.current?.error).toBe('CellNotFound'));
    expect(renderHook(() => useCellSky(null, null)).result.current).toBeNull();
  });
});

describe('CellSkyPanel read failures', () => {
  const panel = (data: Parameters<typeof CellSkyPanel>[0]['data']) => render(<CellSkyPanel
    data={data} interior={false} settings={DEFAULT_LIGHTING_SETTINGS} onSettingsChange={vi.fn()} />);

  it('shows a failed read instead of the no-weather text', () => {
    panel({ climateFormKey: null, timing: null, weathers: [], error: 'CellNotFound' });
    expect(screen.getByText(/Could not read the sky for this cell: CellNotFound/)).toBeTruthy();
    expect(screen.queryByText(/No weather resolves/)).toBeNull();
  });

  it('counts weathers the backend could not decode', () => {
    panel({ climateFormKey: null, timing: null, weathers: [], failed: 2 });
    expect(screen.getByText('2 weather record(s) could not be read.')).toBeTruthy();
  });
});

describe('CellSkyPanel', () => {
  const renderPanel = async (overrides: { interior?: boolean; settings?: LightingSettings; reply?: string } = {}) => {
    const onSettingsChange = vi.fn<(next: LightingSettings) => void>();
    const cell = { GetCellSky: async () => overrides.reply ?? reply } as unknown as CellHost;
    const hook = renderHook(() => useCellSky(cell, '000001:Fallout4.esm'));
    await waitFor(() => expect(hook.result.current).not.toBeNull());
    render(<CellSkyPanel
      data={hook.result.current}
      interior={overrides.interior ?? false}
      settings={overrides.settings ?? DEFAULT_LIGHTING_SETTINGS}
      onSettingsChange={onSettingsChange}
    />);
    return onSettingsChange;
  };

  it('lists the climate weathers, defaults to the first and writes the picked weather and hour', async () => {
    const onSettingsChange = await renderPanel();
    const select = screen.getByRole('combobox', { name: 'Weather' }) as HTMLSelectElement;
    expect(select.value).toBe('000A:Fallout4.esm');
    expect(Array.from(select.options).map(o => o.text)).toEqual(['CommonwealthClear', 'CommonwealthRain']);
    fireEvent.change(select, { target: { value: '000B:Fallout4.esm' } });
    expect(onSettingsChange.mock.calls[0][0].skyWeather).toBe('000B:Fallout4.esm');

    fireEvent.change(screen.getByRole('slider', { name: 'Time of day' }), { target: { value: '18.5' } });
    expect(onSettingsChange.mock.calls[1][0].skyHour).toBe(18.5);
    expect(screen.getByText('12:00')).toBeTruthy();

    fireEvent.click(screen.getByRole('checkbox', { name: 'Sky preview' }));
    expect(onSettingsChange.mock.calls[2][0].sky).toBe(false);
    fireEvent.click(screen.getByRole('checkbox', { name: 'Weather fog' }));
    expect(onSettingsChange.mock.calls[3][0].skyFog).toBe(false);
  });

  it('falls back to the first weather when the stored one is not in this climate', async () => {
    await renderPanel({ settings: { ...DEFAULT_LIGHTING_SETTINGS, skyWeather: '00FFFF:Gone.esp' } });
    expect((screen.getByRole('combobox', { name: 'Weather' }) as HTMLSelectElement).value).toBe('000A:Fallout4.esm');
  });

  it('says interiors keep their own lighting and offers no sky controls', async () => {
    await renderPanel({ interior: true });
    expect(screen.getByText('Interior cells keep their own lighting.')).toBeTruthy();
    expect(screen.queryByRole('combobox', { name: 'Weather' })).toBeNull();
  });

  it('shows an unreadable reply as a read failure, not as no weather', async () => {
    await renderPanel({ reply: 'not json' });
    expect(screen.getByText(/Could not read the sky for this cell: The sky reply could not be read/)).toBeTruthy();
    expect(screen.queryByText(/No weather resolves/)).toBeNull();
  });

  it('explains an exterior whose climate resolves no weather', async () => {
    await renderPanel({ reply: emptyReply });
    expect(screen.getByText(/No weather resolves/)).toBeTruthy();
  });
});

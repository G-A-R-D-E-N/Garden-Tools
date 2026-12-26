import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import EnvironmentEditor from './EnvironmentEditor';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';
import { LINK_TARGETS } from './record/linkTargets';
import { placeFields, OTHER_SECTION } from './record/recordModel';
import { loadSchema } from './record/schemaFixture';
import { isCurveBase } from './environment/curveModel';
import { ENV_LAYOUTS, ENV_TYPES, clockOf, moonsOf, moonsValue, storedOf } from './environment/environmentData';

describe('EnvironmentEditor', () => {
  const CREATED = '000A00:Patch.esp';

  const MATRICES: Record<string, { type: string; rows: Parameters<typeof matrixJson>[4] }> = {
    WATR: { type: 'WATR', rows: {
      Flags: '0', DeepColorRed: '10', DeepColorGreen: '20', DeepColorBlue: '30',
      OpenSound: { value: 'NULL', ref: true }, UnderwaterNearFog: '1.5',
    } },
    IMGS: { type: 'IMGS', rows: { TintColorRed: '1', TintColorGreen: '0.5', TintColorBlue: '0', HDRBloomScale: '2' } },
    IMAD: { type: 'IMAD', rows: {
      Duration: '3', BlurRadius: '2', DoFFlags: '1',
      'BlurRadiusTime[0]': '0', 'BlurRadiusValue[0]': '1', 'BlurRadiusTime[1]': '0.5', 'BlurRadiusValue[1]': '2',
      'TintColorTime[0]': '0', 'TintColorRed[0]': '1', 'TintColorGreen[0]': '1', 'TintColorBlue[0]': '1', 'TintColorAlpha[0]': '1',
    } },
    CLMT: { type: 'CLMT', rows: {} },
  };

  const CLIMATE = {
    'Authoring\\WLST': '1', 'Weather\\Count': '1', 'WeatherChance\\Count': '1', 'WeatherGlobal\\Count': '1', 'Weather[0]': { value: 'NULL', ref: true }, 'WeatherChance[0]': '60',
    'WeatherGlobal[0]': { value: 'NULL', ref: true }, SunTexture: 'sky\\sun.dds', SunriseBegin: '36', MoonsPhaseLength: '67',
  };

  function stubRecordBackendWithElements() {
    return install({ AddElement: vi.fn(async () => 'ok'), RemoveElement: vi.fn(async () => 'ok') });
  }

  function install(extra: Record<string, unknown> = {}) {
    return stubRecordBackend({
      CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CREATED })),
      GetConflictMatrix: async () => {
        const kind = (document.querySelector('select[aria-label="Record kind"]') as HTMLSelectElement).value;
        const spec = MATRICES[kind];
        return matrixJson(spec.type, CREATED, 'Patch.esp', 'NewThing', spec.rows);
      },
      ...extra,
    });
  }

  afterEach(cleanup);

  async function createOne(kind: string) {
    render(<EnvironmentEditor onBack={() => undefined} />);
    fireEvent.change(screen.getByLabelText('Record kind'), { target: { value: kind } });
    const noun = ({ WATR: 'water', IMGS: 'image space', IMAD: 'image space modifier', LGTM: 'lighting template', CLMT: 'climate' } as Record<string, string>)[kind];
    fireEvent.change(screen.getByLabelText(`New ${noun} editor ID`), { target: { value: 'NewThing' } });
    await waitFor(() => expect((screen.getByLabelText(`Create ${noun} in plugin`) as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: `New ${noun}` }));
    await screen.findByText(/Editing NewThing/);
  }

  describe('EnvironmentEditor', () => {
    it('creates a water record with the schema payload', async () => {
      const backend = install();
      await createOne('WATR');
      expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'WATR', { schema: true, editorId: 'NewThing' });
    });

    it('writes the three colour channels when a water colour changes', async () => {
      const backend = install();
      await createOne('WATR');
      fireEvent.click(screen.getByRole('tab', { name: 'Colours' }));
      const swatch = screen.getByLabelText('Deep Color') as HTMLInputElement;
      expect(swatch.value).toBe('#0a141e');
      fireEvent.change(swatch, { target: { value: '#ff0080' } });
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledTimes(3));
      expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'WATR\\DeepColorRed', '255');
      expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'WATR\\DeepColorGreen', '0');
      expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'WATR\\DeepColorBlue', '128');
    });

    it('keeps the error and stops writing when a colour channel is refused', async () => {
      const backend = install();
      await createOne('WATR');
      backend.SetField.mockRejectedValueOnce(new Error('Channel refused'));
      fireEvent.click(screen.getByRole('tab', { name: 'Colours' }));
      fireEvent.change(screen.getByLabelText('Deep Color'), { target: { value: '#ff0080' } });
      await screen.findByText('Channel refused');
      await act(() => new Promise<void>(resolve => { setTimeout(resolve, 0); }));
      expect(screen.getByText('Channel refused')).toBeTruthy();
      expect(backend.SetField).toHaveBeenCalledTimes(1);
    });

    it('shows the water flag names and writes a flag change', async () => {
      const backend = install();
      await createOne('WATR');
      fireEvent.click(await screen.findByLabelText('Dangerous'));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'WATR\\Flags', '1'));
      expect(screen.getByLabelText('Directional Sound')).toBeTruthy();
    });

    it('writes image space tint colours as fractions from 0 to 1', async () => {
      const backend = install();
      await createOne('IMGS');
      fireEvent.click(screen.getByRole('tab', { name: 'Cinematic and tint' }));
      const swatch = screen.getByLabelText('Tint Color') as HTMLInputElement;
      expect(swatch.value).toBe('#ff8000');
      fireEvent.change(swatch, { target: { value: '#000000' } });
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'IMGS\\TintColorRed', '0'));
    });

    it('shows each time curve with its keys and adds a key through the list path', async () => {
      const backend = stubRecordBackendWithElements();
      await createOne('IMAD');
      fireEvent.click(screen.getByRole('tab', { name: 'Time curves' }));
      expect(screen.getByText('Blur Radius curve (2 keys)')).toBeTruthy();
      expect(screen.getByText('Tint Color curve (1 key)')).toBeTruthy();
      fireEvent.click(screen.getByRole('button', { name: 'Add Blur Radius curve key' }));
      await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'IMAD\\BlurRadiusInterpolators', 'Element'));
    });

    it('removes one key by index and refuses to empty a curve', async () => {
      const backend = stubRecordBackendWithElements();
      await createOne('IMAD');
      fireEvent.click(screen.getByRole('tab', { name: 'Time curves' }));
      fireEvent.click(screen.getByRole('button', { name: 'Remove Blur Radius curve key 2' }));
      await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'IMAD\\BlurRadiusInterpolators[1]'));
      expect((screen.getByRole('button', { name: 'Remove Tint Color curve key 1' }) as HTMLButtonElement).disabled).toBe(true);
    });

    it('edits a key value without touching the key count row', async () => {
      const backend = stubRecordBackendWithElements();
      await createOne('IMAD');
      fireEvent.click(screen.getByRole('tab', { name: 'Time curves' }));
      const input = screen.getByLabelText('Blur Radius curve key 2 value');
      fireEvent.change(input, { target: { value: '9' } });
      fireEvent.blur(input);
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'IMAD\\BlurRadiusValue[1]', '9'));
      expect(backend.SetField.mock.calls.some(call => String(call[2]).endsWith('\\BlurRadius'))).toBe(false);
    });

    it('keeps image space modifier key counts read-only', async () => {
      install();
      await createOne('IMAD');
      fireEvent.click(screen.getByRole('tab', { name: 'Blur' }));
      expect((screen.getByLabelText('Blur Radius key count') as HTMLInputElement).disabled).toBe(true);
      expect(screen.getByText(/add or remove keys in the Time curves tab/)).toBeTruthy();
    });

    it('lists climate weathers, warns when the chances miss 100 and adds and removes entries', async () => {
      MATRICES.CLMT.rows = CLIMATE;
      const backend = stubRecordBackendWithElements();
      await createOne('CLMT');
      fireEvent.click(screen.getByRole('tab', { name: 'Weathers' }));
      expect((screen.getByLabelText('Weather 1 chance') as HTMLInputElement).value).toBe('60');
      expect(screen.getByText(/Chances add up to 60, not 100/)).toBeTruthy();
      expect(screen.getByRole('button', { name: 'Choose Weather 1 global' })).toBeTruthy();
      fireEvent.click(screen.getByRole('button', { name: 'Add weather' }));
      await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'CLMT\\WeatherTypes', 'Element'));
      fireEvent.click(screen.getByRole('button', { name: 'Remove weather 1' }));
      await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'CLMT\\WeatherTypes[0]'));
    });

    it('creates the weather list from its default when a climate has none', async () => {
      MATRICES.CLMT.rows = { 'Authoring\\WLST': '0', 'Weather\\Count': '0', 'WeatherChance\\Count': '0', 'WeatherGlobal\\Count': '0' };
      const backend = stubRecordBackendWithElements();
      await createOne('CLMT');
      fireEvent.click(screen.getByRole('tab', { name: 'Weathers' }));
      fireEvent.click(screen.getByRole('button', { name: 'Add weather' }));
      await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'Authoring\\WLST', ''));
    });

    it('writes sunrise in ten minute steps and a moon flag without losing the phase length', async () => {
      MATRICES.CLMT.rows = CLIMATE;
      const backend = install();
      await createOne('CLMT');
      fireEvent.click(screen.getByRole('tab', { name: 'Sun and moons' }));
      const sunrise = screen.getByLabelText('Sunrise Begin') as HTMLInputElement;
      expect(sunrise.value).toBe('06:00');
      fireEvent.change(sunrise, { target: { value: '07:20' } });
      fireEvent.blur(sunrise);
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'CLMT\\SunriseBegin', '44'));
      expect((screen.getByLabelText('Moon phase length (days)') as HTMLInputElement).value).toBe('3');
      expect((screen.getByLabelText('Masser') as HTMLInputElement).checked).toBe(true);
      fireEvent.click(screen.getByLabelText('Secunda'));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'CLMT\\MoonsPhaseLength', '195'));
    });
  });
});

describe('environmentData', () => {
  describe('environment layouts', () => {
    it('converts climate times and moon bits both ways', () => {
      expect(clockOf('143')).toBe('23:50');
      expect(clockOf('999')).toBe('23:50');
      expect(storedOf('23:59')).toBe('143');
      expect(storedOf('24:00')).toBeNull();
      expect(moonsOf('195')).toEqual({ phase: 3, masser: true, secunda: true });
      expect(moonsValue(70, false, true)).toBe('191');
    });

    it.each(ENV_TYPES)('%s places every schema field in a named section', async type => {
      const schema = (await loadSchema([type])).get(type)!;
      const placed = placeFields(schema.bases, ENV_LAYOUTS[type].sections);
      expect(placed.get(OTHER_SECTION)).toEqual([]);
    });

    it.each(ENV_TYPES)('%s hints only name fields the schema has', async type => {
      const schema = (await loadSchema([type])).get(type)!;
      const known = new Set(schema.bases);
      const stray = Object.keys(ENV_LAYOUTS[type].hints).filter(base => !known.has(base));
      expect(stray).toEqual([]);
    });

    it('IMAD curve rows are exactly the schema array members and every array names a count row', async () => {
      const schema = (await loadSchema(['IMAD'])).get('IMAD')!;
      expect(schema.members.length).toBeGreaterThan(100);
      expect(schema.members.filter(base => !isCurveBase(base))).toEqual([]);
      const counts = schema.bases.filter(base => !isCurveBase(base) && !base.endsWith('Interpolators'));
      for (const name of ['BlurRadius', 'TintColor', 'DoFStrength', 'VignetteStrength', 'HDRScaleAdd', 'CinematicContrastMult']) {
        expect(counts, name).toContain(name);
        expect(ENV_LAYOUTS.IMAD.hints[name]?.readonly, name).toBe(true);
      }
    });

    it('link target table agrees with the schema', async () => {
      const schema = await loadSchema(ENV_TYPES);
      for (const type of ENV_TYPES) {
        for (const [base, targets] of schema.get(type)!.targets) {
          const wanted = targets.length <= 6 ? targets.join(',') : undefined;
          expect(LINK_TARGETS[type]?.[base], `${type}\\${base}`).toBe(wanted);
        }
      }
    });
  });
});

import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import SoundEditor from './SoundEditor';
import { LINK_TARGETS } from './record/linkTargets';
import { OTHER_SECTION, placeFields } from './record/recordModel';
import { loadSchema } from './record/schemaFixture';
import { SOUND_LAYOUTS } from './sound/soundData';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';
import type { SoundCheck } from './sound/soundFormat';

const SNDR = '000D00:Patch.esp';
const DESCRIPTOR = '000E00:Patch.esp';

function install(sounds: Record<string, string>) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: SNDR })),
    GetConflictMatrix: async () => matrixJson('SNDR', SNDR, 'Patch.esp', 'MySound', { Priority: '3', ...sounds }),
    InsertFormLinkListElement: vi.fn(async () => 'ok'),
    RemoveFormLinkListElement: vi.fn(async () => 'ok'),
    SearchRecords: async () => JSON.stringify([{ FormKey: DESCRIPTOR, EditorID: 'OtherSound', Type: 'SNDR', Plugin: 'Patch.esp' }]),
  });
}

afterEach(cleanup);

async function openSound(inspect: (name: string) => Promise<SoundCheck>) {
  render(<SoundEditor onBack={() => undefined} inspect={inspect} />);
  fireEvent.change(screen.getByLabelText('New sound descriptor editor ID'), { target: { value: 'MySound' } });
  await waitFor(() => expect((screen.getByLabelText('Create sound descriptor in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: 'New sound descriptor' }));
  await screen.findByText(/Editing MySound/);
  fireEvent.click(screen.getByRole('tab', { name: 'Sound files' }));
}

describe('SoundEditor', () => {
  it('warns when a referenced file is not 44.1 kHz', async () => {
    install({ 'Sounds[0]': 'Sound\\fx\\a.wav' });
    const inspect = vi.fn(async (): Promise<SoundCheck> => ({
      state: 'warn', info: { container: 'wav', sampleRate: 48000, channels: 1, bits: 16 }, warnings: ['This file is 48000 Hz.'],
    }));
    await openSound(inspect);
    fireEvent.click(screen.getByRole('button', { name: 'Check format of Sound\\fx\\a.wav' }));
    expect(await screen.findByText('This file is 48000 Hz.')).toBeTruthy();
    expect(inspect).toHaveBeenCalledWith('Sound\\fx\\a.wav');
  });

  it('shows a name warning at once for an unsupported extension', async () => {
    install({ 'Sounds[0]': 'Sound\\fx\\a.mp3' });
    await openSound(vi.fn());
    expect(screen.getByText(/not a \.wav or \.xwm file/)).toBeTruthy();
  });

  it('confirms a file that matches the usual format', async () => {
    install({ 'Sounds[0]': 'Sound\\fx\\a.xwm' });
    await openSound(vi.fn(async (): Promise<SoundCheck> => ({ state: 'ok', info: { container: 'xwma', sampleRate: 44100, channels: 2, bits: 16 }, warnings: [] })));
    fireEvent.click(screen.getByRole('button', { name: 'Check format of Sound\\fx\\a.xwm' }));
    expect(await screen.findByText('Matches the usual format.')).toBeTruthy();
  });

  it('shows the failure when the check throws', async () => {
    install({ 'Sounds[0]': 'Sound\\fx\\a.wav' });
    await openSound(vi.fn(async () => { throw new Error('no host'); }));
    fireEvent.click(screen.getByRole('button', { name: 'Check format of Sound\\fx\\a.wav' }));
    expect(await screen.findByText(/no host/)).toBeTruthy();
  });

  it('adds the first descriptor to an empty list', async () => {
    const backend = install({});
    await openSound(vi.fn());
    fireEvent.click(screen.getByRole('tab', { name: 'General' }));
    expect(screen.getByText('Empty')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Add to Descriptors' }));
    fireEvent.click(await screen.findByText(DESCRIPTOR));
    await waitFor(() => expect(backend.InsertFormLinkListElement).toHaveBeenCalledWith('Patch.esp', SNDR, 'SNDR\\Descriptors', 0, DESCRIPTOR));
  });

  it('removes a descriptor by index', async () => {
    const backend = install({ 'Descriptors[0]': DESCRIPTOR });
    await openSound(vi.fn());
    fireEvent.click(screen.getByRole('tab', { name: 'General' }));
    fireEvent.click(screen.getByRole('button', { name: 'Remove Descriptors 1' }));
    await waitFor(() => expect(backend.RemoveFormLinkListElement).toHaveBeenCalledWith('Patch.esp', SNDR, 'SNDR\\Descriptors', 0));
  });

  it('writes a playback value with SetField', async () => {
    const backend = install({ 'Sounds[0]': 'Sound\\fx\\a.wav' });
    await openSound(vi.fn());
    fireEvent.click(screen.getByRole('tab', { name: 'Playback' }));
    const input = screen.getByLabelText('Priority');
    fireEvent.change(input, { target: { value: '5' } });
    fireEvent.blur(input);
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', SNDR, 'SNDR\\Priority', '5'));
  });
});

describe('music', () => {
  const MUSIC = '000F00:Patch.esp';
  const MUSIC_ROWS: Record<string, Record<string, string>> = {
    MUSC: { Flags: '0', Priority: '50', Ducking: '100', FadeDuration: '1' },
    MUST: {
      TrackType: '1859641416', TrackFileName: 'Music\\a.wav', 'CuePoint\\Count': '1', 'CuePoint[0]': '1.5', 'Authoring\\FNAM': '1',
    },
  };

  function installMusic(rows: typeof MUSIC_ROWS) {
    return stubRecordBackend({
      CreateRecord: vi.fn(async () => JSON.stringify({ formKey: MUSIC })),
      GetConflictMatrix: async () => {
        const kind = (document.querySelector('select[aria-label="Record kind"]') as HTMLSelectElement).value;
        return matrixJson(kind, MUSIC, 'Patch.esp', 'MyMusic', rows[kind]);
      },
      AddElement: vi.fn(async () => 'ok'),
      GetConditionsAt: vi.fn(async () => '[]'),
    });
  }

  async function openMusic(kind: 'MUSC' | 'MUST', inspect: (name: string) => Promise<SoundCheck> = vi.fn()) {
    render(<SoundEditor onBack={() => undefined} inspect={inspect} />);
    fireEvent.change(screen.getByLabelText('Record kind'), { target: { value: kind } });
    const noun = kind === 'MUSC' ? 'music type' : 'music track';
    fireEvent.change(screen.getByLabelText(`New ${noun} editor ID`), { target: { value: 'MyMusic' } });
    await waitFor(() => expect((screen.getByLabelText(`Create ${noun} in plugin`) as HTMLSelectElement).value).toBe('Patch.esp'));
    fireEvent.click(screen.getByRole('button', { name: `New ${noun}` }));
    await screen.findByText(/Editing MyMusic/);
  }

  it('writes a music type flag by name', async () => {
    const backend = installMusic(MUSIC_ROWS);
    await openMusic('MUSC');
    fireEvent.click(await screen.findByLabelText('Cycle Tracks'));
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', MUSIC, 'MUSC\\Flags', '4'));
  });

  it('checks the track file, adds a cue point and opens the track conditions', async () => {
    const backend = installMusic(MUSIC_ROWS);
    const inspect = vi.fn(async (): Promise<SoundCheck> => ({ state: 'ok', info: { container: 'wav', sampleRate: 44100, channels: 2, bits: 16 }, warnings: [] }));
    await openMusic('MUST', inspect);
    fireEvent.click(screen.getByRole('tab', { name: 'Music files' }));
    fireEvent.click(screen.getByRole('button', { name: 'Check format of Music\\a.wav' }));
    await waitFor(() => expect(inspect).toHaveBeenCalledWith('Music\\a.wav'));
    fireEvent.click(screen.getByRole('tab', { name: 'Cue points' }));
    expect((screen.getByLabelText('Cue point 1 seconds') as HTMLInputElement).value).toBe('1.5');
    fireEvent.click(screen.getByRole('button', { name: 'Add cue point' }));
    await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', MUSIC, 'MUST\\CuePoints', 'Element'));
    fireEvent.click(screen.getByRole('tab', { name: 'General' }));
    fireEvent.click(screen.getByRole('button', { name: 'Conditions' }));
    await waitFor(() => expect(backend.GetConditionsAt).toHaveBeenCalledWith('Patch.esp', MUSIC, 'Conditions'));
  });

  it('keeps cue point adding off for a track with no cue point list', async () => {
    installMusic({ ...MUSIC_ROWS, MUST: { TrackType: '1859641416', 'CuePoint\\Count': '0', 'Authoring\\FNAM': '0' } });
    await openMusic('MUST');
    fireEvent.click(screen.getByRole('tab', { name: 'Cue points' }));
    expect((screen.getByRole('button', { name: 'Add cue point' }) as HTMLButtonElement).disabled).toBe(true);
  });

  it.each(['MUSC', 'MUST'] as const)('%s layout covers the schema and its link targets', async type => {
    const schema = (await loadSchema([type])).get(type)!;
    expect(placeFields(schema.bases, SOUND_LAYOUTS[type].sections).get(OTHER_SECTION)).toEqual([]);
    expect(Object.keys(SOUND_LAYOUTS[type].hints).filter(base => !schema.bases.includes(base))).toEqual([]);
    for (const [base, targets] of schema.targets) expect(LINK_TARGETS[type]?.[base], base).toBe(targets.join(','));
  });
});

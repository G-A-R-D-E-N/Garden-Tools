import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { AudioHost } from '../../core/backend';
import AudioPanel from './AudioPanel';
import type { VoiceHost, VoiceListing } from '../../core/hosts/voice';
import { planBulk } from '../voice/chainModel';
import { pcmToBase64, toPcm16 } from '../voice/recorder';
import VoicePanel from '../voice/VoicePanel';

function installHost(): AudioHost {
  const host: AudioHost = {
    BrowseForFile: vi.fn(async () => ''),
    BrowseForFolder: vi.fn(async () => ''),
    BrowseForSave: vi.fn(async () => ''),
    ConvertToXwm: vi.fn(async () => 'RESULT: success'),
    ConvertFromXwm: vi.fn(async () => 'RESULT: success'),
    MakeFuz: vi.fn(async () => 'RESULT: success'),
    ExtractFuz: vi.fn(async () => 'RESULT: success'),
    GenerateLip: vi.fn(async () => 'RESULT: success'),
    OpenFolder: vi.fn(async () => ''),
    StageDroppedFile: vi.fn(async () => ''),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { audio: host } } } });
  return host;
}

const runButton = (name: RegExp) => {
  const all = screen.getAllByRole('button', { name });
  return all[all.length - 1] as HTMLButtonElement;
};
const tabButton = (label: string) => screen.getAllByRole('button', { name: label })[0];
const openFolder = () => screen.queryByRole('button', { name: /Open folder/ });

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('AudioPanel without the audio bridge', () => {
  it('shows the unavailable warning and keeps the run button disabled even with a source filled in', () => {
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');
    render(<AudioPanel onClose={() => {}} />);
    expect(screen.getByText(/Audio bridge not available/)).toBeTruthy();
    expect(runButton(/Convert to XWM/).disabled).toBe(true);
  });
});

type ModeCase = {
  tab: string;
  stored: [string, string][];
  run: RegExp;
  result: string;
  log: RegExp;
  expectCall: (host: AudioHost) => void;
};

const MODE_CASES: ModeCase[] = [
  {
    tab: 'To XWM',
    stored: [['audio.xwmSource', 'D:/voice.wav']],
    run: /Convert to XWM/,
    result: 'RESULT: success\nencoded -> D:/to-xwm-out',
    log: /✓ encoded voice\.wav/,
    expectCall: host => expect(host.ConvertToXwm).toHaveBeenCalledWith('D:/voice.wav', 'D:/voice.xwm', 48000, false),
  },
  {
    tab: 'From XWM',
    stored: [['audio.decSource', 'D:/voice.xwm']],
    run: /Convert from XWM/,
    result: 'RESULT: success\ndecoded -> D:/from-xwm-out',
    log: /✓ decoded voice\.xwm/,
    expectCall: host => expect(host.ConvertFromXwm).toHaveBeenCalledWith('D:/voice.xwm', 'D:/voice.wav', false),
  },
  {
    tab: 'From XWM',
    stored: [['audio.decSource', 'D:/voice.xwm'], ['audio.decFormat', 'mp3']],
    run: /Convert from XWM/,
    result: 'RESULT: success\ndecoded -> D:/from-xwm-out',
    log: /✓ decoded voice\.xwm/,
    expectCall: host => expect(host.ConvertFromXwm).toHaveBeenCalledWith('D:/voice.xwm', 'D:/voice.mp3', false),
  },
  {
    tab: 'Make Fuz',
    stored: [['audio.fuzAudioSource', 'D:/voice.wav'], ['audio.fuzOutput', 'D:/voice.fuz']],
    run: /Make Fuz/,
    result: 'RESULT: success\npacked -> D:/fuz-make-out',
    log: /✓ packed voice\.wav/,
    expectCall: host => expect(host.MakeFuz).toHaveBeenCalledWith('D:/voice.lip', 'D:/voice.xwm', 'D:/voice.fuz', false),
  },
  {
    tab: 'Extract Fuz',
    stored: [['audio.extSource', 'D:/voice.fuz']],
    run: /Extract Fuz/,
    result: 'RESULT: success\nextracted -> D:/fuz-extract-out',
    log: /✓ extracted voice\.fuz/,
    expectCall: host => expect(host.ExtractFuz).toHaveBeenCalledWith('D:/voice.fuz', 'D:/', false),
  },
  {
    tab: 'Generate LIP',
    stored: [['audio.lipSource', 'D:/voice.wav'], ['audio.lipText', 'Hello there.']],
    run: /Generate LIP/,
    result: 'RESULT: success (output -> D:/voice.lip, 68 frames)',
    log: /✓ generated voice\.wav/,
    expectCall: host => expect(host.GenerateLip).toHaveBeenCalledWith('D:/voice.wav', 'Hello there.', 'D:/voice.lip', false),
  },
];

describe('AudioPanel mode runs', () => {
  for (const c of MODE_CASES) {
    it(`${c.tab} calls its host method and offers the created output folder`, async () => {
      const host = installHost();
      const method = c.tab === 'To XWM' ? 'ConvertToXwm'
        : c.tab === 'From XWM' ? 'ConvertFromXwm'
        : c.tab === 'Make Fuz' ? 'MakeFuz' : c.tab === 'Generate LIP' ? 'GenerateLip' : 'ExtractFuz';
      Object.assign(host, { [method]: vi.fn(async () => c.result) });
      for (const [key, value] of c.stored) localStorage.setItem(key, value);

      render(<AudioPanel onClose={() => {}} />);
      fireEvent.click(tabButton(c.tab));
      fireEvent.click(runButton(c.run));

      expect(await screen.findByText('Done')).toBeTruthy();
      c.expectCall(host);
      expect(openFolder()).not.toBeNull();
      expect(screen.getByText(c.log)).toBeTruthy();
      expect(runButton(c.run).disabled).toBe(false);
    });
  }
});

describe('AudioPanel mode switch during an in-flight conversion', () => {
  it('ignores a late ConvertToXwm result and leaves the previous folder closed', async () => {
    const host = installHost();
    let resolveConvert: (value: string) => void = () => {};
    host.ConvertToXwm = vi.fn()
      .mockResolvedValueOnce('RESULT: success\nencoded -> D:/first-out')
      .mockReturnValueOnce(new Promise<string>(resolve => { resolveConvert = resolve; }));
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');
    localStorage.setItem('audio.decSource', 'D:/voice.xwm');

    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(runButton(/Convert to XWM/));
    await waitFor(() => expect(openFolder()).not.toBeNull());

    fireEvent.click(runButton(/Convert to XWM/));
    await screen.findByRole('button', { name: /Working/ });

    fireEvent.click(tabButton('From XWM'));
    expect(openFolder()).toBeNull();
    expect(screen.queryByText(/Working/)).toBeNull();
    expect(runButton(/Convert from XWM/).disabled).toBe(false);

    await act(async () => { resolveConvert('RESULT: success\nencoded -> D:/late-out'); });

    expect(screen.queryByText(/D:\/late-out/)).toBeNull();
    expect(openFolder()).toBeNull();
    expect(runButton(/Convert from XWM/).disabled).toBe(false);
    expect(host.ConvertFromXwm).not.toHaveBeenCalled();
  });

  it('ignores a late ConvertToXwm rejection after switching modes', async () => {
    const host = installHost();
    let rejectConvert: (reason: unknown) => void = () => {};
    host.ConvertToXwm = vi.fn(() => new Promise<string>((_resolve, reject) => { rejectConvert = reject; }));
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');
    localStorage.setItem('audio.decSource', 'D:/voice.xwm');

    const { container } = render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(runButton(/Convert to XWM/));
    await screen.findByRole('button', { name: /Working/ });

    fireEvent.click(tabButton('From XWM'));
    expect(screen.queryByText(/Working/)).toBeNull();

    await act(async () => { rejectConvert(new Error('late boom')); });

    expect(container.querySelector('.audio-banner.error')).toBeNull();
    expect(screen.queryByText(/late boom/)).toBeNull();
    expect(runButton(/Convert from XWM/).disabled).toBe(false);
  });

  it('keeps an in-flight run active when clicking the already-active mode tab', async () => {
    const host = installHost();
    let resolveConvert: (value: string) => void = () => {};
    host.ConvertToXwm = vi.fn(() => new Promise<string>(resolve => { resolveConvert = resolve; }));
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');

    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(runButton(/Convert to XWM/));
    const working = await screen.findByRole('button', { name: /Working/ });
    expect((working as HTMLButtonElement).disabled).toBe(true);

    fireEvent.click(tabButton('To XWM'));
    expect((screen.getByRole('button', { name: /Working/ }) as HTMLButtonElement).disabled).toBe(true);

    await act(async () => { resolveConvert('RESULT: success\nencoded -> D:/kept-out'); });

    await waitFor(() => expect(openFolder()?.getAttribute('title')).toBe('D:/kept-out'));
    expect(screen.getByText(/✓ encoded voice\.wav -- RESULT: success/)).toBeTruthy();
  });
});

describe('AudioPanel drag-and-drop staging', () => {
  it('chunks large dropped files into base64 and ignores events without dataTransfer', async () => {
    const host = installHost();
    host.StageDroppedFile = vi.fn(async () => 'D:/staged/big.wav');
    render(<AudioPanel onClose={() => {}} />);
    const dropZone = document.querySelector('.audio-drop')!;

    fireEvent.drop(dropZone, {});
    expect(host.StageDroppedFile).not.toHaveBeenCalled();

    const payload = new Uint8Array(0x8005);
    payload.fill(65);
    const file = new File([payload], 'big.wav');
    Object.defineProperty(file, 'arrayBuffer', { value: async () => payload.buffer });
    await act(async () => {
      fireEvent.drop(dropZone, { dataTransfer: { files: [file] } });
    });

    expect(host.StageDroppedFile).toHaveBeenCalledTimes(1);
    const [stagedName, b64] = (host.StageDroppedFile as ReturnType<typeof vi.fn>).mock.calls[0] as [string, string];
    expect(stagedName).toBe('big.wav');
    expect(atob(b64).length).toBe(0x8005);
    expect(screen.getByText(/• dropped big\.wav -> source set/)).toBeTruthy();
  });
});

describe('AudioPanel failed runs', () => {
  it('replaces a previous output folder with an error banner when the bridge rejects', async () => {
    const host = installHost();
    host.ConvertToXwm = vi.fn()
      .mockResolvedValueOnce('RESULT: success\nencoded -> D:/first-out')
      .mockRejectedValueOnce(new Error('xWMAEncode missing'));
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');

    const { container } = render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(runButton(/Convert to XWM/));
    await waitFor(() => expect(openFolder()).not.toBeNull());

    fireEvent.click(runButton(/Convert to XWM/));
    await waitFor(() => expect(container.querySelector('.audio-banner.error')).not.toBeNull());
    expect(container.querySelector('.audio-banner.error')?.textContent).toContain('xWMAEncode missing');
    expect(openFolder()).toBeNull();
    expect(screen.getByText(/✗ encoded voice\.wav -- Error: xWMAEncode missing/)).toBeTruthy();
  });

  it('ignores the folder printed by a run that reports a failure', async () => {
    const host = installHost();
    host.ConvertToXwm = vi.fn()
      .mockResolvedValueOnce('RESULT: success\nencoded -> D:/first-out')
      .mockResolvedValueOnce('RESULT: 0/1 converted\nencoded -> D:/second-out');
    localStorage.setItem('audio.xwmSource', 'D:/voice.wav');

    const { container } = render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(runButton(/Convert to XWM/));
    await waitFor(() => expect(openFolder()).not.toBeNull());

    fireEvent.click(runButton(/Convert to XWM/));
    await waitFor(() => expect(container.querySelector('.audio-banner.error')?.textContent).toContain('0/1 converted'));
    expect(openFolder()).toBeNull();
    expect(screen.getByText(/✗ encoded voice\.wav -- RESULT: 0\/1 converted/)).toBeTruthy();
  });
});

it.each([
  ['File…', 'BrowseForFile'],
  ['Save…', 'BrowseForSave'],
] as const)('logs why the %s dialog did not open', async (label, method) => {
  const host = installHost();
  host[method] = vi.fn(async () => { throw new Error('no desktop dialogs'); });
  render(<AudioPanel onClose={() => {}} />);
  fireEvent.click(screen.getByRole('button', { name: label }));
  expect(await screen.findByText(/✗ browse failed -- .*no desktop dialogs/)).toBeTruthy();
});

it.each(['return', 'reject'])('shows folder-open errors from %s', async mode => {
  const host = installHost();
  host.ConvertToXwm = vi.fn(async () => 'RESULT: success\nencoded -> D:/out');
  host.OpenFolder = vi.fn(async () => { if (mode === 'reject') throw new Error('folder unavailable'); return 'folder unavailable'; });
  localStorage.setItem('audio.xwmSource', 'D:/voice.wav');
  render(<AudioPanel onClose={() => {}} />);
  fireEvent.click(runButton(/Convert to XWM/));
  fireEvent.click(await screen.findByRole('button', { name: /Open folder/ }));
  expect((await screen.findAllByText(/folder unavailable/)).length).toBeGreaterThan(0);
});

describe('AudioPanel Generate LIP', () => {
  it('stays disabled until both a wav and dialogue text are filled in', () => {
    installHost();
    localStorage.setItem('audio.lipSource', 'D:/voice.wav');
    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(tabButton('Generate LIP'));
    expect(runButton(/Generate LIP/).disabled).toBe(true);
    fireEvent.change(screen.getByPlaceholderText('What the voice line says'), { target: { value: 'Hello there.' } });
    expect(runButton(/Generate LIP/).disabled).toBe(false);
  });

  it('sends the typed text and output path and shows the written path', async () => {
    const host = installHost();
    Object.assign(host, { GenerateLip: vi.fn(async () => 'RESULT: success (output -> D:/out/voice.lip, 68 frames)') });
    localStorage.setItem('audio.lipSource', 'D:/voice.wav');
    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(tabButton('Generate LIP'));
    fireEvent.change(screen.getByPlaceholderText('What the voice line says'), { target: { value: 'Stay back!' } });
    fireEvent.change(screen.getByPlaceholderText('(default: same name, .lip)'), { target: { value: 'D:/out/voice.lip' } });
    fireEvent.click(runButton(/Generate LIP/));

    expect(await screen.findByText('Done')).toBeTruthy();
    expect(host.GenerateLip).toHaveBeenCalledWith('D:/voice.wav', 'Stay back!', 'D:/out/voice.lip', false);
    expect(screen.getAllByText(/D:\/out\/voice\.lip/).length).toBeGreaterThan(0);
    expect(localStorage.getItem('audio.lipText')).toBe('Stay back!');
  });

  it('times a LIP from text alone only when a length and an output are given, so no length is guessed', async () => {
    const host = installHost();
    localStorage.setItem('audio.lipText', 'Stay back!');
    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(tabButton('Generate LIP'));
    fireEvent.change(screen.getByPlaceholderText('(default: same name, .lip)'), { target: { value: 'D:/out/line.lip' } });
    expect(runButton(/Generate LIP/).disabled).toBe(true);
    fireEvent.change(screen.getByLabelText(/Line length in seconds/), { target: { value: '1.5' } });
    fireEvent.click(runButton(/Generate LIP/));
    await waitFor(() => expect(host.GenerateLip).toHaveBeenCalledWith('', 'Stay back!', 'D:/out/line.lip', false, 1.5));
  });

  it('shows the native error instead of a success banner when generation fails', async () => {
    const host = installHost();
    Object.assign(host, { GenerateLip: vi.fn(async () => 'Error: the audio holds no speech above the noise floor') });
    localStorage.setItem('audio.lipSource', 'D:/silence.wav');
    localStorage.setItem('audio.lipText', 'Hello');
    render(<AudioPanel onClose={() => {}} />);
    fireEvent.click(tabButton('Generate LIP'));
    fireEvent.click(runButton(/Generate LIP/));

    await waitFor(() => expect(screen.getAllByText(/no speech above the noise floor/).length).toBeGreaterThan(0));
    expect(screen.queryByText('Done')).toBeNull();
    expect(openFolder()).toBeNull();
  });
});

function installVoiceHost(overrides: Partial<VoiceHost>): void {
  Object.assign(window, { chrome: { webview: { hostObjects: { voice: overrides } } } });
}

const fill = (label: string, value: string) => fireEvent.change(screen.getByLabelText(label), { target: { value } });
const press = (name: string | RegExp) => fireEvent.click(screen.getByRole('button', { name }));

describe('Voice Studio bulk planning', () => {
  it('never lets a batch write over one of its own sources or write one output twice', () => {
    const files = ['a.fuz', 'a.wav', 'b.fuz', 'b.xwm'].map(name => ({ path: `C:\\in\\${name}`, relative: name }));
    expect(planBulk(files, 'c:/IN/').jobs.map(j => j.relative)).toEqual(['b.fuz']);
    expect(planBulk(files, 'C:/out').jobs.map(j => j.output)).toEqual(['C:/out/a.wav', 'C:/out/b.wav']);
  });

  it('keeps going past a file that fails and reports it', async () => {
    const ProcessFile = vi.fn<VoiceHost['ProcessFile']>(async source => {
      if (source === 'D:/in/bad.wav') throw new Error('voice.ProcessFile: EffectsFailed: broken file');
      return { ok: true, outputPath: source, lipPath: null };
    });
    installVoiceHost({
      EffectCatalog: async () => ({ effects: [] }),
      ListAudioFiles: async () => ({
        files: ['bad', 'good'].map(n => ({ path: `D:/in/${n}.wav`, relative: `${n}.wav` })),
        truncated: false,
      }),
      ProcessFile,
    });
    localStorage.setItem('voice.tab', 'effects');
    render(<VoicePanel onClose={() => {}} />);
    fill('Input folder', 'D:/in');
    fill('Bulk output folder', 'D:/out');
    press('Process folder');
    await waitFor(() => expect(screen.getByText(/1 of 2 files processed, 1 failed or skipped/)).toBeTruthy());
    expect(screen.getByText('bad.wav: broken file')).toBeTruthy();
    expect(ProcessFile.mock.calls[1]).toEqual(['D:/in/good.wav', '{"effects":[]}', 'D:/out/good.wav', false]);
  });
});

describe('Voice Studio effects and weapon sounds', () => {
  it('sends the edited effect chain, not the untouched defaults, to the preview', async () => {
    const ProcessSound = vi.fn(async () => ({ dataUrl: 'data:audio/wav;base64,', seconds: 1, sampleRate: 44100, channels: 1 }));
    installVoiceHost({
      EffectCatalog: async () => ({
        effects: [{ type: 'gain', label: 'Gain', params: [{ key: 'db', label: 'Gain (dB)', min: -60, max: 24, default: 0 }] }],
      }),
      ProcessSound,
    });
    localStorage.setItem('voice.tab', 'effects');
    render(<VoicePanel onClose={() => {}} />);
    await waitFor(() => expect(screen.getByRole('option', { name: 'Gain' })).toBeTruthy());
    fireEvent.change(screen.getByLabelText(/^Add effect/), { target: { value: 'gain' } });
    fill('Gain (dB)', '-6');
    fill('Source sound', 'D:/line.wav');
    await waitFor(() => expect((screen.getByRole('button', { name: 'Preview processed' }) as HTMLButtonElement).disabled).toBe(false));
    press('Preview processed');
    await waitFor(() => expect(ProcessSound).toHaveBeenCalledWith(
      'D:/line.wav', '{"effects":[{"type":"gain","enabled":true,"params":{"db":-6}}]}'));
  });

  it('builds one gun loop per rate of fire and leaves blank settings to Radicle', async () => {
    const GunFire = vi.fn(async () => ({ ok: true, files: [{ path: 'D:/out/shot_loop.wav', bytes: 1 }] }));
    installVoiceHost({ GunFire });
    localStorage.setItem('voice.tab', 'weapons');
    render(<VoicePanel onClose={() => {}} />);
    fill('Single shot sound', 'D:/shot.wav');
    fill('Output folder', 'D:/out');
    fill('Rates of fire (rounds per minute)', '600, 750');
    fill('Shots per loop', '4');
    press('Generate');
    await waitFor(() => expect(GunFire).toHaveBeenCalledTimes(2));
    expect(GunFire).toHaveBeenNthCalledWith(1, 'D:/shot.wav', '{"shots":4,"rpm":600}', 'D:/out', false);
    expect(GunFire).toHaveBeenNthCalledWith(2, 'D:/shot.wav', '{"shots":4,"rpm":750}', 'D:/out', false);
  });
});

describe('Voice Studio browser and recorder', () => {
  it('asks for the next page with the chosen plugin and search, so paging does not drop the filter', async () => {
    const listing: VoiceListing = {
      total: 150,
      offset: 0,
      rows: [{ path: 'Sound\\Voice\\a.esp\\v\\0012ABCD_1.fuz', plugin: 'a.esp', voiceType: 'v', language: '', formId: '0012ABCD', response: 1, size: 9, archive: true }],
      plugins: [{ name: 'a.esp', count: 150 }],
      voiceTypes: [{ name: 'v', count: 150 }],
      namelessArchives: 0,
    };
    const ListVoiceFiles = vi.fn(async () => listing);
    installVoiceHost({ ListVoiceFiles });
    localStorage.setItem('voice.tab', 'browser');
    render(<VoicePanel onClose={() => {}} />);
    press('Load voice files');
    await waitFor(() => expect(screen.getByRole('option', { name: 'a.esp (150)' })).toBeTruthy());
    fill('Search voice files', '0012');
    fill('Plugin', 'a.esp');
    await waitFor(() => expect(ListVoiceFiles).toHaveBeenCalledTimes(2));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Next' }) as HTMLButtonElement).disabled).toBe(false));
    press('Next');
    await waitFor(() => expect(ListVoiceFiles).toHaveBeenLastCalledWith(
      { plugin: 'a.esp', voiceType: '', offset: 100, search: '0012', limit: 100 }));
  });

  it('converts microphone samples to little-endian 16-bit without wrapping loud peaks', () => {
    const pcm = toPcm16(new Float32Array([0, 1.5, -1.5]));
    expect([...pcm]).toEqual([0, 32767, -32768]);
    expect(atob(pcmToBase64(pcm))).toBe('\x00\x00\xff\x7f\x00\x80');
  });

  it('says microphone capture is unavailable instead of pretending to record', async () => {
    installVoiceHost({});
    render(<VoicePanel onClose={() => {}} />);
    press('Record');
    await waitFor(() => expect(screen.getByRole('status').textContent).toMatch(/does not offer microphone capture/));
    expect(screen.queryByRole('button', { name: 'Stop' })).toBeNull();
  });
});

describe('Voice Studio live monitoring and presets', () => {
  afterEach(() => vi.unstubAllGlobals());

  it('restarts the history only on the first block and sends the preset picked while monitoring', async () => {
    let feed: (samples: number[]) => void = () => {};
    const stopTrack = vi.fn();
    class FakeContext {
      sampleRate = 48000;
      currentTime = 0;
      destination = {};
      resume = async () => {};
      close = async () => {};
      createMediaStreamSource = () => ({ connect: () => {}, disconnect: () => {} });
      createBuffer = (_: number, length: number) => ({ duration: length / 48000, getChannelData: () => new Float32Array(length) });
      createBufferSource = () => ({ buffer: null, connect: () => {}, start: () => {} });
      createScriptProcessor = () => {
        const node = {
          onaudioprocess: null as null | ((e: unknown) => void),
          connect: () => {
            feed = samples => node.onaudioprocess?.({ inputBuffer: { getChannelData: () => Float32Array.from(samples) } });
          },
          disconnect: () => {},
        };
        return node;
      };
    }
    vi.stubGlobal('AudioContext', FakeContext);
    vi.stubGlobal('navigator', { mediaDevices: { getUserMedia: async () => ({ getTracks: () => [{ stop: stopTrack }] }) } });
    const MonitorBlock = vi.fn<VoiceHost['MonitorBlock']>(async pcm => ({ pcmBase64: pcm }));
    installVoiceHost({
      EffectCatalog: async () => ({
        effects: [{ type: 'gain', label: 'Gain', params: [{ key: 'db', label: 'Gain (dB)', min: -60, max: 24, default: 0 }] }],
        presets: [{ name: 'Quieter', effects: [{ type: 'gain', params: { db: -9 } }] }],
      }),
      MonitorBlock,
    });
    localStorage.setItem('voice.tab', 'effects');
    render(<VoicePanel onClose={() => {}} />);
    await waitFor(() => expect(screen.getByRole('option', { name: 'Quieter' })).toBeTruthy());
    press('Monitor microphone');
    await waitFor(() => expect(screen.getByRole('button', { name: 'Stop monitoring' })).toBeTruthy());
    feed([0.5, -0.5]);
    await waitFor(() => expect(MonitorBlock).toHaveBeenCalledTimes(1));
    fireEvent.change(screen.getByLabelText(/^Built-in preset/), { target: { value: 'Quieter' } });
    feed([0.25]);
    await waitFor(() => expect(MonitorBlock).toHaveBeenCalledTimes(2));
    expect(MonitorBlock.mock.calls.map(c => [c[2], c[3]])).toEqual([
      ['{"effects":[]}', true],
      ['{"effects":[{"type":"gain","enabled":true,"params":{"db":-9}}]}', false],
    ]);
    press('Stop monitoring');
    expect(stopTrack).toHaveBeenCalled();
  });
});

describe('Voice Studio VST3 effects', () => {
  const classId = '0123456789abcdef0123456789abcdef';
  const plugin = 'C:/VST3/Room.vst3';
  const room = {
    plugin,
    classId,
    name: 'Room',
    vendor: 'Test',
    classes: [{ classId, name: 'Room' }],
    params: [{ id: '7', title: 'Mix', units: '%', default: 1, steps: 0, defaultText: '100', minText: '0', maxText: '100', options: [] }],
    truncated: false,
  };

  it('keeps the chosen plugin and its settings in the chain that is previewed', async () => {
    const ProcessSound = vi.fn<VoiceHost['ProcessSound']>(async () => ({ dataUrl: 'data:audio/wav;base64,', seconds: 1, sampleRate: 44100, channels: 1 }));
    const Vst3Describe = vi.fn<VoiceHost['Vst3Describe']>(async () => room);
    installVoiceHost({
      EffectCatalog: async () => ({ effects: [] }),
      Vst3Scan: async () => ({ folders: ['C:/VST3'], plugins: [{ name: 'Room', path: plugin }] }),
      Vst3Describe,
      ProcessSound,
    });
    localStorage.setItem('voice.tab', 'effects');
    render(<VoicePanel onClose={() => {}} />);
    press('Find VST3 plugins');
    await waitFor(() => expect(screen.getByRole('option', { name: 'Room' })).toBeTruthy());
    fireEvent.change(screen.getByLabelText(/^VST3 plugin/), { target: { value: plugin } });
    expect(Vst3Describe).not.toHaveBeenCalled();
    press('Load plugin');
    await waitFor(() => expect(screen.getByRole('slider', { name: 'Mix' })).toBeTruthy());
    fireEvent.change(screen.getByRole('slider', { name: 'Mix' }), { target: { value: '0.25' } });
    fill('Source sound', 'D:/line.wav');
    await waitFor(() => expect((screen.getByRole('button', { name: 'Preview processed' }) as HTMLButtonElement).disabled).toBe(false));
    press('Preview processed');
    await waitFor(() => expect(ProcessSound).toHaveBeenCalled());
    expect(JSON.parse(ProcessSound.mock.calls[0][1])).toEqual(
      { effects: [{ type: 'vst3', enabled: true, params: { 7: 0.25 }, plugin, classId, name: 'Room' }] });
  });

  it('does not load a plugin from a remembered chain until asked', async () => {
    const Vst3Describe = vi.fn<VoiceHost['Vst3Describe']>(async () => room);
    installVoiceHost({ EffectCatalog: async () => ({ effects: [] }), Vst3Describe });
    localStorage.setItem('voice.tab', 'effects');
    localStorage.setItem('voice.chain', JSON.stringify({ effects: [{ type: 'vst3', enabled: true, params: {}, plugin, classId, name: 'Room' }] }));
    render(<VoicePanel onClose={() => {}} />);
    await waitFor(() => expect(screen.getByRole('button', { name: 'Show settings' })).toBeTruthy());
    expect(Vst3Describe).not.toHaveBeenCalled();
    press('Show settings');
    await waitFor(() => expect(screen.getByRole('slider', { name: 'Mix' })).toBeTruthy());
    expect(Vst3Describe).toHaveBeenCalledWith(plugin, classId);
  });
});

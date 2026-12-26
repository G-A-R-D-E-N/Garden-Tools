import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import CrashLogPanel from './CrashLogPanel';
import { normalizeRpcResult } from '../../core/rpcCompat';

const bridge = vi.hoisted(() => ({
  enabled: true,
  analyze: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  resolve: vi.fn<(...args: unknown[]) => Promise<string>>(),
}));

vi.mock('../../core/backend', () => ({
  getDiagnostics: () => (bridge.enabled ? { AnalyzeCrashLog: bridge.analyze } : undefined),
  getNif: () => ({ ResolveAsset: bridge.resolve }),
}));

const BS = String.fromCharCode(92);
const MESH = ['Meshes', 'Clutter', 'Crate01.nif'].join(BS);
const GONE = ['Meshes', 'Gone.nif'].join(BS);
const object = {
  section: 'REGISTERS', location: 'RAX', type: 'TESObjectREFR', name: 'Crate', file: 'Mod.esp', flags: '0x00000020',
  scripts: [], modifiedBy: ['Mod.esp', 'Patch.esp'], line: 40,
};

const analysis = {
  recognized: true,
  gameVersion: '1.10.163',
  logger: 'Buffout 4',
  loggerVersion: 'v1.26.2',
  exception: 'EXCEPTION_ACCESS_VIOLATION',
  accessDetail: '',
  crashAddress: '0x7FF700D35930',
  crashModule: 'Fallout4.exe',
  crashOffset: '0D35930',
  callStack: [
    { index: 0, address: '0x7FF700D35930', module: 'Fallout4.exe', offset: '0D35930', text: '0x7FF700D35930 Fallout4.exe+0D35930' },
    { index: 1, address: '0x7FFB10001000', module: 'nvwgf2umx.dll', offset: '0001000', text: '0x7FFB10001000 nvwgf2umx.dll+0001000' },
  ],
  logPlugins: [{ slot: '00', light: false, name: 'Fallout4.esm' }, { slot: '01', light: false, name: 'Gone.esp' }, { slot: 'FE:000', light: true, name: 'Tiny.esl' }],
  f4sePlugins: [{ name: 'SampleTool.dll', version: 'v1.2' }],
  formIds: [
    {
      raw: 0x00000014, logPlugin: 'Fallout4.esm', local: 0x14, formKey: '000014:Fallout4.esm', status: 'resolved',
      labelled: true, signature: 'REFR', editorId: 'PlayerRef', winnerPlugin: 'Mod.esp', deleted: false,
      overrideCount: 2, objects: [object],
    },
    {
      raw: 0x01000802, logPlugin: 'Gone.esp', local: 0x802, formKey: '000802:Gone.esp', status: 'pluginNotLoaded',
      labelled: true, signature: '', editorId: '', winnerPlugin: '', deleted: false, overrideCount: 0, objects: [],
    },
  ],
  assets: [
    { path: MESH, status: 'resolved', objects: [] },
    { path: GONE, status: 'missing', objects: [] },
  ],
  assetsChecked: true,
  modules: [
    { name: 'Fallout4.exe', kind: 'game', crashModule: true, frames: 3 },
    { name: 'd3d11.dll', kind: 'graphicsWrapper', crashModule: false, frames: 1 },
  ],
  loadOrderLoaded: true,
  signatures: [{
    heuristic: 'gpu_driver', severity: 'medium', title: 'A graphics driver module is involved',
    explanation: 'A driver problem is a likely cause, not proof.', subject: 'nvwgf2umx.dll',
  }],
  system: {
    os: 'Test OS 10', cpu: 'Test CPU', gpus: ['Test GPU'], memory: '12 GB/32 GB',
    entries: [{ label: 'OS', value: 'Test OS 10' }],
  },
  logModules: [{ name: 'd3d11.dll', base: '0x7FFB20000000', path: 'D:/Games/Fallout 4/d3d11.dll' }],
  pluginDiff: { missingNow: ['Gone.esp'], addedSince: ['New.esp'], reordered: [] },
  findings: [{
    heuristic: 'plugin_missing_now', severity: 'high', title: 'Plugin missing now',
    explanation: 'The log lists a plugin that is not in the load order.', subject: 'Gone.esp',
  }],
  warnings: [],
};

beforeEach(() => {
  vi.resetAllMocks();
  bridge.enabled = true;
  localStorage.clear();
});

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(navigator, 'clipboard');
});

async function analyzePasted() {
  bridge.analyze.mockResolvedValue(analysis);
  render(<CrashLogPanel onClose={() => {}} />);
  fireEvent.change(screen.getByPlaceholderText(/paste the log text/i), { target: { value: 'log body' } });
  fireEvent.click(screen.getByRole('button', { name: /analyze/i }));
  await screen.findByText('Plugin missing now:');
}

describe('crash log panel', () => {
  it('sends pasted text with the path and lists suspects, records and the plugin diff', async () => {
    bridge.analyze.mockResolvedValue(analysis);
    render(<CrashLogPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/paste the log text/i), { target: { value: 'log body' } });
    fireEvent.click(screen.getByRole('button', { name: /analyze/i }));

    expect(await screen.findByText('Plugin missing now:')).toBeTruthy();
    expect(bridge.analyze).toHaveBeenCalledWith('', 'log body');
    expect(screen.getByText('000014:Fallout4.esm')).toBeTruthy();
    expect(screen.getByText('PlayerRef')).toBeTruthy();
    expect(screen.getByText(/In the log, not loaded now \(1\)/)).toBeTruthy();
    expect(screen.getByText(/Loaded now, not in the log \(1\)/)).toBeTruthy();
  });

  it('opens a resolved record by its FormKey and winning plugin', async () => {
    bridge.analyze.mockResolvedValue(analysis);
    const onOpenRecord = vi.fn();
    render(<CrashLogPanel onClose={() => {}} onOpenRecord={onOpenRecord} />);
    fireEvent.change(screen.getByPlaceholderText(/path to a buffout/i), { target: { value: 'C:/logs/crash.log' } });
    fireEvent.click(screen.getByRole('button', { name: /analyze/i }));

    fireEvent.click(await screen.findByRole('button', { name: '000014:Fallout4.esm' }));

    expect(onOpenRecord).toHaveBeenCalledWith('000014:Fallout4.esm', 'Mod.esp');
    expect(screen.queryByRole('button', { name: '000802:Gone.esp' })).toBeNull();
  });

  it('extracts a resolved mesh and hands the file to the NIF panel', async () => {
    bridge.analyze.mockResolvedValue(analysis);
    bridge.resolve.mockResolvedValue(JSON.stringify({ Found: true, ExtractedTo: 'C:/cache/asset_1.nif' }));
    const onOpenMesh = vi.fn();
    render(<CrashLogPanel onClose={() => {}} onOpenMesh={onOpenMesh} />);
    fireEvent.change(screen.getByPlaceholderText(/path to a buffout/i), { target: { value: 'C:/logs/crash.log' } });
    fireEvent.click(screen.getByRole('button', { name: /analyze/i }));

    fireEvent.click(await screen.findByRole('button', { name: MESH }));

    await waitFor(() => expect(onOpenMesh).toHaveBeenCalledWith('C:/cache/asset_1.nif'));
    expect(bridge.resolve).toHaveBeenCalledWith(MESH, true, 1);
    expect(screen.queryByRole('button', { name: GONE })).toBeNull();
  });

  it('shows the host error instead of a stale report and disables Analyze without input', async () => {
    bridge.analyze.mockRejectedValue(new Error('Crash log is unreadable'));
    render(<CrashLogPanel onClose={() => {}} />);
    const button = screen.getByRole('button', { name: /analyze/i }) as HTMLButtonElement;
    expect(button.disabled).toBe(true);

    fireEvent.change(screen.getByPlaceholderText(/path to a buffout/i), { target: { value: 'C:/missing.log' } });
    fireEvent.click(button);

    expect(await screen.findByText(/Analysis failed: Crash log is unreadable/)).toBeTruthy();
    expect(screen.queryByText(/Suspects/)).toBeNull();
  });

  it('loads an opened log file into the text box', async () => {
    render(<CrashLogPanel onClose={() => {}} />);
    const file = new File(['file body'], 'crash.log', { type: 'text/plain' });
    fireEvent.change(screen.getByLabelText('Open log file'), { target: { files: [file] } });
    await waitFor(() => expect((screen.getByPlaceholderText(/paste the log text/i) as HTMLTextAreaElement).value).toBe('file body'));
  });

  it('shows the Rust host reply as suspects only, without claiming the unanalyzed parts are clean', async () => {
    bridge.analyze.mockResolvedValue(normalizeRpcResult('diagnostics', 'AnalyzeCrashReport', {
      format: 'buffout4_log', exceptionCode: 'EXCEPTION_ACCESS_VIOLATION', faultingModule: 'Fallout4.exe',
      verdicts: [{
        kind: 'plugin', title: 'Referenced plugins', summary: 'Seen in the stack.', confidence: 'low',
        suspects: [{ name: 'Mod.esp' }], evidence: [], advice: ['Test without it.'],
      }],
    }));
    render(<CrashLogPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(/paste the log text/i), { target: { value: 'log body' } });
    fireEvent.click(screen.getByRole('button', { name: /analyze/i }));

    expect(await screen.findByText('Referenced plugins:')).toBeTruthy();
    expect(screen.getByText('EXCEPTION_ACCESS_VIOLATION')).toBeTruthy();
    expect(screen.getByText('Seen in the stack. Test without it.')).toBeTruthy();
    expect(screen.queryByText(/The load order matches the log/)).toBeNull();
    expect(screen.queryByText(/Known crash signatures/)).toBeNull();
    expect(screen.queryByText(/No FormIDs in the dump/)).toBeNull();
  });

  it('warns when the bridge is missing', () => {
    bridge.enabled = false;
    render(<CrashLogPanel onClose={() => {}} />);
    expect(screen.getByText(/Diagnostics bridge not available/)).toBeTruthy();
  });

  it('shows signatures, the call stack, F4SE plugins, the log plugin list, system specs and object details', async () => {
    await analyzePasted();
    expect(screen.getByText(/Known crash signatures \(1\)/)).toBeTruthy();
    expect(screen.getByText('A graphics driver module is involved:')).toBeTruthy();
    expect(screen.getByText(/none of them is proof/)).toBeTruthy();
    expect(screen.getByText(/Call stack \(2\)/)).toBeTruthy();
    expect(screen.getByText('0x7FFB10001000 nvwgf2umx.dll+0001000')).toBeTruthy();
    expect(screen.getByText(/F4SE plugins \(1\)/)).toBeTruthy();
    expect(screen.getByText('SampleTool.dll')).toBeTruthy();
    expect(screen.getByText(/Plugins in the log \(3\)/)).toBeTruthy();
    expect(screen.getByText('Tiny.esl')).toBeTruthy();
    expect(screen.getByText('graphics wrapper in the game folder')).toBeTruthy();
    expect(screen.getByText('Test OS 10')).toBeTruthy();
    expect(screen.getByText('12 GB/32 GB')).toBeTruthy();
    expect(screen.getByText('D:/Games/Fallout 4/d3d11.dll')).toBeTruthy();
    expect(screen.getByText(/in Mod\.esp, modified by Mod\.esp, Patch\.esp/)).toBeTruthy();
  });

  it('copies a plain-text report with the exception, signatures, suspects, stack and plugins', async () => {
    const writeText = vi.fn<(text: string) => Promise<void>>(async () => undefined);
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    await analyzePasted();
    fireEvent.click(screen.getByRole('button', { name: /copy report/i }));

    expect(await screen.findByText('Copied the report.')).toBeTruthy();
    expect(writeText).toHaveBeenCalledTimes(1);
    const report = writeText.mock.calls[0][0];
    expect(report).toContain('Exception: EXCEPTION_ACCESS_VIOLATION');
    expect(report).toContain('At: 0x7FF700D35930 in Fallout4.exe+0D35930');
    expect(report).toContain('[medium] A graphics driver module is involved: nvwgf2umx.dll');
    expect(report).toContain('[high] Plugin missing now: Gone.esp');
    expect(report).toContain('[1] 0x7FFB10001000 nvwgf2umx.dll+0001000');
    expect(report).toContain('System: Test OS 10 | Test CPU | Test GPU | memory 12 GB/32 GB');
    expect(report).toContain('F4SE plugins (1): SampleTool.dll v1.2');
    expect(report).toContain('[FE:000] Tiny.esl');
    expect(report).toContain('000014:Fallout4.esm REFR PlayerRef - in the load order');
    expect(report).toContain('In the log, not loaded now: Gone.esp');
  });

  it('reports a clipboard failure instead of claiming the copy worked', async () => {
    const writeText = vi.fn(async () => { throw new Error('denied'); });
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    await analyzePasted();
    fireEvent.click(screen.getByRole('button', { name: /copy report/i }));
    expect(await screen.findByText('Copy failed: denied')).toBeTruthy();
    expect(screen.queryByText('Copied the report.')).toBeNull();
  });

  it('reports a missing clipboard API', async () => {
    Object.defineProperty(navigator, 'clipboard', { value: undefined, configurable: true });
    await analyzePasted();
    fireEvent.click(screen.getByRole('button', { name: /copy report/i }));
    expect(await screen.findByText('Copy failed: the clipboard is not available')).toBeTruthy();
  });

  it('ignores Enter while a run is in progress and when both inputs are empty', async () => {
    let finish: (value: unknown) => void = () => {};
    bridge.analyze.mockImplementation(() => new Promise(resolve => { finish = resolve; }));
    render(<CrashLogPanel onClose={() => {}} />);
    const input = screen.getByPlaceholderText(/path to a buffout/i);

    fireEvent.keyDown(input, { key: 'Enter' });
    expect(bridge.analyze).not.toHaveBeenCalled();

    fireEvent.change(input, { target: { value: 'C:/logs/crash.log' } });
    fireEvent.keyDown(input, { key: 'Enter' });
    fireEvent.keyDown(input, { key: 'Enter' });
    expect(bridge.analyze).toHaveBeenCalledTimes(1);

    finish(analysis);
    expect(await screen.findByText('Plugin missing now:')).toBeTruthy();
    fireEvent.keyDown(input, { key: 'Enter' });
    expect(bridge.analyze).toHaveBeenCalledTimes(2);
  });
});

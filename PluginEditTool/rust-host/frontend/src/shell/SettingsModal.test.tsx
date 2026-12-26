import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import SettingsModal from './SettingsModal';

const baseSettings = {
  AiProvider: 'anthropic', hasAnthropicApiKey: false, Model: 'claude-sonnet-4-6',
  hasGeminiApiKey: false, GeminiModel: 'gemini-2.0-flash', ClaudeCodePath: '', OpenCodePath: '', OpenCodeModel: '', OllamaUrl: '',
  OllamaModel: '', OutputFolder: '', DataFolder: '', CkWikiPath: '',
  PapyrusCompilerPath: '', PapyrusBaseImports: '', FfmpegPath: '',
  XwmaEncodePath: '', Archive2Path: '', PronunciationDictionaryPath: '', ImageUpscalerPath: '',
};
const saveSettings = vi.fn<(payload: string) => Promise<string>>(async () => 'Saved');
const browseFolder = vi.fn<(title: string, current: string) => Promise<string>>(async () => '');

function stubSettings(overrides: Record<string, unknown>, settings?: Record<string, unknown>) {
  vi.stubGlobal('chrome', { webview: { hostObjects: { settings: {
    GetSettings: async () => JSON.stringify({ ...baseSettings, ...overrides }),
    SaveSettings: saveSettings,
    BrowseFolder: browseFolder,
    ...settings,
  } } } });
}

type Loc = { configured: string; detected: string; effective: string; exists: boolean; source: string };
const loc = (configured: string, detected: string, exists: boolean, source: string): Loc =>
  ({ configured, detected, effective: configured || detected, exists, source });
const detectHost = (locations: Record<string, Loc>) => ({ DetectToolLocations: async () => JSON.stringify(locations) });

function savedPayload(): Record<string, unknown> {
  return JSON.parse(saveSettings.mock.calls[0][0]) as Record<string, unknown>;
}

beforeEach(() => { vi.clearAllMocks(); browseFolder.mockReset(); browseFolder.mockResolvedValue(''); });
afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

describe('Settings API key labels', () => {
  it.each([
    ['anthropic', 'hasAnthropicApiKey', true, /configured/, /not set/],
    ['anthropic', 'hasAnthropicApiKey', false, /not set/, /configured/],
    ['gemini', 'hasGeminiApiKey', true, /configured/, /not set/],
    ['gemini', 'hasGeminiApiKey', false, /not set/, /configured/],
  ])('labels the %s key from %s=%s', async (provider, flag, value, shown, hidden) => {
    stubSettings({ AiProvider: provider, [flag]: value });
    render(<SettingsModal onClose={() => {}} />);
    expect(await screen.findByText(shown)).toBeTruthy();
    expect(screen.queryByText(hidden)).toBeNull();
  });
});

describe('Settings save payload', () => {
  it('omits both API key fields when the key inputs are blank', async () => {
    stubSettings({ AiProvider: 'anthropic', hasAnthropicApiKey: true });
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload()).not.toHaveProperty('AnthropicApiKey');
    expect(savedPayload()).not.toHaveProperty('GeminiApiKey');
  });

  it('includes a typed Anthropic key, trimmed, in the save payload', async () => {
    stubSettings({ AiProvider: 'anthropic', hasAnthropicApiKey: true });
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.change(await screen.findByPlaceholderText('leave blank to keep the current key'),
      { target: { value: '  sk-ant-typed  ' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().AnthropicApiKey).toBe('sk-ant-typed');
  });

  it('shows the saved New Plugin Folder and sends an edited one in the save payload', async () => {
    stubSettings({ NewPluginFolder: 'D:\\MO2\\mods\\Old' });
    render(<SettingsModal onClose={() => {}} />);
    const input = await screen.findByDisplayValue('D:\\MO2\\mods\\Old');
    fireEvent.change(input, { target: { value: 'D:\\MO2\\mods\\My Patches' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().NewPluginFolder).toBe('D:\\MO2\\mods\\My Patches');
  });

  it('shows the saved Previs Output Folder and sends an edited one in the save payload', async () => {
    stubSettings({ PrevisOutputFolder: 'D:\\MO2\\mods\\Previs Old' });
    render(<SettingsModal onClose={() => {}} />);
    const input = await screen.findByDisplayValue('D:\\MO2\\mods\\Previs Old');
    fireEvent.change(input, { target: { value: 'D:\\MO2\\mods\\Previs New' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().PrevisOutputFolder).toBe('D:\\MO2\\mods\\Previs New');
  });

  it('shows the saved Fallout 4 Folder and sends an edited one in the save payload', async () => {
    stubSettings({ Fallout4Path: 'C:\\Games\\Fallout 4' });
    render(<SettingsModal onClose={() => {}} />);
    const input = await screen.findByDisplayValue('C:\\Games\\Fallout 4');
    fireEvent.change(input, { target: { value: 'D:\\Steam\\Fallout 4' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().Fallout4Path).toBe('D:\\Steam\\Fallout 4');
  });
});

describe('Settings location auto-detection', () => {
  const locations = {
    dataFolder: loc('', 'D:\\Games\\Fallout 4\\Data', true, 'auto'),
    ffmpegPath: loc('C:\\tools\\ffmpeg.exe', 'C:\\bundled\\ffmpeg.exe', true, 'custom'),
    archive2Path: loc('X:\\old\\Archive2.exe', '', false, 'missing'),
  };

  it('shows the detected path and a status pill per field on open (regression: blank boxes with no resolved target)', async () => {
    stubSettings({ FfmpegPath: 'C:\\tools\\ffmpeg.exe', Archive2Path: 'X:\\old\\Archive2.exe' }, detectHost(locations));
    render(<SettingsModal onClose={() => {}} />);
    expect(await screen.findByPlaceholderText('D:\\Games\\Fallout 4\\Data')).toBeTruthy();
    expect(await screen.findByText('Auto-detected')).toBeTruthy();
    expect(screen.getAllByText('Custom')).toHaveLength(1);
    expect(screen.getAllByText('Not found')).toHaveLength(1);
    expect(screen.getAllByRole('button', { name: 'Use Auto' })).toHaveLength(1);
  });

  it('Auto-Detect All fills empty and missing fields only, and reports the count (regression: user overrides overwritten or fields left blank)', async () => {
    stubSettings({ FfmpegPath: 'C:\\tools\\ffmpeg.exe', CkWikiPath: 'Z:\\gone', Archive2Path: 'X:\\old\\Archive2.exe' },
      detectHost({ ...locations, ckWikiPath: loc('Z:\\gone', 'D:\\wiki', false, 'missing') }));
    render(<SettingsModal onClose={() => {}} />);
    await screen.findByText('Auto-detected');
    expect(screen.queryByDisplayValue('D:\\Games\\Fallout 4\\Data')).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Auto-Detect All' }));
    expect(await screen.findByDisplayValue('D:\\Games\\Fallout 4\\Data')).toBeTruthy();
    expect(screen.getByDisplayValue('D:\\wiki')).toBeTruthy();
    expect(screen.getByDisplayValue('C:\\tools\\ffmpeg.exe')).toBeTruthy();
    expect(screen.getByText('Detected 3 of 4 locations')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload()).toMatchObject({
      DataFolder: 'D:\\Games\\Fallout 4\\Data', CkWikiPath: 'D:\\wiki', FfmpegPath: 'C:\\tools\\ffmpeg.exe',
      Archive2Path: 'X:\\old\\Archive2.exe',
    });
  });

  it('Use Auto clears a custom override so the detected path takes over (regression: no way back to auto)', async () => {
    stubSettings({ FfmpegPath: 'C:\\tools\\ffmpeg.exe' }, detectHost(locations));
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Use Auto' }));
    expect(screen.queryByDisplayValue('C:\\tools\\ffmpeg.exe')).toBeNull();
    expect(screen.getByPlaceholderText('C:\\bundled\\ffmpeg.exe')).toBeTruthy();
    expect(screen.queryByText('Custom')).toBeNull();
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().FfmpegPath).toBe('');
  });

  it.each([
    ['is absent', undefined],
    ['rejects', { DetectToolLocations: async () => { throw new Error('boom'); } }],
    ['returns invalid JSON', { DetectToolLocations: async () => 'not json' }],
  ])('falls back to manual inputs when DetectToolLocations %s (regression: modal breaks without the native RPC)', async (_name, settings) => {
    stubSettings({ DataFolder: 'D:\\Manual\\Data' }, settings);
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.change(await screen.findByDisplayValue('D:\\Manual\\Data'), { target: { value: 'D:\\Edited\\Data' } });
    expect(screen.queryByText('Auto-detected')).toBeNull();
    expect(screen.queryByText('Not found')).toBeNull();
    if (!settings) expect((screen.getByRole('button', { name: 'Auto-Detect All' }) as HTMLButtonElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().DataFolder).toBe('D:\\Edited\\Data');
  });

  it('Browse still routes through BrowseFolder and fills the field', async () => {
    stubSettings({}, detectHost(locations));
    browseFolder.mockResolvedValueOnce('E:\\Picked\\Data');
    render(<SettingsModal onClose={() => {}} />);
    await screen.findAllByText('Auto-detected');
    fireEvent.click(screen.getAllByRole('button', { name: 'Browse' })[1]);
    expect(await screen.findByDisplayValue('E:\\Picked\\Data')).toBeTruthy();
    expect(browseFolder.mock.calls[0][0]).toBe('Choose the game Data folder to load plugins from');
  });
});

describe('Settings Papyrus Base Imports list', () => {
  it('adds, reorders and removes folders and saves the same ;-separated string (regression: list edits corrupt PapyrusBaseImports)', async () => {
    stubSettings({ PapyrusBaseImports: 'C:\\A;C:\\B' });
    browseFolder.mockResolvedValueOnce('C:\\C');
    render(<SettingsModal onClose={() => {}} />);
    expect(await screen.findByText('C:\\A')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Add folder…' }));
    expect(await screen.findByText('C:\\C')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Move up C:\\C' }));
    fireEvent.click(screen.getByRole('button', { name: 'Remove C:\\A' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().PapyrusBaseImports).toBe('C:\\C;C:\\B');
  });

  it('saves an empty string once every folder is removed', async () => {
    stubSettings({ PapyrusBaseImports: 'C:\\A' });
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Remove C:\\A' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().PapyrusBaseImports).toBe('');
  });
});

describe('Settings OpenCode provider', () => {
  it('loads OpenCode auth status and models and saves the chosen OpenCodeModel', async () => {
    const OpenCodeAuthStatus = vi.fn(async () => JSON.stringify({ ok: true, loggedIn: true, summary: 'Signed in (1 credential)' }));
    const ListOpenCodeModels = vi.fn(async () => JSON.stringify({
      ok: true,
      models: ['anthropic/claude-sonnet-4-5', 'openai/gpt-5'],
      error: '',
    }));
    const LoginOpenCode = vi.fn(async () => JSON.stringify({ ok: true, message: 'Opened login.' }));
    stubSettings(
      { AiProvider: 'opencode', OpenCodePath: 'opencode', OpenCodeModel: '' },
      { OpenCodeAuthStatus, ListOpenCodeModels, LoginOpenCode },
    );
    render(<SettingsModal onClose={() => {}} />);
    expect(await screen.findByText(/Signed in \(1 credential\)/)).toBeTruthy();
    const modelSelect = await screen.findByRole('combobox', { name: /OpenCode Model/i });
    fireEvent.change(modelSelect, { target: { value: 'openai/gpt-5' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    expect(savedPayload().OpenCodeModel).toBe('openai/gpt-5');
    fireEvent.click(screen.getByRole('button', { name: 'Sign in with OpenCode' }));
    await waitFor(() => expect(LoginOpenCode).toHaveBeenCalledWith('opencode'));
  });

  it('shows why installing the MCP server in OpenCode failed', async () => {
    const InstallOpenCodeMcp = vi.fn(async () => { throw new Error('config locked'); });
    stubSettings({ AiProvider: 'opencode' }, { InstallOpenCodeMcp });
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Install MCP in OpenCode' }));
    expect(await screen.findByText(/config locked/)).toBeTruthy();
  });
});

describe('Settings host failures', () => {
  it('shows a failed load and offers no Save button', async () => {
    stubSettings({}, { GetSettings: async () => { throw new Error('locked'); } });
    render(<SettingsModal onClose={() => {}} />);
    expect(await screen.findByText(/Failed to load settings: .*locked/)).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Save' })).toBeNull();
  });

  it('shows why a save failed', async () => {
    stubSettings({});
    saveSettings.mockRejectedValueOnce(new Error('disk full'));
    render(<SettingsModal onClose={() => {}} />);
    fireEvent.click(await screen.findByRole('button', { name: 'Save' }));
    expect(await screen.findByText(/Save failed: .*disk full/)).toBeTruthy();
  });
});

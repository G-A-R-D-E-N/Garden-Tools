import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import ChatPanel from './ChatPanel';

const saveSettings = vi.fn<(payload: string) => Promise<string>>(async () => 'Settings saved.');
const loginOpenCode = vi.fn<(path: string) => Promise<string>>(async () =>
  JSON.stringify({ ok: true, message: 'Opened OpenCode login terminal.' }),
);
const installOpenCodeMcp = vi.fn<(model?: string, mode?: string) => Promise<string>>(async () =>
  JSON.stringify({ ok: true, message: 'Installed fo4editor MCP in ~/.config/opencode/opencode.json.' }),
);

function stubSettingsHost() {
  vi.stubGlobal('chrome', {
    webview: {
      hostObjects: {
        settings: {
          GetSettings: async () => JSON.stringify({ OpenCodePath: 'opencode', OpenCodeModel: 'anthropic/claude-sonnet-4-5' }),
          SaveSettings: saveSettings,
          OpenCodeAuthStatus: async () => JSON.stringify({ ok: true, loggedIn: true, summary: 'Signed in (1 credential)' }),
          ListOpenCodeModels: async () => JSON.stringify({
            ok: true,
            models: ['anthropic/claude-sonnet-4-5', 'openai/gpt-5'],
            error: '',
          }),
          LoginOpenCode: loginOpenCode,
          InstallOpenCodeMcp: installOpenCodeMcp,
        },
      },
    },
  });
}

beforeEach(() => { vi.clearAllMocks(); });
afterEach(() => { cleanup(); vi.unstubAllGlobals(); Reflect.deleteProperty(navigator, 'clipboard'); });

describe('ChatPanel OpenCode login and model picker', () => {
  it('loads OpenCode auth and models, saves a newly selected model, and launches login', async () => {
    stubSettingsHost();
    render(<ChatPanel />);

    expect(await screen.findByText(/Signed in \(1 credential\)/)).toBeTruthy();
    const select = await screen.findByRole('combobox');
    fireEvent.change(select, { target: { value: 'openai/gpt-5' } });
    await waitFor(() => expect(saveSettings).toHaveBeenCalledTimes(1));
    const saved = JSON.parse(saveSettings.mock.calls[0][0]) as Record<string, unknown>;
    expect(saved).not.toHaveProperty('AiProvider');
    expect(saved.OpenCodeModel).toBe('openai/gpt-5');

    fireEvent.click(screen.getByRole('button', { name: /Switch \/ Add Provider/i }));
    await waitFor(() => expect(loginOpenCode).toHaveBeenCalledWith('opencode'));

    fireEvent.click(screen.getByRole('button', { name: /Install MCP in OpenCode/i }));
    await waitFor(() => expect(installOpenCodeMcp).toHaveBeenCalledWith('openai/gpt-5', 'attach'));
    expect(await screen.findByText(/Installed fo4editor MCP/)).toBeTruthy();
  });

  it('still renders OpenCode controls when the HTTP bridge flag is set', async () => {
    (window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean }).__FO4IDE_HTTP_BRIDGE__ = true;
    try {
      stubSettingsHost();
      render(<ChatPanel />);
      expect(await screen.findByText(/Signed in \(1 credential\)/)).toBeTruthy();
      expect(screen.getByRole('button', { name: /Install MCP in OpenCode/i })).toBeTruthy();
    } finally {
      delete (window as unknown as { __FO4IDE_HTTP_BRIDGE__?: boolean }).__FO4IDE_HTTP_BRIDGE__;
    }
  });

  it('keeps an unlisted saved model visible and reports SaveSettings failure strings', async () => {
    saveSettings.mockResolvedValueOnce('Save failed: disk full');
    vi.stubGlobal('chrome', {
      webview: {
        hostObjects: {
          settings: {
            GetSettings: async () => JSON.stringify({ OpenCodePath: 'opencode', OpenCodeModel: 'custom/local' }),
            SaveSettings: saveSettings,
            OpenCodeAuthStatus: async () => JSON.stringify({ ok: true, loggedIn: true, summary: 'Signed in (1 credential)' }),
            ListOpenCodeModels: async () => JSON.stringify({ ok: true, models: ['openai/gpt-5'], error: '' }),
            LoginOpenCode: loginOpenCode,
            InstallOpenCodeMcp: installOpenCodeMcp,
          },
        },
      },
    });
    render(<ChatPanel />);
    const select = (await screen.findByRole('combobox')) as HTMLSelectElement;
    expect(select.value).toBe('custom/local');
    expect(screen.getByRole('option', { name: /custom\/local \(custom\)/ })).toBeTruthy();

    fireEvent.change(select, { target: { value: 'openai/gpt-5' } });
    expect(await screen.findByText(/Save failed: disk full/)).toBeTruthy();
  });

});

describe('ChatPanel copy, install and save failures', () => {
  it('says why a copy to the clipboard failed', async () => {
    stubSettingsHost();
    const writeText = vi.fn(async () => { throw new Error('write denied'); });
    Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
    render(<ChatPanel />);
    fireEvent.click(screen.getByRole('button', { name: /Copy command/ }));
    expect(await screen.findByText('Copy failed: write denied')).toBeTruthy();
  });

  it('shows why installing the MCP server in OpenCode failed, for a rejection and for an ok:false reply', async () => {
    installOpenCodeMcp
      .mockRejectedValueOnce(new Error('config locked'))
      .mockResolvedValueOnce(JSON.stringify({ ok: false, message: 'opencode.json is not valid JSON' }));
    stubSettingsHost();
    render(<ChatPanel />);
    expect(await screen.findByText(/Signed in \(1 credential\)/)).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Install MCP in OpenCode/i }));
    expect(await screen.findByText(/Install failed: config locked/)).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: /Install MCP in OpenCode/i }));
    expect(await screen.findByText(/opencode\.json is not valid JSON/)).toBeTruthy();
  });

  it('displays settings load failure and disables copying OpenCode config', async () => {
    vi.stubGlobal('chrome', {
      webview: {
        hostObjects: {
          settings: {
            GetSettings: async () => { throw new Error('bridge offline'); },
            SaveSettings: saveSettings,
            OpenCodeAuthStatus: async () => JSON.stringify({ ok: true, loggedIn: false, summary: 'Not signed in' }),
            ListOpenCodeModels: async () => JSON.stringify({ ok: true, models: [], error: '' }),
          },
        },
      },
    });
    render(<ChatPanel />);
    expect(await screen.findByText(/Could not load settings: bridge offline/)).toBeTruthy();
    expect((screen.getByRole('button', { name: /Copy OpenCode config/i }) as HTMLButtonElement).disabled).toBe(true);
  });

  it('persists a revert back to the original model when blurred while a prior save is in flight', async () => {
    let resolveFirstSave!: (value: string) => void;
    const deferredSave = vi.fn<(payload: string) => Promise<string>>()
      .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirstSave = resolve; }))
      .mockResolvedValueOnce('Settings saved.');

    vi.stubGlobal('chrome', {
      webview: {
        hostObjects: {
          settings: {
            GetSettings: async () => JSON.stringify({ OpenCodePath: 'opencode', OpenCodeModel: 'provider/model-a' }),
            SaveSettings: deferredSave,
            OpenCodeAuthStatus: async () => JSON.stringify({ ok: true, loggedIn: true, summary: 'Signed in (1 credential)' }),
            ListOpenCodeModels: async () => JSON.stringify({ ok: true, models: [], error: '' }),
          },
        },
      },
    });

    render(<ChatPanel />);
    const input = (await screen.findByPlaceholderText(/provider\/model/i)) as HTMLInputElement;
    await waitFor(() => expect(input.value).toBe('provider/model-a'));

    fireEvent.change(input, { target: { value: 'provider/model-b' } });
    fireEvent.blur(input);
    await waitFor(() => expect(deferredSave).toHaveBeenCalledTimes(1));

    fireEvent.change(input, { target: { value: 'provider/model-a' } });
    fireEvent.blur(input);

    resolveFirstSave('Settings saved.');
    await waitFor(() => expect(deferredSave).toHaveBeenCalledTimes(2));
    expect(JSON.parse(deferredSave.mock.calls[0][0])).toEqual({ OpenCodeModel: 'provider/model-b' });
    expect(JSON.parse(deferredSave.mock.calls[1][0])).toEqual({ OpenCodeModel: 'provider/model-a' });
    expect(await screen.findByText(/Model set to provider\/model-a/)).toBeTruthy();
  });
});

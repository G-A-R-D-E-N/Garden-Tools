import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import '../i18n';
import MainShell from './MainShell';

vi.mock('./SettingsModal', () => ({ default: () => <div /> }));

beforeEach(() => {
  localStorage.clear();
  localStorage.setItem('fo4ide.onboarding.v1.done', '1');
  vi.stubGlobal('chrome', {
    webview: {
      addEventListener: vi.fn(),
      removeEventListener: vi.fn(),
      hostObjects: {
        appInterop: {
          GetPlugins: vi.fn(async () => '[]'),
          GetMo2Status: vi.fn(async () => JSON.stringify({})),
        },
        backend: {
          GetRecordTypeIndex: vi.fn(async () => '[]'),
          GetLoadOrderSummary: vi.fn(async () => JSON.stringify({ TotalRecords: 0, PluginCount: 0, Plugins: [] })),
        },
      },
    },
  });
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('MainShell Show me tour', () => {
  it('opens the lesson target as a one-step tour and returns to the Tutorial tab when it ends', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    fireEvent.click(screen.getByRole('button', { name: 'Help' }));
    fireEvent.click(await screen.findByRole('button', { name: /Open the Tutorial/ }));
    expect(await screen.findByRole('region', { name: 'Tutorial' })).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Show me: Show the Records toolbar/ }));
    const tour = await screen.findByRole('region', { name: 'FO4IDE guided walkthrough' });
    expect(tour.textContent).toContain('Records toolbar');
    expect(screen.queryByRole('region', { name: 'Tutorial' })).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: 'Skip tour' }));
    expect(screen.queryByRole('region', { name: 'FO4IDE guided walkthrough' })).toBeNull();
    expect(await screen.findByRole('region', { name: 'Tutorial' })).toBeTruthy();
  });
});

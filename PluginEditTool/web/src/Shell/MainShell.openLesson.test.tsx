import { act, cleanup, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import '../i18n';
import { lessons } from '../tutorial/lessons';
import { OPEN_LESSON_EVENT } from '../tutorial/openLesson';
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

describe('MainShell open-lesson request', () => {
  it('opens the Tutorial tab at the requested lesson and moves to another one on a second request', async () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    const open = (id: string) => act(() => { window.dispatchEvent(new CustomEvent(OPEN_LESSON_EVENT, { detail: { id } })); });

    open(lessons[2].id);
    expect((await screen.findByRole('heading', { level: 1 })).textContent).toBe(lessons[2].title);

    open(lessons[4].id);
    expect((await screen.findByRole('heading', { level: 1, name: lessons[4].title })).textContent).toBe(lessons[4].title);
  });

  it('ignores a request without a lesson id', () => {
    render(<DialogProvider><MainShell /></DialogProvider>);
    act(() => { window.dispatchEvent(new CustomEvent(OPEN_LESSON_EVENT, { detail: {} })); });
    expect(screen.queryByRole('region', { name: 'Tutorial' })).toBeNull();
  });
});

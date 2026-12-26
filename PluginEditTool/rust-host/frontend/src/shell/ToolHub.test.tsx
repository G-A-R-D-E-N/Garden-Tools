import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import ToolHub from './ToolHub';
import WelcomeDialog from './WelcomeDialog';
import { setAppLanguage } from '../i18n';

const INVITE_URL = 'https://discord.gg/cGJWkWBfPC';

beforeEach(() => setAppLanguage('en'));
afterEach(() => { cleanup(); vi.unstubAllGlobals(); localStorage.clear(); });

function renderHome() {
  render(
    <ToolHub debugChecksOn={false} openTabs={[]} pluginCount={0} totalRecords={0} mo2Loaded={false}
      onSelectMenu={vi.fn()} onOpenLoadGame={vi.fn()} onOpenRecords={vi.fn()} onStartTour={vi.fn()} />,
  );
  return screen.getByRole('link', { name: 'Join the Garden Engine project' });
}

describe('home page community link', () => {
  // Regression: a plain new-tab link does nothing in the desktop webview.
  it('asks the desktop host to open the invite and keeps the app window where it is', () => {
    const invoke = vi.fn(async () => undefined);
    vi.stubGlobal('__TAURI__', { core: { invoke } });
    const link = renderHome();

    expect(fireEvent.click(link)).toBe(false);
    expect(fireEvent(link, new MouseEvent('auxclick', { bubbles: true, cancelable: true, button: 1 }))).toBe(false);
    expect(invoke.mock.calls).toEqual([['open_community_invite'], ['open_community_invite']]);
    // The webview's own "Open Link" menu entry would load the invite inside the app window.
    expect(fireEvent.contextMenu(link)).toBe(false);
  });

  // Regression: without a desktop host the link must still work as an ordinary new-tab link.
  it('stays an ordinary new-tab link in a plain browser', () => {
    const link = renderHome();

    expect(link.getAttribute('href')).toBe(INVITE_URL);
    expect(link.getAttribute('target')).toBe('_blank');
    expect(fireEvent.click(link)).toBe(true);
    expect(fireEvent.contextMenu(link)).toBe(true);
  });

  // Regression: the popup's Discord button bypasses the host and does nothing in the desktop app.
  it('opens the invite from the welcome popup through the desktop host', () => {
    const invoke = vi.fn(async () => undefined);
    vi.stubGlobal('__TAURI__', { core: { invoke } });
    render(<WelcomeDialog onClose={vi.fn()} />);

    expect(fireEvent.click(screen.getByRole('link', { name: 'Join the Garden Engine project' }))).toBe(false);
    expect(invoke.mock.calls).toEqual([['open_community_invite']]);
  });

  // Regression: a slow failure from an earlier click reports an error after a later click succeeded.
  it('ignores a failure from a superseded attempt', async () => {
    let failFirst: (reason: Error) => void = () => undefined;
    const invoke = vi.fn<() => Promise<void>>()
      .mockImplementationOnce(() => new Promise<void>((_, reject) => { failFirst = reject; }))
      .mockResolvedValue(undefined);
    vi.stubGlobal('__TAURI__', { core: { invoke } });
    const link = renderHome();

    fireEvent.click(link);
    fireEvent.click(link);
    await act(async () => { failFirst(new Error('late')); });

    expect(screen.queryByRole('alert')).toBeNull();
  });

  // Regression: a host that cannot start a browser must not fail silently.
  it('shows the address when the host cannot open it', async () => {
    vi.stubGlobal('__TAURI__', { core: { invoke: vi.fn(async () => { throw new Error('no browser'); }) } });

    fireEvent.click(renderHome());

    expect((await screen.findByRole('alert')).textContent).toContain(INVITE_URL);
  });
});

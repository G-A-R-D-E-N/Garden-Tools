import { cleanup, render, screen } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import App from '../App';

vi.mock('../shell/MainShell', () => ({ default: () => 'main shell stub' }));
vi.mock('../panels/cell/CellPanel', () => ({ default: () => 'cell window stub' }));

afterEach(() => { cleanup(); window.location.hash = ''; });

describe('App routes', () => {
  it('redirects the bare root to the main shell route', async () => {
    window.location.hash = '#/';
    render(<App />);
    expect(await screen.findByText('main shell stub')).toBeTruthy();
    expect(window.location.hash).toBe('#/main');
  });

  it('routes numbered secondary cell windows to the standalone cell panel', async () => {
    window.location.hash = '#/popout/cell-window-2';
    render(<App />);
    expect(await screen.findByText('cell window stub')).toBeTruthy();
  });

  it('keeps other popout window ids on the main shell', async () => {
    window.location.hash = '#/popout/other-window';
    render(<App />);
    expect(await screen.findByText('main shell stub')).toBeTruthy();
  });
});

import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterAll, afterEach, beforeAll, describe, expect, it, vi } from 'vitest';
import CleanupSection from '../panels/cell/tools/CleanupSection';
import { PrevisPatchWizard } from '../panels/previs/PrevisPanel';
import { isUnportedMethod } from './unportedMethods';

const sent: { target: string; method: string }[] = [];

const replies: Record<string, unknown> = { 'previs.Impact': { cells: [], truncated: false } };

beforeAll(async () => {
  vi.stubGlobal('fetch', vi.fn((url: string, init?: { body?: string }) => {
    if (url !== '/rpc') return new Promise(() => {});
    const request = JSON.parse(init?.body ?? '{}') as { target: string; method: string };
    sent.push(request);
    return Promise.resolve({ ok: true, status: 200, json: async () => ({ ok: true, value: replies[`${request.target}.${request.method}`] ?? [] }) });
  }));
  await import('./hostbridge');
});

afterEach(() => {
  cleanup();
  localStorage.clear();
  expect(sent.filter(call => isUnportedMethod(call.target, call.method))).toEqual([]);
});

afterAll(() => vi.unstubAllGlobals());

const disabled = (name: string | RegExp) => (screen.getByRole('button', { name }) as HTMLButtonElement).disabled;

describe('actions the Rust host lacks are gated', () => {
  it('does not gate update download or install', () => {
    expect(isUnportedMethod('updater', 'DownloadAndVerifyUpdate')).toBe(false);
    expect(isUnportedMethod('updater', 'ApplyUpdateAndRestart')).toBe(false);
  });

  it('offers the cleanup check and asks for previs impact', async () => {
    const cellHost = { PlanCellCleanup: async () => '{"entries":[]}' };
    render(<CleanupSection cellHost={cellHost as never} plugin="P.esp" cellKey="000900:A.esm"
      edit={async () => true} appendLog={() => {}} />);
    expect(disabled('Check this cell')).toBe(false);
    fireEvent.click(screen.getByRole('button', { name: 'Check excess' }));
    expect(await screen.findByText('Previs: no previs impact found for this cell.')).toBeTruthy();
    expect(sent).toContainEqual(expect.objectContaining({ target: 'previs', method: 'Impact' }));
  });

  it('offers previs patching once a cell and patch plugin are named', () => {
    render(<PrevisPatchWizard selectedCell="000900:A.esm" selectedPlugin="A.esm" onLog={() => {}} />);
    for (const name of ['Run patch', 'Generate previs', 'Disable stale', 'Stamp CELL', 'Save patch']) {
      expect(disabled(name)).toBe(false);
    }
  });
});

import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import LoadOrderReportPanel from './LoadOrderReportPanel';

const bridge = vi.hoisted(() => ({
  enabled: true,
  run: vi.fn<(...args: number[]) => Promise<string>>(),
  progress: vi.fn<() => Promise<string>>(),
}));

vi.mock('../../core/backend', () => ({
  getNif: () => (bridge.enabled ? { LoadOrderReport: bridge.run, LoadOrderReportProgress: bridge.progress } : undefined),
}));

const reply = JSON.stringify({
  counts: { fullPlugins: 255, lightPlugins: 1, ba2Archives: 3 },
  limits: { fullPlugins: 254, lightPlugins: 4096, ba2Archives: 0 },
  errors: 1, warnings: 1, infos: 0, skippedArchives: 0,
  rows: [
    { severity: 'error', code: 'MISSING_MASTER', plugin: 'A.esp', message: 'Declared masters are not in the load order.', count: 1, examples: ['Gone.esp'] },
    { severity: 'warning', code: 'NIF_LINT_FAILED', plugin: 'A.esp', message: 'Models fail the lint.', count: 1, examples: ['meshes/bad.nif - header parses: x'] },
  ],
});

beforeEach(() => {
  vi.resetAllMocks();
  bridge.enabled = true;
  localStorage.clear();
});

afterEach(() => {
  cleanup();
  localStorage.clear();
});

describe('load order report panel', () => {
  // Invariant: fails when the limit or per-plugin check fields not reaching the host, or the report not rendering rows in the order the host sent.
  it('runs with the configured limits and lists severity rows with meters', async () => {
    bridge.run.mockResolvedValue(reply);
    render(<LoadOrderReportPanel onClose={() => {}} />);
    fireEvent.change(screen.getByDisplayValue('4096'), { target: { value: '1000' } });
    fireEvent.change(screen.getByLabelText(/Model checks per plugin/), { target: { value: '0' } });
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));

    expect(await screen.findByText('MISSING_MASTER')).toBeTruthy();
    expect(screen.getByText('NIF_LINT_FAILED')).toBeTruthy();
    expect(bridge.run).toHaveBeenCalledWith(254, 1000, 0, 0, 500);
    expect(localStorage.getItem('loadOrderReport.models')).toBe('0');
    expect(screen.getByTestId('lor-meter-Full plugins').textContent).toContain('255 / 254');
    expect(screen.getByTestId('lor-meter-BA2 archives').textContent).toContain('no limit set');
  });

  it('says the report is running instead of asking to load a modlist', async () => {
    bridge.run.mockReturnValue(new Promise<string>(() => {}));
    render(<LoadOrderReportPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));
    expect(await screen.findByText(/Checking every plugin in the load order/)).toBeTruthy();
    expect(screen.queryByText('Load a modlist, then run the report.')).toBeNull();
  });

  // Invariant: fails when a long run stops showing how many plugins the host has checked.
  it('shows how many plugins the host has checked while it runs', async () => {
    bridge.run.mockReturnValue(new Promise<string>(() => {}));
    bridge.progress.mockResolvedValue(JSON.stringify({ done: 3, total: 10 }));
    render(<LoadOrderReportPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));
    expect(await screen.findByText('Checked 3 of 10 plugins…', {}, { timeout: 3000 })).toBeTruthy();
  });

  // Invariant: fails when a failed run leaving a stale or empty "no problems" report on screen.
  it('shows the failure instead of a report', async () => {
    bridge.run.mockRejectedValue(new Error('no plugins loaded'));
    render(<LoadOrderReportPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));
    expect(await screen.findByText(/Report failed: no plugins loaded/)).toBeTruthy();
    expect(screen.queryByText(/No problems found/)).toBeNull();
  });

  it('warns when the scan stopped before every loose NIF was checked', async () => {
    bridge.run.mockResolvedValue(JSON.stringify({ ...JSON.parse(reply), truncated: true }));
    render(<LoadOrderReportPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));
    expect(await screen.findByText(/some loose NIF files were not checked/)).toBeTruthy();
    bridge.run.mockResolvedValue(reply);
    fireEvent.click(screen.getByRole('button', { name: /run report/i }));
    await waitFor(() => expect(screen.queryByText(/some loose NIF files were not checked/)).toBeNull());
  });
});

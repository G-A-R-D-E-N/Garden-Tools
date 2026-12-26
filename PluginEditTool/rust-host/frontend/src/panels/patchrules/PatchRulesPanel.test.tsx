import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import PatchRulesPanel from './PatchRulesPanel';

const preview = {
  recordsMatched: 1, changeCount: 1, unchanged: 0, skippedCount: 0, truncated: false, skipped: [],
  rows: [{ formKey: '000800:Mod.esp', editorId: 'Gun', signature: 'WEAP', plugin: 'Mod.esp', rule: 'r', field: 'WEAP\\BaseDamage', oldValue: '10', newValue: '15' }],
};

function installBackend() {
  const backend = {
    PatchRulesPreview: vi.fn(async () => preview),
    PatchRulesApply: vi.fn(async () => "Patch rules applied to 1 record(s) in 'Patch Rules.esp'. SavePlugin to persist."),
    SavePlugin: vi.fn(async () => 'saved'),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend } } } });
  return backend;
}

beforeEach(() => localStorage.clear());
afterEach(() => { cleanup(); vi.restoreAllMocks(); });

function fillRule() {
  fireEvent.change(screen.getByLabelText('Record types'), { target: { value: 'WEAP' } });
  fireEvent.change(screen.getByLabelText('Field'), { target: { value: 'WEAP\\BaseDamage' } });
  fireEvent.change(screen.getByLabelText('Factor'), { target: { value: '1.5' } });
}

describe('PatchRulesPanel', () => {
  it('blocks the preview until a record type is chosen', () => {
    installBackend();
    render(<PatchRulesPanel onClose={() => undefined} />);
    expect((screen.getByRole('button', { name: /Preview/ }) as HTMLButtonElement).disabled).toBe(true);
    expect(screen.getByText(/choose at least one record type/)).toBeTruthy();
  });

  it('saves the rule set as a JSON file named after the set', async () => {
    // Invariant: fails when Save to file writes nothing or drops the rules.
    installBackend();
    let blob: Blob | undefined;
    vi.spyOn(URL, 'createObjectURL').mockImplementation((b: Blob | MediaSource) => { blob = b as Blob; return 'blob:x'; });
    vi.spyOn(URL, 'revokeObjectURL').mockImplementation(() => undefined);
    const click = vi.spyOn(HTMLAnchorElement.prototype, 'click').mockImplementation(function (this: HTMLAnchorElement) {
      expect(this.download).toBe('Weapons.json');
    });
    render(<PatchRulesPanel onClose={() => undefined} />);
    fillRule();
    fireEvent.change(screen.getByLabelText('Rule set name'), { target: { value: 'Weapons' } });
    fireEvent.click(screen.getByRole('button', { name: /Save to file/ }));
    expect(click).toHaveBeenCalledTimes(1);
    const saved = JSON.parse(await blob!.text());
    expect(saved.name).toBe('Weapons');
    expect(JSON.stringify(saved.rules)).toContain('BaseDamage');
  });

  it('previews the rule JSON for the patch plugin and shows old and new values', async () => {
    const backend = installBackend();
    render(<PatchRulesPanel onClose={() => undefined} />);
    fillRule();
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    expect(await screen.findByText('15')).toBeTruthy();
    const call = backend.PatchRulesPreview.mock.calls[0] as unknown as [string, string, string, number];
    expect(JSON.parse(call[0]).rules[0].actions[0]).toMatchObject({ kind: 'multiply', field: 'WEAP\\BaseDamage', value: '1.5' });
    expect(call[2]).toBe('Patch Rules.esp');
    expect(backend.PatchRulesApply).not.toHaveBeenCalled();
  });

  it('allows Apply only for the previewed rules and writes nothing before it', async () => {
    const backend = installBackend();
    render(<PatchRulesPanel onClose={() => undefined} />);
    fillRule();
    const applyButton = () => screen.getByRole('button', { name: /Apply to patch plugin/ }) as HTMLButtonElement;
    expect(applyButton().disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await screen.findByText('15');
    expect(applyButton().disabled).toBe(false);

    fireEvent.change(screen.getByLabelText('Factor'), { target: { value: '3' } });
    expect(applyButton().disabled).toBe(true);

    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    await screen.findByText('15');
    fireEvent.click(applyButton());
    await waitFor(() => expect(backend.PatchRulesApply).toHaveBeenCalledTimes(1));
    expect(await screen.findByText(/Patch rules applied to 1 record/)).toBeTruthy();
  });

  it('shows a refused preview as an error and keeps Apply off', async () => {
    const backend = installBackend();
    backend.PatchRulesPreview.mockRejectedValueOnce(new Error('PatchRuleInvalid: rule r: bad regex'));
    render(<PatchRulesPanel onClose={() => undefined} />);
    fillRule();
    fireEvent.click(screen.getByRole('button', { name: /Preview/ }));
    expect(await screen.findByText(/bad regex/)).toBeTruthy();
    expect((screen.getByRole('button', { name: /Apply to patch plugin/ }) as HTMLButtonElement).disabled).toBe(true);
  });
});

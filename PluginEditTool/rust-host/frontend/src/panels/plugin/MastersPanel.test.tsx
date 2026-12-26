import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { Backend, MastersHost, RecordsHost, VwdFromMeshesResult } from '../../core/backend';
import MastersPanel from './MastersPanel';

const listing = JSON.stringify({
  pluginName: 'Mod.esp', light: false,
  masters: [{ name: 'Fallout4.esm', size: 1, used: true }, { name: 'Unused.esm', size: 1, used: false }],
});

function installHost(): MastersHost {
  const host: MastersHost = {
    GetPlugins: vi.fn(async () => JSON.stringify(['Mod.esp', 'Other.esp'])),
    List: vi.fn(async () => listing),
    Reorder: vi.fn(async () => ''),
    SetMaster: vi.fn(async () => ''),
    SetLight: vi.fn(async () => ''),
    CleanUnused: vi.fn(async (_plugin: string, apply: boolean) => apply
      ? 'Removed unused master(s) from Mod.esp: Unused.esm. SavePlugin to persist.'
      : 'DRY RUN: would remove unused master(s) from Mod.esp: Unused.esm.'),
    SavePlugin: vi.fn(async () => 'Saved Mod.esp'),
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { masters: host } } } });
  return host;
}

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('MastersPanel Clean Masters', () => {
  it('previews unused masters before removing them and enables Save Plugin afterwards', async () => {
    const host = installHost();
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Unused.esm');
    const save = screen.getByText('Save Plugin').closest('button')!;
    expect(save.disabled).toBe(true);

    fireEvent.click(screen.getByText('Clean Masters'));
    await screen.findByText('DRY RUN: would remove unused master(s) from Mod.esp: Unused.esm.');
    expect(host.CleanUnused).toHaveBeenCalledWith('Mod.esp', false);

    fireEvent.click(screen.getByText('Remove them'));
    await waitFor(() => expect(host.CleanUnused).toHaveBeenCalledWith('Mod.esp', true));
    await waitFor(() => expect(screen.getByText('Save Plugin').closest('button')!.disabled).toBe(false));

    host.SavePlugin = vi.fn(async () => JSON.stringify({ ok: true, plugin: 'Mod.esp' }));
    fireEvent.click(screen.getByText('Save Plugin'));
    await screen.findByText(/saved Mod\.esp/);
  });
});

describe('MastersPanel unsaved edit session', () => {
  it('keeps Save Plugin enabled when the loaded masters come from an edited session', async () => {
    const host = installHost();
    host.List = vi.fn(async () => JSON.stringify({ ...JSON.parse(listing) as object, light: true, dirty: true }));
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Unused.esm');
    expect(screen.getByText('Save Plugin').closest('button')!.disabled).toBe(false);
  });
});

describe('MastersPanel Load button after a switch while an operation is pending', () => {
  const pendingForOther = () => new Promise<string>(() => {});

  it('keeps the Load button busy when a light toggle for the previous plugin resolves after a switch', async () => {
    const host = installHost();
    let resolveSetLight: (value: string) => void = () => {};
    host.SetLight = vi.fn(() => new Promise<string>(resolve => { resolveSetLight = resolve; }));
    host.List = vi.fn(async (name: string) => (name === 'Mod.esp' ? listing : pendingForOther()));
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Fallout4.esm');
    fireEvent.click(screen.getByLabelText('Light plugin (ESL)'));
    expect(host.SetLight).toHaveBeenCalledWith('Mod.esp', true);

    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getByRole('combobox'), { target: { value: 'Other.esp' } });
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Loading…');
    await act(async () => { resolveSetLight('Could not set the ESL flag on Mod.esp'); });

    expect((screen.getByText('Loading…').closest('button') as HTMLButtonElement).disabled).toBe(true);
  });

  it('keeps the Load button busy when a reorder for the previous plugin resolves after a switch', async () => {
    const host = installHost();
    let resolveReorder: (value: string) => void = () => {};
    host.Reorder = vi.fn(() => new Promise<string>(resolve => { resolveReorder = resolve; }));
    const twoMasters = JSON.stringify({
      pluginName: 'Mod.esp', light: false,
      masters: [{ name: 'Fallout4.esm', size: 1, used: true }, { name: 'DLC.esm', size: 2, used: true }],
    });
    host.List = vi.fn(async (name: string) => (name === 'Mod.esp' ? twoMasters : pendingForOther()));
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('DLC.esm');
    fireEvent.click(screen.getAllByTitle('Move down')[0]);
    fireEvent.click(screen.getByText('Apply New Order'));
    expect(host.Reorder).toHaveBeenCalledWith('Mod.esp', JSON.stringify(['DLC.esm', 'Fallout4.esm']));

    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getByRole('combobox'), { target: { value: 'Other.esp' } });
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Loading…');
    await act(async () => { resolveReorder('Wrote Mod.esp'); });

    expect((screen.getByText('Loading…').closest('button') as HTMLButtonElement).disabled).toBe(true);
  });

  it('keeps the Load button busy when a clean preview for the previous plugin resolves after a switch', async () => {
    const host = installHost();
    let resolveClean: (value: string) => void = () => {};
    host.CleanUnused = vi.fn(() => new Promise<string>(resolve => { resolveClean = resolve; }));
    host.List = vi.fn(async (name: string) => (name === 'Mod.esp' ? listing : pendingForOther()));
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);

    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Unused.esm');
    fireEvent.click(screen.getByText('Clean Masters'));
    expect(host.CleanUnused).toHaveBeenCalledWith('Mod.esp', false);

    await screen.findByRole('option', { name: 'Other.esp' });
    fireEvent.change(screen.getByRole('combobox'), { target: { value: 'Other.esp' } });
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Loading…');
    await act(async () => { resolveClean('DRY RUN: would remove unused master(s) from Mod.esp: Unused.esm.'); });

    expect((screen.getByText('Loading…').closest('button') as HTMLButtonElement).disabled).toBe(true);
  });
});

describe('MastersPanel plugin list', () => {
  it('shows a failed plugin list read instead of an empty list', async () => {
    const host = installHost();
    host.GetPlugins = vi.fn(async () => { throw new Error('list offline'); });
    render(<MastersPanel onClose={() => {}} />);
    await screen.findByText('Could not list plugins: list offline');
  });
});

describe('MastersPanel Sort masters', () => {
  it('reorders the masters by load order and enables Apply New Order without writing (regression: manual-only reorder)', async () => {
    const host = installHost();
    host.List = vi.fn(async () => JSON.stringify({
      pluginName: 'Mod.esp', light: false,
      masters: [{ name: 'B.esm', size: 1, used: true }, { name: 'Fallout4.esm', size: 1, used: true }],
    }));
    const hostObjects = (window as unknown as { chrome: { webview: { hostObjects: Record<string, unknown> } } }).chrome.webview.hostObjects;
    hostObjects.backend = {
      GetActivePlugins: vi.fn(async () => JSON.stringify([{ Name: 'Fallout4.esm', LoadOrder: 0 }, { Name: 'B.esm', LoadOrder: 1 }])),
    };
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('B.esm');

    fireEvent.click(screen.getByText('Sort masters'));
    await waitFor(() => expect(screen.getByText('Apply New Order').closest('button')!.disabled).toBe(false));
    const names = Array.from(document.querySelectorAll('.masters-name')).map(n => n.textContent);
    expect(names).toEqual(['Fallout4.esm', 'B.esm']);
    expect(host.Reorder).not.toHaveBeenCalled();
  });

  it('applies the sorted order and enables Save Plugin when native answers that the reorder is staged', async () => {
    const host = installHost();
    host.List = vi.fn(async () => JSON.stringify({
      pluginName: 'Mod.esp', light: false,
      masters: [{ name: 'B.esm', size: 1, used: true }, { name: 'Fallout4.esm', size: 1, used: true }],
    }));
    host.Reorder = vi.fn(async () => 'Reordered masters in Mod.esp. SavePlugin to persist.');
    const hostObjects = (window as unknown as { chrome: { webview: { hostObjects: Record<string, unknown> } } }).chrome.webview.hostObjects;
    hostObjects.backend = {
      GetActivePlugins: vi.fn(async () => JSON.stringify([{ Name: 'Fallout4.esm', LoadOrder: 0 }, { Name: 'B.esm', LoadOrder: 1 }])),
    };
    localStorage.setItem('masters.plugin', 'Mod.esp');
    render(<MastersPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('B.esm');
    expect(screen.getByText('Save Plugin').closest('button')!.disabled).toBe(true);

    fireEvent.click(screen.getByText('Sort masters'));
    await waitFor(() => expect(screen.getByText('Apply New Order').closest('button')!.disabled).toBe(false));
    fireEvent.click(screen.getByText('Apply New Order'));

    await waitFor(() => expect(host.Reorder).toHaveBeenCalledWith('Mod.esp', JSON.stringify(['Fallout4.esm', 'B.esm'])));
    await screen.findByText('Reordered masters in Mod.esp. SavePlugin to persist.');
    await waitFor(() => expect(screen.getByText('Save Plugin').closest('button')!.disabled).toBe(false));
    expect(host.List).toHaveBeenCalledTimes(2);
  });
});

describe('MastersPanel ESL toggle checks eligibility first', () => {
  const withBackend = (verdict: string | Error) => {
    const host = installHost();
    host.SetLight = vi.fn(async () => 'Set the ESL flag on Mod.esp.');
    const check = vi.fn(async () => { if (verdict instanceof Error) throw verdict; return verdict; });
    const hostObjects = (window as unknown as { chrome: { webview: { hostObjects: Record<string, unknown> } } }).chrome.webview.hostObjects;
    hostObjects.backend = { CheckEslEligibility: check };
    localStorage.setItem('masters.plugin', 'Mod.esp');
    return { host, check };
  };

  const toggle = async () => {
    render(<MastersPanel onClose={() => {}} />);
    fireEvent.click(screen.getByText('Load'));
    await screen.findByText('Unused.esm');
    const box = screen.getByText('Light plugin (ESL)').closest('label')!.querySelector('input')!;
    fireEvent.click(box);
    return box;
  };

  it('sets the flag when the plugin is already ESL-compatible', async () => {
    const { host, check } = withBackend("'Mod.esp' is already ESL-compatible: all 3 native record(s) use object IDs.");
    await toggle();
    await waitFor(() => expect(host.SetLight).toHaveBeenCalledWith('Mod.esp', true));
    expect(check).toHaveBeenCalledWith('Mod.esp');
  });

  it('refuses to flag and reverts the checkbox when the plugin cannot fit the light range', async () => {
    const { host } = withBackend("'Mod.esp' CANNOT fit the ESL compacted range: 5000 native record(s).");
    const box = await toggle();
    await screen.findByText(/Not flagged as ESL: 'Mod.esp' CANNOT fit/);
    expect(host.SetLight).not.toHaveBeenCalled();
    await waitFor(() => expect(box.checked).toBe(false));
  });

  it('refuses to flag when the eligibility check itself fails', async () => {
    const { host } = withBackend(new Error('boom'));
    await toggle();
    await screen.findByText(/ESL eligibility check failed -- boom/);
    expect(host.SetLight).not.toHaveBeenCalled();
  });
});

const flagListing = JSON.stringify({
  pluginName: 'Mod.esp', light: false, master: false, localized: false,
  masters: [{ name: 'Fallout4.esm', size: 1, used: true }],
});

const preview: VwdFromMeshesResult = {
  applied: false, candidates: 3, changed: 0, formKeys: [], alreadyVisibleWhenDistant: 0,
  baseHasNoDistantMesh: 0, inInteriorCells: 0, baseHasNoVisibleWhenDistantFlag: 0, unresolved: 0,
  message: '3 reference(s) in Mod.esp would get Visible when distant. Nothing was changed.',
};

function installHosts() {
  const masters = {
    GetPlugins: vi.fn(async () => JSON.stringify(['Mod.esp'])),
    List: vi.fn(async () => flagListing),
    Reorder: vi.fn(async () => ''),
    SetLight: vi.fn(async () => ''),
    SetMaster: vi.fn(async (_plugin: string, master: boolean): Promise<string> => master ? "Set the ESM flag on 'Mod.esp'. SavePlugin to persist it." : "Cleared the ESM flag on 'Mod.esp'. SavePlugin to persist it."),
    CleanUnused: vi.fn(async () => ''),
    SavePlugin: vi.fn(async () => 'Saved Mod.esp'),
  } satisfies MastersHost;
  const backend = {
    SetLocalizedFlag: vi.fn(async (_plugin: string, localized: boolean): Promise<string> => localized
      ? "Set the Localized flag on 'Mod.esp'. SavePlugin to persist."
      : "Cleared the Localized flag on 'Mod.esp'. SavePlugin to persist."),
  };
  const records = {
    GetRecordFlags: vi.fn(async () => ''),
    SetRecordFlagBits: vi.fn(async () => ''),
    SetVwdFromMeshes: vi.fn(async (_plugin: string, apply: boolean) => JSON.stringify(apply
      ? { ...preview, applied: true, changed: 3, message: 'Set Visible when distant on 3 reference(s) in Mod.esp. SavePlugin to persist it.' }
      : preview)),
  } satisfies RecordsHost;
  Object.assign(window, { chrome: { webview: { hostObjects: { masters, backend: backend as unknown as Backend, records } } } });
  return { masters, backend, records };
}

async function loadPanel() {
  localStorage.setItem('masters.plugin', 'Mod.esp');
  render(<MastersPanel onClose={() => {}} />);
  fireEvent.click(screen.getByText('Load'));
  await screen.findByText('Fallout4.esm');
}

describe('MastersPanel header flag toggles', () => {
  it('sets the ESM flag, marks the plugin unsaved and enables Save Plugin', async () => {
    const { masters } = installHosts();
    await loadPanel();
    expect((screen.getByLabelText('Master (ESM)') as HTMLInputElement).checked).toBe(false);

    fireEvent.click(screen.getByLabelText('Master (ESM)'));
    await waitFor(() => expect(masters.SetMaster).toHaveBeenCalledWith('Mod.esp', true));
    await waitFor(() => expect((screen.getByLabelText('Master (ESM)') as HTMLInputElement).checked).toBe(true));
    expect(screen.getByText('unsaved -- click Save Plugin')).toBeTruthy();
    expect((screen.getByText('Save Plugin').closest('button') as HTMLButtonElement).disabled).toBe(false);
  });

  it('reflects the master and localized flags that the plugin already has', async () => {
    const { masters } = installHosts();
    masters.List.mockImplementation(async () => JSON.stringify({
      pluginName: 'Mod.esp', light: false, master: true, localized: true, masters: [{ name: 'Fallout4.esm', size: 1, used: true }],
    }));
    await loadPanel();
    expect((screen.getByLabelText('Master (ESM)') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Localized') as HTMLInputElement).checked).toBe(true);
    expect(screen.queryByText('unsaved -- click Save Plugin')).toBeNull();
  });

  it('turns Localized on through SetLocalizedFlag', async () => {
    const { backend } = installHosts();
    await loadPanel();
    fireEvent.click(screen.getByLabelText('Localized'));
    await waitFor(() => expect(backend.SetLocalizedFlag).toHaveBeenCalledWith('Mod.esp', true));
    await waitFor(() => expect((screen.getByLabelText('Localized') as HTMLInputElement).checked).toBe(true));
  });

  it('shows the refusal message and reverts Localized when the backend refuses it', async () => {
    const { backend } = installHosts();
    const refusal = 'Refusing to set the Localized flag: 000800:Mod.esp stores inline text; nothing was changed';
    backend.SetLocalizedFlag.mockImplementation(async () => { throw new Error(refusal); });
    await loadPanel();
    fireEvent.click(screen.getByLabelText('Localized'));
    await screen.findByText(refusal);
    expect((screen.getByLabelText('Localized') as HTMLInputElement).checked).toBe(false);
    expect(screen.queryByText('unsaved -- click Save Plugin')).toBeNull();
  });

  it('warns when the ESM flag is cleared on a plugin whose name still ends in .esm', async () => {
    const { masters } = installHosts();
    masters.SetMaster.mockImplementation(async () => "Cleared the ESM flag on 'Mod.esm'. The file name ends in .esm, so the game still loads it as a master. SavePlugin to persist it.");
    masters.List.mockImplementation(async () => JSON.stringify({
      pluginName: 'Mod.esm', light: false, master: true, localized: false, masters: [{ name: 'Fallout4.esm', size: 1, used: true }],
    }));
    await loadPanel();
    fireEvent.click(screen.getByLabelText('Master (ESM)'));
    expect((await screen.findAllByText(/^WARNING: Cleared the ESM flag.*still loads it as a master/)).length).toBe(1);
  });

  it.each([
    ['Light plugin (ESL)', "Cleared the ESL flag on 'Mod.esl'. SavePlugin to persist it. The file name ends in .esl, so the game still loads it as a light plugin."],
    ['Master (ESM)', "Cleared the ESM flag on 'Mod.esl'. SavePlugin to persist it. The file name ends in .esl, so the game still loads it as a master."],
  ])('warns when %s is cleared on a .esl', async (label, reply) => {
    const { masters } = installHosts();
    masters.SetLight.mockImplementation(async () => reply);
    masters.SetMaster.mockImplementation(async () => reply);
    masters.List.mockImplementation(async () => JSON.stringify({
      pluginName: 'Mod.esl', light: true, master: true, localized: false, masters: [{ name: 'Fallout4.esm', size: 1, used: true }],
    }));
    await loadPanel();
    fireEvent.click(screen.getByLabelText(label));
    await screen.findByText('WARNING: ' + reply);
  });
});

describe('MastersPanel Visible when distant batch', () => {
  // Detects: the Visible when distant batch losing its only button while the host implements SetVwdFromMeshes.
  it('previews the matching references first and writes only after Set VWD is clicked', async () => {
    const { records } = installHosts();
    await loadPanel();
    expect(screen.queryByText('Set VWD on 3')).toBeNull();

    fireEvent.click(screen.getByText('Find VWD references'));
    await screen.findByText('Set VWD on 3');
    expect(records.SetVwdFromMeshes).toHaveBeenCalledWith('Mod.esp', false);

    fireEvent.click(screen.getByText('Set VWD on 3'));
    await waitFor(() => expect(records.SetVwdFromMeshes).toHaveBeenCalledWith('Mod.esp', true));
    expect((await screen.findAllByText(/^Set Visible when distant on 3 reference\(s\)/)).length).toBeGreaterThan(0);
    expect(screen.queryByText('Set VWD on 3')).toBeNull();
    expect((screen.getByText('Save Plugin').closest('button') as HTMLButtonElement).disabled).toBe(false);
  });

  it('lists a plugin again only after its pending Set VWD apply has settled', async () => {
    const { masters, records } = installHosts();
    let dirty = false;
    let finishApply = () => {};
    masters.List.mockImplementation(async () => JSON.stringify({ ...JSON.parse(flagListing) as object, dirty }));
    const first = render(<MastersPanel embedded initialPlugin="Mod.esp" />);
    await screen.findByText('Fallout4.esm');
    fireEvent.click(screen.getByText('Find VWD references'));
    await screen.findByText('Set VWD on 3');
    records.SetVwdFromMeshes.mockImplementation(() => new Promise<string>(resolve => {
      finishApply = () => { dirty = true; resolve(JSON.stringify({ ...preview, applied: true, changed: 3 })); };
    }));
    fireEvent.click(screen.getByText('Set VWD on 3'));
    first.unmount();

    render(<MastersPanel embedded initialPlugin="Mod.esp" />);
    expect(masters.List).toHaveBeenCalledTimes(1);
    await act(async () => { finishApply(); });
    await screen.findByText('Fallout4.esm');
    expect((screen.getByText('Save Plugin').closest('button') as HTMLButtonElement).disabled).toBe(false);
  });

  it('offers no apply button when nothing matches', async () => {
    const { records } = installHosts();
    records.SetVwdFromMeshes.mockImplementation(async () => JSON.stringify({ ...preview, candidates: 0, message: '0 reference(s) in Mod.esp would get Visible when distant. Nothing was changed.' }));
    await loadPanel();
    fireEvent.click(screen.getByText('Find VWD references'));
    await screen.findByText(/^0 reference/);
    expect(screen.queryByText(/^Set VWD on/)).toBeNull();
  });
});

import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import ApplyScriptPanel from './ApplyScriptPanel';
import { SCRIPTS_KEY } from './applyScriptExamples';
import { createLoopbackWorker } from './loopbackWorker';

const grid = JSON.stringify({
  columns: ['EDID', 'WEAP\\Full'], total: 1, offset: 0,
  rows: [{ formKey: '000800:Mod.esp', editorId: 'Gun', cells: ['Gun', ''], editable: [true, true] }],
});

function installBackend() {
  const backend = {
    GetActivePlugins: vi.fn(async () => JSON.stringify([
      { Name: 'Fallout4.esm', Editable: false }, { Name: 'Mod.esp', Editable: true }])),
    GetPluginRecordTypes: vi.fn(async () => JSON.stringify(['WEAP (1)'])),
    GetRecordsGrid: vi.fn(async () => grid),
    SetField: vi.fn(async () => 'ok'),
  };
  const workspace = { ListDirtyPlugins: vi.fn(async (): Promise<unknown> => ({ plugins: [] })) };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend, workspace } } } });
  return { ...backend, ...workspace };
}

beforeEach(() => localStorage.clear());
afterEach(() => { cleanup(); vi.unstubAllGlobals(); vi.useRealTimers(); vi.restoreAllMocks(); });

async function pickPlugin(name: string) {
  const select = screen.getByLabelText('Plugins') as HTMLSelectElement;
  await waitFor(() => expect(select.options.length).toBeGreaterThan(0));
  Array.from(select.options).forEach(o => { o.selected = o.value === name; });
  fireEvent.change(select);
}

const settle = () => act(async () => { for (let i = 0; i < 10; i++) await Promise.resolve(); });

const openJs = () => fireEvent.click(screen.getByRole('tab', { name: 'JavaScript' }));

describe('ApplyScriptPanel', () => {
  it('asks for a plugin before running', async () => {
    installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    openJs();
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    expect(await screen.findByText(/Select at least one plugin/)).toBeTruthy();
  });

  it('starts in dry run, runs the example and shows the summary without writing', async () => {
    const backend = installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    expect((screen.getByRole('checkbox') as HTMLInputElement).checked).toBe(true);
    await pickPlugin('Mod.esp');
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    expect(await screen.findByText(/COMPLETED \(dry run\): 1 visited/)).toBeTruthy();
    expect(screen.getByLabelText('Script log').textContent).toContain('000800:Mod.esp Gun');
    expect(backend.SetField).not.toHaveBeenCalled();
  });

  it('with dry run off, a write script reaches SetField and the summary says it is in memory', async () => {
    const backend = installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    fireEvent.change(screen.getByLabelText('Script code'), {
      target: { value: "for await (const r of api.records()) await r.set('Full', 'Z');" },
    });
    fireEvent.click(screen.getByRole('checkbox'));
    await pickPlugin('Mod.esp');
    fireEvent.click(screen.getByRole('button', { name: /^Run/ }));
    expect(await screen.findByText(/1 changed.*in memory/)).toBeTruthy();
    expect(backend.SetField).toHaveBeenCalledWith('Mod.esp', '000800:Mod.esp', 'WEAP\\Full', 'Z');
  });

  it('refuses a write run while a picked plugin has unsaved edits', async () => {
    const host = installBackend();
    host.ListDirtyPlugins.mockResolvedValue({ plugins: [{ name: 'mod.ESP', dirty: true }] });
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    fireEvent.click(screen.getByRole('checkbox'));
    await pickPlugin('Mod.esp');
    fireEvent.click(screen.getByRole('button', { name: /^Run/ }));
    expect(await screen.findByText(/mod\.ESP has unsaved edits\. Save first/)).toBeTruthy();
    expect(host.GetRecordsGrid).not.toHaveBeenCalled();
  });

  it('does not start the run when Stop is pressed during the unsaved-edits check', async () => {
    const host = installBackend();
    let answer: (status: unknown) => void = () => undefined;
    host.ListDirtyPlugins.mockImplementation(() => new Promise(resolve => { answer = resolve; }));
    const createWorker = vi.fn(createLoopbackWorker);
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createWorker} />);
    openJs();
    fireEvent.click(screen.getByRole('checkbox'));
    await pickPlugin('Mod.esp');
    fireEvent.click(screen.getByRole('button', { name: /^Run/ }));
    fireEvent.click(screen.getByRole('button', { name: /Stop/ }));
    await act(async () => { answer({ plugins: [] }); });
    await settle();
    expect(createWorker).not.toHaveBeenCalled();
    expect((screen.getByRole('button', { name: /^Run/ }) as HTMLButtonElement).disabled).toBe(false);
  });

  it('refuses to write a read-only plugin picked for the run and counts the error', async () => {
    const backend = installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    fireEvent.change(screen.getByLabelText('Script code'), {
      target: { value: "for await (const r of api.records()) { try { await r.set('Full', 'Z'); } catch (e) { api.log(e.message); } }" },
    });
    fireEvent.click(screen.getByRole('checkbox'));
    await pickPlugin('Fallout4.esm');
    fireEvent.click(screen.getByRole('button', { name: /^Run/ }));
    expect(await screen.findByText(/0 changed, 1 error/)).toBeTruthy();
    expect(backend.SetField).not.toHaveBeenCalled();
    expect(screen.getByLabelText('Script log').textContent).toContain('Fallout4.esm is read-only');
  });

  it('terminates the worker when the panel unmounts while a script is running', async () => {
    installBackend();
    let worker: ReturnType<typeof createLoopbackWorker> | undefined;
    const { unmount } = render(<ApplyScriptPanel onClose={() => undefined}
      createWorker={code => (worker = createLoopbackWorker(code))} />);
    openJs();
    fireEvent.change(screen.getByLabelText('Script code'), { target: { value: 'await new Promise(() => {});' } });
    await pickPlugin('Mod.esp');
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    await waitFor(() => expect(worker).toBeDefined());
    unmount();
    expect(worker?.terminated).toBe(true);
  });

  it('caps the visible log at the newest 5000 lines once the 100 ms flush runs', async () => {
    installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    await pickPlugin('Mod.esp');
    vi.useFakeTimers();
    fireEvent.change(screen.getByLabelText('Script code'), {
      target: { value: "for (let i = 0; i < 6000; i++) api.log('line ' + i); await new Promise(r => setTimeout(r, 100));" },
    });
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    await settle();
    act(() => { vi.advanceTimersByTime(100); });
    await settle();
    const lines = screen.getByLabelText('Script log').children;
    expect(lines).toHaveLength(5000);
    expect(lines[4999].textContent).toBe('line 5999');
    expect(screen.getByRole('status').textContent).toContain('COMPLETED (dry run)');
  });

  it('clears the log flush timer on unmount without a state update warning', async () => {
    installBackend();
    const error = vi.spyOn(console, 'error');
    const { unmount } = render(<ApplyScriptPanel onClose={() => undefined} createWorker={createLoopbackWorker} />);
    openJs();
    await pickPlugin('Mod.esp');
    vi.useFakeTimers();
    fireEvent.change(screen.getByLabelText('Script code'), { target: { value: "api.log('early'); await new Promise(() => {});" } });
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    await settle();
    expect(vi.getTimerCount()).toBeGreaterThan(0);
    unmount();
    await settle();
    expect(vi.getTimerCount()).toBe(0);
    expect(error).not.toHaveBeenCalled();
  });

  it('saves a user script to localStorage', () => {
    installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    openJs();
    fireEvent.change(screen.getByLabelText('Script name'), { target: { value: 'Mine' } });
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    expect(JSON.parse(localStorage.getItem(SCRIPTS_KEY) ?? '[]')[0].name).toBe('Mine');
  });

  it('shows a message instead of throwing when localStorage rejects the save', () => {
    installBackend();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    openJs();
    vi.spyOn(Storage.prototype, 'setItem').mockImplementation(() => { throw new Error('QuotaExceededError'); });
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    expect(screen.getByText(/Could not store scripts.*QuotaExceededError/)).toBeTruthy();
    vi.restoreAllMocks();
  });
});

function installHosts() {
  const script = {
    ListScripts: vi.fn(async () => [
      { file: 'list-itms.lua', name: 'list-itms', origin: 'bundled', description: 'Requires a source plugin' },
      { file: 'mine.lua', name: 'mine', origin: 'user', description: '' },
    ]),
    ReadScript: vi.fn(async (file: string) => ({ file, origin: 'bundled', text: '-- Loaded ' + file })),
    SaveScript: vi.fn(async () => ({ file: 'mine.lua', origin: 'user' })),
    DeleteScript: vi.fn(async () => ({ deleted: true })),
    Start: vi.fn<(options: Record<string, unknown>) => Promise<{ runId: string }>>(async () => ({ runId: 'run-1' })),
    Poll: vi.fn(async () => ({
      running: false, cursor: 1, lines: ['[dry run] would SetField'],
      summary: { status: 'completed', error: '', processed: 1, writes: 0, wouldChange: 1, dryRun: true, saved: [] },
    })),
    Stop: vi.fn(async () => ({ stopping: true })),
  };
  const backend = { GetActivePlugins: vi.fn(async () => JSON.stringify([
    { Name: 'Fallout4.esm', Editable: false }, { Name: 'Mod.esp', Editable: true }])) };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend, script } } } });
  return script;
}

describe('Apply Script Lua mode', () => {
  it('opens in Lua mode with dry run on and lists the library', async () => {
    installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    expect(screen.getByRole('tab', { name: 'Lua' }).getAttribute('aria-selected')).toBe('true');
    expect((screen.getByLabelText('Dry run') as HTMLInputElement).checked).toBe(true);
    expect(((screen.getByRole('button', { name: /^Run/ })) as HTMLButtonElement).disabled).toBe(true);
    await screen.findByRole('option', { name: /list-itms \(example\)/ });
  });

  it('loads a library script into the editor', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    await screen.findByRole('option', { name: /list-itms/ });
    fireEvent.change(screen.getByLabelText('Script library'), { target: { value: 'bundled:list-itms.lua' } });
    await waitFor(() => expect((screen.getByLabelText('Lua code') as HTMLTextAreaElement).value).toBe('-- Loaded list-itms.lua'));
    expect(script.ReadScript).toHaveBeenCalledWith('list-itms.lua', 'bundled');
  });

  it('deletes the saved script even when saving reorders the library', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    await screen.findByRole('option', { name: /mine/ });
    fireEvent.change(screen.getByLabelText('Script library'), { target: { value: 'user:mine.lua' } });
    await waitFor(() => expect(script.ReadScript).toHaveBeenCalledWith('mine.lua', 'user'));
    script.ListScripts.mockResolvedValue([
      { file: 'aaa.lua', name: 'aaa', origin: 'user', description: '' },
      { file: 'list-itms.lua', name: 'list-itms', origin: 'bundled', description: '' },
      { file: 'mine.lua', name: 'mine', origin: 'user', description: '' },
    ]);
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    await screen.findByRole('option', { name: /aaa/ });
    fireEvent.click(screen.getByRole('button', { name: /Delete/ }));
    await waitFor(() => expect(script.DeleteScript).toHaveBeenCalledWith('mine.lua', 'user'));
  });

  it('dry runs with the chosen plugins and shows the log and summary', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    const source = await screen.findByLabelText('Source plugin');
    await screen.findAllByRole('option', { name: 'Mod.esp' });
    fireEvent.change(source, { target: { value: 'Mod.esp' } });
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    expect(await screen.findByText(/COMPLETED \(dry run\): 1 processed, 1 would change/)).toBeTruthy();
    expect(screen.getByLabelText('Lua log').textContent).toContain('[dry run] would SetField');
    const sent = script.Start.mock.calls[0][0];
    expect(sent).toMatchObject({ sourcePlugin: 'Mod.esp', targetPlugin: 'Patch.esp', dryRun: true, save: false, formKeys: [] });
  });

  it('sends the typed FormKeys as a list', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    fireEvent.change(screen.getByLabelText('FormKeys'), { target: { value: '000800:Mod.esp, 000801:Mod.esp' } });
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    await waitFor(() => expect(script.Start).toHaveBeenCalled());
    expect(script.Start.mock.calls[0][0]).toMatchObject({ formKeys: ['000800:Mod.esp', '000801:Mod.esp'] });
  });

  it('a real run needs dry run switched off and sends save only then', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    await screen.findAllByRole('option', { name: 'Mod.esp' });
    fireEvent.click(screen.getByLabelText('Dry run'));
    fireEvent.click(screen.getByLabelText('Save after run'));
    fireEvent.click(screen.getByRole('button', { name: /^Run/ }));
    await waitFor(() => expect(script.Start).toHaveBeenCalled());
    expect(script.Start.mock.calls[0][0]).toMatchObject({ dryRun: false, save: true });
  });

  it('saves the script to the user folder and the JavaScript tab keeps its own panel', async () => {
    const script = installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    fireEvent.change(screen.getByLabelText('Lua script name'), { target: { value: 'mine' } });
    fireEvent.click(screen.getByRole('button', { name: /Save/ }));
    await waitFor(() => expect(script.SaveScript).toHaveBeenCalledWith('mine', expect.stringContaining('function Process')));
    fireEvent.click(screen.getByRole('tab', { name: 'JavaScript' }));
    expect(screen.getByLabelText('Script code')).toBeTruthy();
    expect(screen.getByLabelText('Lua code').closest('.applyscript-body')?.hasAttribute('hidden')).toBe(true);
  });

  it('switching to the JavaScript tab and back keeps a running Lua script and its log', async () => {
    const script = installHosts();
    script.Poll.mockImplementation(async () => ({
      running: true, cursor: 1, lines: ['still going'],
      summary: { status: 'running', error: '', processed: 0, writes: 0, wouldChange: 0, dryRun: true, saved: [] },
    }));
    render(<ApplyScriptPanel onClose={() => undefined} />);
    fireEvent.click(screen.getByRole('button', { name: /Dry run/ }));
    await waitFor(() => expect(screen.getByLabelText('Lua log').textContent).toContain('still going'));
    fireEvent.click(screen.getByRole('tab', { name: 'JavaScript' }));
    fireEvent.click(screen.getByRole('tab', { name: 'Lua' }));
    expect(script.Stop).not.toHaveBeenCalled();
    expect(screen.getByLabelText('Lua log').textContent).toContain('still going');
  });

  it('shows the Lua API reference from the lesson', () => {
    installHosts();
    render(<ApplyScriptPanel onClose={() => undefined} />);
    expect(screen.getByLabelText('Lua API reference').textContent).toContain('CopyAsOverride');
  });
});

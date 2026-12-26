import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { ModProjectHost, ModReport, ModRequest } from '../../core/hosts/modProject';
import ModProjectPanel from './ModProjectPanel';

const FOLDER = 'D:\\Mods\\Sample';

const report = (overrides: Partial<ModReport> = {}): ModReport => ({
  name: 'Sample', plugin: 'Sample.esp', dryRun: true, sources: ['Sample.esp'], scripts: [],
  scriptSourceDir: '', scriptOutputDir: '', deployedTo: '', actions: [], notes: [], ...overrides,
});

function installHost(overrides: Partial<ModProjectHost> = {}) {
  const host: ModProjectHost = {
    BrowseForFolder: vi.fn(async () => FOLDER),
    Defaults: vi.fn(async () => ({ deployTarget: 'D:\\Game\\Data', pluginsList: 'C:\\Local\\plugins.txt' })),
    Run: vi.fn(async (request: ModRequest) => report({
      dryRun: request.dryRun,
      actions: request.action === 'deploy' ? [{ op: 'copy', path: 'Sample.esp', detail: '' }] : [],
    })),
    Validate: vi.fn(async () => ({
      plugin: 'Sample.esp', records: 3, missingMasters: [],
      findings: [{ code: 'broken', severity: 'error', record: '000800:Sample.esp', subrecord: 'SNAM', offset: 0, target: '', message: 'Missing target.' }],
    })),
    Git: vi.fn(async () => ({ repository: true, output: '## main' })),
    ...overrides,
  };
  const exportYaml = vi.fn(async () => 'Exported Sample.esp.');
  Object.assign(window, { chrome: { webview: { hostObjects: { modProject: host, backend: { ExportPluginYaml: exportYaml } } } } });
  return { host, exportYaml };
}

async function openProject() {
  render(<ModProjectPanel onClose={() => {}} />);
  fireEvent.change(screen.getByLabelText('Mod folder'), { target: { value: FOLDER } });
  await waitFor(() => expect(screen.getByLabelText('Deploy target')).toHaveProperty('value', 'D:\\Game\\Data'));
  fireEvent.click(screen.getByRole('button', { name: 'Open' }));
  await screen.findByText('Mod project loaded.');
}

describe('ModProjectPanel', () => {
  afterEach(() => {
    cleanup();
    localStorage.clear();
    Object.assign(window, { chrome: undefined });
  });

  it('previews a deploy without changing anything', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.click(screen.getByRole('button', { name: 'Preview deploy' }));
    await screen.findByText('Preview of deploy. Nothing was changed.');
    expect(host.Run).toHaveBeenLastCalledWith({ action: 'deploy', root: FOLDER, dryRun: true, target: 'D:\\Game\\Data', overwrite: false });
  });

  it('enables the plugin only when the box is ticked', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.click(screen.getByLabelText('Enable in plugins.txt'));
    fireEvent.click(screen.getByRole('button', { name: 'Run deploy' }));
    await screen.findByText('Finished: deploy.');
    expect(host.Run).toHaveBeenCalledWith({
      action: 'deploy', root: FOLDER, dryRun: false, target: 'D:\\Game\\Data', overwrite: false,
      enable: true, pluginsList: 'C:\\Local\\plugins.txt',
    });
  });

  it('sends the overwrite choice with an undeploy', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.click(screen.getByLabelText('Back up and replace existing files'));
    fireEvent.click(screen.getByRole('button', { name: 'Run undeploy' }));
    await screen.findByText('Finished: undeploy.');
    expect(host.Run).toHaveBeenCalledWith({ action: 'undeploy', root: FOLDER, dryRun: false, overwrite: true });
  });

  it('adds a chosen record to a patch source', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.change(screen.getByLabelText('Record source plugin'), { target: { value: 'Base.esm' } });
    fireEvent.change(screen.getByLabelText('Record FormKey'), { target: { value: '000800:Base.esm' } });
    fireEvent.change(screen.getByLabelText('Patch plugin'), { target: { value: 'Patch.esp' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add override to patch' }));
    await screen.findByText('Finished: override.');
    expect(host.Run).toHaveBeenCalledWith({
      action: 'override', root: FOLDER, dryRun: false, plugin: 'Patch.esp',
      sourcePlugin: 'Base.esm', record: '000800:Base.esm', overwrite: false,
    });
  });

  it('shows why a build was refused', async () => {
    installHost({
      Run: vi.fn(async (request: ModRequest) => {
        if (request.action === 'build') throw new Error('cannot build without losing data: WEAP 0x00000800');
        return report();
      }),
    });
    await openProject();
    fireEvent.click(screen.getByRole('button', { name: 'Run build' }));
    expect((await screen.findByRole('alert')).textContent).toContain('WEAP 0x00000800');
  });

  it('exports a loaded plugin into the source folder and lists its findings', async () => {
    const { host, exportYaml } = installHost();
    await openProject();
    fireEvent.change(screen.getByLabelText('Loaded plugin'), { target: { value: 'Sample.esp' } });
    fireEvent.click(screen.getByRole('button', { name: 'Export to source' }));
    await screen.findByText('Exported Sample.esp.');
    expect(exportYaml).toHaveBeenCalledWith('Sample.esp', `${FOLDER}\\source`, false);
    fireEvent.click(screen.getByRole('button', { name: 'Check source' }));
    await screen.findByText(/Missing target\./);
    expect(host.Validate).toHaveBeenCalledWith(`${FOLDER}\\source\\Sample.esp.fo4yaml`);
  });

  it('sets the remote from the typed URL', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.change(screen.getByLabelText('Remote URL'), { target: { value: 'D:\\Repos\\sample.git' } });
    fireEvent.click(screen.getByRole('button', { name: 'Set remote' }));
    await waitFor(() => expect(host.Git).toHaveBeenCalledWith(FOLDER, 'remote', 'D:\\Repos\\sample.git'));
  });

  it('commits with the typed message', async () => {
    const { host } = installHost();
    await openProject();
    fireEvent.change(screen.getByLabelText('Commit message'), { target: { value: 'first' } });
    fireEvent.click(screen.getByRole('button', { name: 'Commit all' }));
    await waitFor(() => expect(host.Git).toHaveBeenCalledWith(FOLDER, 'commit', 'first'));
  });
});

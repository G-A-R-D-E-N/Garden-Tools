import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { FomodDocument, FomodHost } from '../../core/backend';
import FomodPanel from './FomodPanel';
import InstallerPreviewView from './InstallerPreviewView';
import { selectionFromPath } from './fomodModel';
import { emptyConfig, emptyDependency, emptyFile, emptyGroup, emptyInfo, emptyPlugin, emptyStep } from './fomodModel';

const FOLDER = 'D:\\Mods\\Sample';

function sampleDocument(): FomodDocument {
  const lite = { ...emptyPlugin('Lite'), description: 'Small', flags: [{ name: 'mode', value: 'lite' }], files: [{ ...emptyFile(), source: 'Lite.esp' }] };
  const full = { ...emptyPlugin('Full'), image: 'fomod\\full.png', extraXml: ['<custom a="1"/>'] };
  const step = { ...emptyStep('Pick one'), groups: [{ ...emptyGroup('Variant'), type: 'SelectExactlyOne', plugins: [lite, full] }] };
  return {
    info: { ...emptyInfo(), name: 'Sample Mod', version: '1.0' },
    module: { ...emptyConfig('Sample Mod'), steps: [step] },
    infoEncoding: 'utf-8',
    moduleEncoding: 'utf-8',
  };
}

function installHost(overrides: Partial<FomodHost> = {}): FomodHost {
  const host: FomodHost = {
    BrowseForFolder: vi.fn(async () => FOLDER),
    Read: vi.fn(async () => ({
      folder: FOLDER, infoPath: `${FOLDER}\\fomod\\info.xml`, modulePath: `${FOLDER}\\fomod\\ModuleConfig.xml`,
      infoExists: true, moduleExists: true, document: sampleDocument(), errors: [], notes: [],
    })),
    Validate: vi.fn(async () => ({
      findings: [{ severity: 'error', code: 'file.missing', path: 'module.steps[0].groups[0].plugins[0].files[0].source', message: 'Lite.esp does not exist in the mod folder.' }],
      counts: { errors: 1, warnings: 0 },
      errors: [],
    })),
    Write: vi.fn(async (_folder: string, _document: FomodDocument, dryRun: boolean) => ({
      dryRun, written: dryRun ? [] : ['info.xml', 'ModuleConfig.xml'], backups: [], findings: [], counts: { errors: 0, warnings: 0 },
      ...(dryRun ? { infoXml: '<fomod>info</fomod>', moduleXml: '<config>module</config>' } : {}),
    })),
    ListDirectory: vi.fn(async (_folder: string, relative: string) => ({
      relative,
      entries: relative === ''
        ? [{ name: 'fomod', isDirectory: true, size: 0 }, { name: 'Lite.esp', isDirectory: false, size: 10 }, { name: 'notes.txt', isDirectory: false, size: 5 }]
        : [{ name: 'full.png', isDirectory: false, size: 20 }],
      truncated: false,
    })),
    ReadImage: vi.fn(async () => ({ mime: 'image/png', dataUri: 'data:image/png;base64,AAAA' })),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { fomod: host } } } });
  return host;
}

async function openFolder() {
  fireEvent.click(screen.getByRole('button', { name: /Browse/ }));
  await screen.findByText('FOMOD loaded.');
}

const lastDocument = (mock: unknown, call = 0): FomodDocument =>
  (mock as { mock: { calls: unknown[][] } }).mock.calls[call][1] as FomodDocument;

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

describe('selectionFromPath', () => {
  it('maps validator paths to the tree node that owns them', () => {
    expect(selectionFromPath('module.steps[2].groups[1].plugins[0].files[3].source')).toEqual({ kind: 'plugin', s: 2, g: 1, p: 0 });
    expect(selectionFromPath('module.steps[2].groups[1].type')).toEqual({ kind: 'group', s: 2, g: 1 });
    expect(selectionFromPath('module.steps[4].visible.children[0]')).toEqual({ kind: 'step', s: 4 });
    expect(selectionFromPath('module.conditionalInstalls[0].when')).toEqual({ kind: 'conditional' });
    expect(selectionFromPath('info.version')).toEqual({ kind: 'info' });
    expect(selectionFromPath('module')).toEqual({ kind: 'module' });
  });
});

describe('FomodPanel', () => {
  it('shows the unavailable warning without the bridge', () => {
    render(<FomodPanel onClose={() => {}} />);
    expect(screen.getByText(/FOMOD bridge not available/)).toBeTruthy();
  });

  it('loads a folder and shows the info form', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    expect(host.Read).toHaveBeenCalledWith(FOLDER);
    expect((screen.getByLabelText('Name') as HTMLInputElement).value).toBe('Sample Mod');
    expect(screen.getByRole('button', { name: 'Pick one' })).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Lite' })).toBeTruthy();
  });

  it('starts a new installer when the folder has no FOMOD', async () => {
    installHost({
      Read: vi.fn(async () => ({
        folder: FOLDER, infoPath: '', modulePath: '', infoExists: false, moduleExists: false,
        document: { info: null, module: null, infoEncoding: 'utf-8' as const, moduleEncoding: 'utf-8' as const },
        errors: [], notes: [],
      })),
    });
    render(<FomodPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Browse/ }));
    await screen.findByText(/No FOMOD in this folder yet/);
    fireEvent.click(screen.getByRole('button', { name: 'Add step' }));
    expect(screen.getByLabelText('Step name')).toBeTruthy();
  });

  it('sends the edited document to Validate and lists the findings, which select the owning option', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.change(screen.getByLabelText('Version'), { target: { value: '2.5' } });
    fireEvent.click(screen.getByRole('button', { name: 'Validate' }));
    const finding = await screen.findByText(/Lite.esp does not exist/);
    expect(lastDocument(host.Validate).info?.version).toBe('2.5');
    fireEvent.click(finding);
    expect((screen.getByLabelText('Option name') as HTMLInputElement).value).toBe('Lite');
  });

  it('edits options through the tree and keeps unknown elements when saving', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Full' }));
    fireEvent.change(screen.getByLabelText('Option name'), { target: { value: 'Full Fat' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add option to group 1 of step 1' }));
    fireEvent.change(screen.getByLabelText('Option name'), { target: { value: 'Extra' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await screen.findByText(/Saved 2 files/);
    expect(host.Write).toHaveBeenCalledWith(FOLDER, expect.anything(), false);
    const plugins = lastDocument(host.Write).module?.steps[0].groups[0].plugins ?? [];
    expect(plugins.map(plugin => plugin.name)).toEqual(['Lite', 'Full Fat', 'Extra']);
    expect(plugins[1].extraXml).toEqual(['<custom a="1"/>']);
  });

  it('moves and deletes steps, groups and options', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Move option 2 of group 1 of step 1 up' }));
    fireEvent.click(screen.getByRole('button', { name: 'Delete option 2 of group 1 of step 1' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await screen.findByText(/Saved/);
    const plugins = lastDocument(host.Write).module?.steps[0].groups[0].plugins ?? [];
    expect(plugins.map(plugin => plugin.name)).toEqual(['Full']);
  });

  it('previews the XML with a dry run and writes nothing', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Preview XML' }));
    await screen.findByText(/Preview only/);
    expect(host.Write).toHaveBeenCalledWith(FOLDER, expect.anything(), true);
    expect(screen.getByLabelText('ModuleConfig.xml preview').textContent).toBe('<config>module</config>');
  });

  it('picks an option file from the mod folder and previews its image', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Full' }));
    expect(await screen.findByAltText('Preview of fomod\\full.png')).toBeTruthy();
    expect(host.ReadImage).toHaveBeenCalledWith(FOLDER, 'fomod\\full.png');
    fireEvent.click(screen.getByRole('button', { name: 'Add file or folder' }));
    fireEvent.click(screen.getByRole('button', { name: 'Browse for Option files source 1' }));
    const dialog = await screen.findByRole('dialog');
    expect(await within(dialog).findByText('Lite.esp')).toBeTruthy();
    fireEvent.click(within(dialog).getByText('Lite.esp'));
    expect((screen.getByLabelText('Option files source 1') as HTMLInputElement).value).toBe('Lite.esp');
    expect(host.ListDirectory).toHaveBeenCalledWith(FOLDER, '');
  });

  it('walks the installer preview like a mod manager', async () => {
    installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Installer preview' }));
    const preview = screen.getByRole('region', { name: 'Installer preview' });
    expect((within(preview).getByRole('radio', { name: 'Lite' }) as HTMLInputElement).checked).toBe(true);
    fireEvent.click(within(preview).getByRole('radio', { name: 'Full' }));
    expect((within(preview).getByRole('radio', { name: 'Lite' }) as HTMLInputElement).checked).toBe(false);
    fireEvent.click(within(preview).getByRole('radio', { name: 'Lite' }));
    fireEvent.click(within(preview).getByRole('button', { name: 'Finish' }));
    await waitFor(() => expect(screen.getByText('Ready to install')).toBeTruthy());
    expect(screen.getByText('Lite.esp')).toBeTruthy();
    expect(screen.getByText(/Flags set: mode=lite/)).toBeTruthy();
  });

  it('saves to the folder the document was loaded from even after the folder box is edited', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.change(screen.getByLabelText('Mod folder'), { target: { value: 'D:/Mods/Other' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await screen.findByText(/Saved/);
    expect(host.Write).toHaveBeenCalledWith(FOLDER, expect.anything(), false);
  });

  it('refuses to save over an installer file that could not be read until a new config is started', async () => {
    const host = installHost({
      Read: vi.fn(async () => ({
        folder: FOLDER, infoPath: '', modulePath: '', infoExists: false, moduleExists: true,
        document: { info: null, module: null, infoEncoding: 'utf-8' as const, moduleEncoding: 'utf-8' as const },
        errors: ['ModuleConfig.xml: unclosed element'], notes: [],
      })),
    });
    render(<FomodPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Browse/ }));
    await screen.findByText(/No FOMOD in this folder yet|FOMOD loaded/);
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    expect((await screen.findByRole('alert')).textContent).toMatch(/Not saved/);
    expect(host.Write).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Start new config' }));
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await screen.findByText(/Saved/);
    expect(host.Write).toHaveBeenCalledTimes(1);
  });

  it('keeps the unsaved flag when the document is edited while Save is writing', async () => {
    let finish: () => void = () => {};
    const gate = new Promise<void>(resolve => { finish = resolve; });
    installHost({
      Write: vi.fn(async (_folder: string, _document: FomodDocument, dryRun: boolean) => {
        await gate;
        return { dryRun, written: ['info.xml'], backups: [], findings: [], counts: { errors: 0, warnings: 0 } };
      }),
    });
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.change(screen.getByLabelText('Version'), { target: { value: '2.0' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    fireEvent.change(screen.getByLabelText('Version'), { target: { value: '3.0' } });
    finish();
    await screen.findByText(/Saved 1 files/);
    expect(screen.getByText(/\(unsaved changes\)/)).toBeTruthy();
  });

  it('removes the destination when the destination box is cleared', async () => {
    const host = installHost();
    render(<FomodPanel onClose={() => {}} />);
    await openFolder();
    fireEvent.click(screen.getByRole('button', { name: 'Lite' }));
    const destination = screen.getByLabelText('Option files destination 1');
    fireEvent.change(destination, { target: { value: 'Data/Lite.esp' } });
    fireEvent.change(destination, { target: { value: '' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await screen.findByText(/Saved/);
    const file = lastDocument(host.Write).module?.steps[0].groups[0].plugins[0].files[0];
    expect(file?.destination).toBe('');
    expect(file?.hasDestination).toBe(false);
  });
});

describe('InstallerPreviewView', () => {
  it('keeps the active plugins input when no step is visible', () => {
    const hidden = { ...emptyStep('Hidden'), visible: { ...emptyDependency('flag'), name: 'never', value: '1' } };
    const config = { ...emptyConfig('Sample'), steps: [hidden] };
    render(<InstallerPreviewView config={config} host={installHost()} folder={FOLDER} />);
    expect(screen.getByText('Ready to install')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Active plugins'), { target: { value: 'Base.esp' } });
    expect((screen.getByLabelText('Active plugins') as HTMLInputElement).value).toBe('Base.esp');
  });
});

import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { SaveAnalysis, SaveCleanResult, SaveHost } from '../../core/backend';
import SaveCleanerPanel from './SaveCleanerPanel';
import {
  compileSearchMatcher,
  formatBytes,
  formatPluginIndex,
  stringTableSeverity,
} from './saveClient';

function hexFormId(id: number): string {
  return '0x' + id.toString(16).toUpperCase().padStart(8, '0');
}

function sampleAnalysis(): SaveAnalysis {
  return {
    path: 'C:\\Saves\\Save42.fos',
    fileSize: 2_621_440,
    activeLoadOrderCount: 1,
    header: {
      saveVersion: 15,
      saveNumber: 42,
      playerName: 'SoleSurvivor',
      playerLevel: 25,
      location: 'Sanctuary Hills',
      playtime: '0d.5h.12m',
      race: 'HumanRace',
      sex: 0,
      currentXp: 850,
      requiredXp: 2000,
      gameVersion: '1.0.0',
      formVersion: 68,
    },
    health: {
      stringTableCount: 52000,
      stringTableCap: 65535,
      stringTableUsageRatio: 52000 / 65535,
      stringTableBloated: false,
      pluginCount: 2,
      lightPluginCount: 1,
      missingPlugins: ['RemovedMod.esp'],
      missingLightPlugins: ['RemovedLight.esl'],
      scriptDefCount: 2,
      scriptInstanceCount: 3,
      unattachedInstanceCount: 1,
      unattachedInstanceIds: [1002],
      undefinedElementCount: 4,
      activeThreadCount: 2,
      changeFormCount: 3,
      orphanChangeFormCount: 2,
      globalVariableCount: 2,
    },
    f4se: {
      status: 'valid',
      version: 6,
      runtimeVersion: 1,
      pluginCount: 12,
      chunkCount: 24,
    },
    plugins: [
      { name: 'Fallout4.esm', isLight: false, index: 0, missing: false },
      { name: 'RemovedMod.esp', isLight: false, index: 1, missing: true },
      { name: 'RemovedLight.esl', isLight: true, index: 0, missing: true },
    ],
    scripts: [
      {
        name: 'QuestScript',
        type: 'Quest',
        memberCount: 1,
        instanceCount: 2,
        unattachedCount: 1,
        undefined: false,
      },
      {
        name: 'MissingModScript',
        type: '',
        memberCount: 0,
        instanceCount: 1,
        unattachedCount: 0,
        undefined: true,
      },
    ],
    activeThreads: [
      {
        threadId: 77,
        hasStack: true,
        stackFlags: 1,
        frameCount: 1,
        frames: [
          {
            scriptName: 'QuestScript',
            baseName: 'OnUpdate',
            stateName: 'ActiveState',
            instructionPointer: 12,
            ownerInstanceId: 1001,
            variableCount: 2,
          },
        ],
      },
      {
        threadId: 88,
        hasStack: true,
        stackFlags: 2,
        frameCount: 1,
        frames: [
          {
            scriptName: 'MissingModScript',
            baseName: 'OnUpdate',
            stateName: 'ActiveState',
            instructionPointer: 99,
            ownerInstanceId: 1003,
            variableCount: 0,
          },
        ],
      },
    ],
    globals: [
      { formId: 59, formIdHex: hexFormId(59), value: 12 },
      { formId: 16779264, formIdHex: hexFormId(16779264), value: 5 },
    ],
    changeForms: [
      {
        index: 0,
        formId: 20,
        formIdHex: hexFormId(20),
        formType: 15,
        changeFlags: 1,
        version: 68,
        storedLength: 2,
        uncompressedLength: 0,
        compressed: false,
        orphan: false,
      },
      {
        index: 1,
        formId: 16779264,
        formIdHex: hexFormId(16779264),
        formType: 15,
        changeFlags: 1,
        version: 68,
        storedLength: 2,
        uncompressedLength: 0,
        compressed: false,
        orphan: true,
      },
    ],
    changeFormsTruncated: false,
  };
}

function sampleCleanResult(dryRun: boolean): SaveCleanResult {
  return {
    dryRun,
    removedUnattachedInstances: 1,
    removedUndefinedElements: 4,
    terminatedThreads: 1,
    removedOrphanChangeForms: 2,
    editedGlobals: 1,
    originalSize: 2_621_440,
    cleanedSize: 2_400_000,
    bytesSaved: 221_440,
    backupCreated: !dryRun,
    outputPath: 'C:\\Saves\\Save42.fos',
    summary: dryRun
      ? 'Dry-run preview: 1 unattached script instance(s), 4 undefined element(s).'
      : 'Save cleaned: 1 unattached script instance(s), 4 undefined element(s). Backup (.bak) created.',
  };
}

function installSaveHost(overrides: Partial<SaveHost> = {}): SaveHost {
  const host: SaveHost = {
    BrowseForSave: vi.fn(async () => 'C:\\Saves\\Save42.fos'),
    AnalyzeSave: vi.fn(async () => sampleAnalysis()),
    PreviewClean: vi.fn(async () => sampleCleanResult(true)),
    ApplyClean: vi.fn(async () => sampleCleanResult(false)),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { save: host } } } });
  return host;
}

describe('saveClient helpers', () => {
  it('formats byte sizes and plugin indices', () => {
    expect(formatBytes(512)).toBe('512 B');
    expect(formatBytes(2048)).toBe('2.0 KB');
    expect(formatBytes(2 * 1024 * 1024)).toBe('2.00 MB');
    expect(formatPluginIndex(0, false)).toBe('00');
    expect(formatPluginIndex(15, false)).toBe('0F');
    expect(formatPluginIndex(10, true)).toBe('FE:00A');
  });

  it('classifies string table bloat severity', () => {
    expect(stringTableSeverity(0.4, false)).toBe('ok');
    expect(stringTableSeverity(0.75, false)).toBe('warning');
    expect(stringTableSeverity(0.92, false)).toBe('critical');
    expect(stringTableSeverity(0.5, true)).toBe('critical');
  });

  it('supports substring, regex, and reports invalid regexes safely', () => {
    const plain = compileSearchMatcher('quest', false);
    expect(plain.error).toBeNull();
    expect(plain.match('QuestScript')).toBe(true);
    expect(plain.match('ActorScript')).toBe(false);

    const rx = compileSearchMatcher('^Missing.*Script$', true);
    expect(rx.error).toBeNull();
    expect(rx.match('MissingModScript')).toBe(true);
    expect(rx.match('QuestScript')).toBe(false);

    const broken = compileSearchMatcher('[unclosed', true);
    expect(broken.error).not.toBeNull();
    expect(broken.match('anything')).toBe(false);
  });
});

describe('SaveCleanerPanel', () => {
  afterEach(() => {
    cleanup();
    Reflect.deleteProperty(window, 'chrome');
  });

  it('opens a save file and renders health dashboard, bloat bar, missing plugins, and f4se status', async () => {
    const host = installSaveHost();
    render(<SaveCleanerPanel />);

    fireEvent.click(screen.getByRole('button', { name: /Open \.fos/i }));

    await waitFor(() => {
      expect(host.BrowseForSave).toHaveBeenCalledTimes(1);
      expect(host.AnalyzeSave).toHaveBeenCalledWith('C:\\Saves\\Save42.fos');
    });

    expect(screen.getByText('SoleSurvivor')).toBeTruthy();
    expect(screen.getByText('Sanctuary Hills')).toBeTruthy();
    expect(screen.getByText('Lvl 25')).toBeTruthy();
    expect(screen.getByText(/Valid \(12 plugins\)/i)).toBeTruthy();
    expect(screen.getByText('RemovedMod.esp')).toBeTruthy();
    expect(screen.getByText('RemovedLight.esl')).toBeTruthy();

    const progress = screen.getByRole('progressbar', { name: /String table bloat/i });
    expect(progress.getAttribute('aria-valuenow')).toBe('52000');
    expect(progress.getAttribute('aria-valuemax')).toBe('65535');
  });

  it('runs Preview Clean and Clean & Backup with selected cleaner toggles', async () => {
    const host = installSaveHost();
    render(<SaveCleanerPanel />);

    fireEvent.click(screen.getByRole('button', { name: /Open \.fos/i }));
    await waitFor(() => expect(screen.getByText('SoleSurvivor')).toBeTruthy());

    fireEvent.click(screen.getByLabelText(/Purge Orphan ChangeForms/i));
    fireEvent.click(screen.getByRole('button', { name: /Preview Clean/i }));

    await waitFor(() => {
      expect(host.PreviewClean).toHaveBeenCalledWith('C:\\Saves\\Save42.fos', {
        purgeUnattachedInstances: true,
        purgeUndefinedElements: true,
        purgeOrphanChangeForms: true,
        terminateThreadIds: [],
        globalEdits: [],
        createBackup: false,
      });
    });
    expect(screen.getByText(/Dry-run preview:/i)).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: /Clean & Backup/i }));
    await waitFor(() => {
      expect(host.ApplyClean).toHaveBeenCalledWith('C:\\Saves\\Save42.fos', {
        purgeUnattachedInstances: true,
        purgeUndefinedElements: true,
        purgeOrphanChangeForms: true,
        terminateThreadIds: [],
        globalEdits: [],
        createBackup: true,
      });
      expect(host.AnalyzeSave).toHaveBeenCalledTimes(2);
    });
    expect(screen.getByText(/Backup \(\.bak\) created\./i)).toBeTruthy();
  });

  it('terminates an active thread with one click and edits a global variable inline', async () => {
    const host = installSaveHost();
    render(<SaveCleanerPanel />);

    fireEvent.click(screen.getByRole('button', { name: /Open \.fos/i }));
    await waitFor(() => expect(screen.getByText('SoleSurvivor')).toBeTruthy());

    fireEvent.click(screen.getByRole('tab', { name: /Active Threads/i }));
    const terminateButtons = screen.getAllByRole('button', { name: /Terminate Thread/i });
    fireEvent.click(terminateButtons[0]);

    await waitFor(() => {
      expect(host.ApplyClean).toHaveBeenCalledWith('C:\\Saves\\Save42.fos', {
        purgeUnattachedInstances: false,
        purgeUndefinedElements: false,
        purgeOrphanChangeForms: false,
        terminateThreadIds: [77],
        globalEdits: [],
        createBackup: true,
      });
    });

    fireEvent.click(screen.getByRole('tab', { name: /Globals/i }));
    const globalInput = screen.getByLabelText(`Global ${hexFormId(59)} value`);
    fireEvent.change(globalInput, { target: { value: '99.5' } });
    fireEvent.click(screen.getByRole('button', { name: /Clean & Backup/i }));

    await waitFor(() => {
      expect(host.ApplyClean).toHaveBeenLastCalledWith('C:\\Saves\\Save42.fos', {
        purgeUnattachedInstances: true,
        purgeUndefinedElements: true,
        purgeOrphanChangeForms: false,
        terminateThreadIds: [],
        globalEdits: [{ formId: 59, value: 99.5 }],
        createBackup: true,
      });
    });
  });

  it('filters scripts with regex search and displays plugins and change forms tabs', async () => {
    installSaveHost();
    render(<SaveCleanerPanel />);

    fireEvent.click(screen.getByRole('button', { name: /Open \.fos/i }));
    await waitFor(() => expect(screen.getByText('QuestScript')).toBeTruthy());

    fireEvent.click(screen.getByLabelText(/Regex/i));
    const searchInput = screen.getByLabelText(/Search save inspector/i);
    fireEvent.change(searchInput, { target: { value: '^Missing' } });

    expect(screen.queryByText('QuestScript')).toBeNull();
    expect(screen.getByText('MissingModScript')).toBeTruthy();

    fireEvent.change(searchInput, { target: { value: '[invalid' } });
    expect(screen.getByRole('alert').textContent).toContain('Invalid regex');

    fireEvent.change(searchInput, { target: { value: '' } });
    fireEvent.click(screen.getByRole('tab', { name: /Plugins/i }));
    expect(screen.getByText('Fallout4.esm')).toBeTruthy();

    fireEvent.click(screen.getByRole('tab', { name: /ChangeForms/i }));
    expect(screen.getByText(hexFormId(20))).toBeTruthy();
    expect(screen.getByText('Orphan')).toBeTruthy();
  });
});

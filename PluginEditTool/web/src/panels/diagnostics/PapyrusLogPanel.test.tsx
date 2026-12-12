import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import PapyrusLogPanel from './PapyrusLogPanel';
import { describeForm, filterGroups, formatBytes, formatFormId, formatUnix, shadowVerdict } from './papyrusLogModel';

const bridge = vi.hoisted(() => ({
  enabled: true,
  analyze: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
  shadows: vi.fn<(...args: unknown[]) => Promise<unknown>>(),
}));

vi.mock('../../core/backend', () => ({
  getPapyrusLog: () => (bridge.enabled ? { AnalyzeLog: bridge.analyze, ScriptShadows: bridge.shadows } : undefined),
}));

const report = {
  lines: 40,
  errors: 3,
  warnings: 1,
  info: 36,
  droppedEvents: 0,
  groups: [
    {
      level: 'error', category: 'none_call', title: 'Function called on a None object', hint: 'A property or variable was empty.',
      message: 'Cannot call Fire() on a None object, aborting function call', count: 3, firstLine: 4, lastLine: 30,
      firstTime: '12/07/2026 - 09:00:01AM', lastTime: '12/07/2026 - 09:00:09AM',
      stack: [{ descriptor: 'Quest (00012345)', formId: 74565, script: 'SampleQuestScript', function: 'OnInit', sourceFile: 'SampleQuestScript.psc', line: 12 }],
      scripts: ['SampleQuestScript'], formIds: [74565],
    },
    {
      level: 'warning', category: 'missing_script', title: 'Script not found', hint: '',
      message: 'Cannot open store for class "GhostScript", missing file?', count: 1, firstLine: 33, lastLine: 33,
      firstTime: '12/07/2026 - 09:00:10AM', lastTime: '12/07/2026 - 09:00:10AM', stack: [], scripts: ['GhostScript'], formIds: [],
    },
  ],
  scripts: [
    { name: 'SampleQuestScript', status: 'loose', archive: '', shadowsArchive: true },
    { name: 'GhostScript', status: 'missing', archive: '', shadowsArchive: false },
  ],
  forms: [{ raw: 74565, status: 'resolved', formKey: '012345:Sample.esp', signature: 'QUST', editorId: 'SampleQuest', winnerPlugin: 'Sample.esp', deleted: false, overrideCount: 0 }],
  scriptsChecked: true,
  warningsText: ['Form references are matched against the load order loaded now.'],
  unreadableArchives: [],
  truncated: false,
};

const shadowReport = {
  scriptsFolderFound: true,
  looseScripts: 5,
  archivesChecked: 2,
  unreadableArchives: [],
  scanError: '',
  shadows: [{
    script: 'SampleQuestScript', looseFile: 'Scripts/SampleQuestScript.pex', looseSize: 2048, looseModifiedUnix: 86400,
    archiveCopies: [{ archive: 'Fallout4 - Misc.ba2', size: 1024, archiveModifiedUnix: 0 }], identical: false,
  }],
};

describe('PapyrusLogPanel', () => {
  beforeEach(() => {
    bridge.enabled = true;
    bridge.analyze.mockReset();
    bridge.shadows.mockReset();
  });
  afterEach(cleanup);

  // Invariant (regression guard): pasted text not reaching the host, which would analyse an empty log.
  it('sends the pasted text and shows grouped counts, scripts and resolved records', async () => {
    bridge.analyze.mockResolvedValue(report);
    render(<PapyrusLogPanel onClose={() => {}} />);

    const analyze = screen.getByRole('button', { name: 'Analyze' }) as HTMLButtonElement;
    expect(analyze.disabled).toBe(true);
    fireEvent.change(screen.getByLabelText('Papyrus log text'), { target: { value: 'pasted' } });
    fireEvent.click(analyze);

    await waitFor(() => expect(screen.getByText('3x')).toBeTruthy());
    expect(bridge.analyze).toHaveBeenCalledWith('', 'pasted');
    expect(screen.getByText('Function called on a None object')).toBeTruthy();
    expect(screen.getByText('GhostScript')).toBeTruthy();
    expect(screen.getByText('No .pex found')).toBeTruthy();
    expect(screen.getByText('SampleQuest 012345:Sample.esp QUST')).toBeTruthy();
    expect(screen.getByText('Form references are matched against the load order loaded now.')).toBeTruthy();
  });

  // Invariant (regression guard): the filter hiding nothing, or hiding groups when the script name matches.
  it('filters the groups by script name', async () => {
    bridge.analyze.mockResolvedValue(report);
    render(<PapyrusLogPanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Papyrus log path'), { target: { value: 'sample/Papyrus.0.log' } });
    fireEvent.click(screen.getByRole('button', { name: 'Analyze' }));
    await waitFor(() => expect(screen.getByText('3x')).toBeTruthy());
    expect(bridge.analyze).toHaveBeenCalledWith('sample/Papyrus.0.log', '');

    fireEvent.change(screen.getByLabelText('Filter groups'), { target: { value: 'ghost' } });
    expect(screen.queryByText('3x')).toBeNull();
    expect(screen.getByText('1x')).toBeTruthy();
  });

  // Invariant (regression guard): a host error vanishing, which would leave the panel on its empty prompt.
  it('shows the host error when analysis fails', async () => {
    bridge.analyze.mockRejectedValue(new Error('PapyrusLogUnreadable: no such file'));
    render(<PapyrusLogPanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Papyrus log path'), { target: { value: 'missing.log' } });
    fireEvent.click(screen.getByRole('button', { name: 'Analyze' }));
    await waitFor(() => expect(screen.getByText(/Analysis failed: PapyrusLogUnreadable/)).toBeTruthy());
  });

  // Invariant (regression guard): the shadow tab dropping the sizes or the identical/different verdict.
  it('lists loose scripts that shadow an archive copy', async () => {
    bridge.shadows.mockResolvedValue(shadowReport);
    render(<PapyrusLogPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('tab', { name: 'Loose script shadows' }));
    fireEvent.click(screen.getByRole('button', { name: /Scan Data/ }));

    await waitFor(() => expect(screen.getByText('Differs from the archive copy')).toBeTruthy());
    expect(screen.getByText('SampleQuestScript')).toBeTruthy();
    expect(screen.getByText(/Fallout4 - Misc.ba2: 1.0 KiB/)).toBeTruthy();
  });

  // Invariant (regression guard): a missing Scripts folder reading as a clean "no shadows" result.
  it('says when the Data folder has no Scripts folder', async () => {
    bridge.shadows.mockResolvedValue({ ...shadowReport, scriptsFolderFound: false, looseScripts: 0, shadows: [] });
    render(<PapyrusLogPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('tab', { name: 'Loose script shadows' }));
    fireEvent.click(screen.getByRole('button', { name: /Scan Data/ }));
    await waitFor(() => expect(screen.getByText(/has no Scripts folder/)).toBeTruthy());
    expect(screen.queryByText(/No loose script overrides/)).toBeNull();
  });

  // Invariant (regression guard): a failed directory walk reading as a clean "no shadows" result.
  it('shows the scan error instead of the clean message when the walk failed', async () => {
    bridge.shadows.mockResolvedValue({ ...shadowReport, scriptsFolderFound: true, shadows: [], scanError: 'Stopped reading Data/Scripts: access denied' });
    render(<PapyrusLogPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('tab', { name: 'Loose script shadows' }));
    fireEvent.click(screen.getByRole('button', { name: /Scan Data/ }));
    await waitFor(() => expect(screen.getByText(/Scan incomplete: Stopped reading Data\/Scripts: access denied/)).toBeTruthy());
    expect(screen.queryByText(/No loose script overrides/)).toBeNull();
  });

  // Invariant (regression guard): the buttons staying live without a host, so a browser dev session throws on click.
  it('disables the actions and warns when the bridge is missing', () => {
    bridge.enabled = false;
    render(<PapyrusLogPanel onClose={() => {}} />);
    expect(screen.getByText(/bridge not available/)).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Papyrus log text'), { target: { value: 'x' } });
    expect((screen.getByRole('button', { name: 'Analyze' }) as HTMLButtonElement).disabled).toBe(true);
  });
});
describe('papyrusLogModel', () => {
  // Invariant (regression guard): a Form-ID in the top half of the range printing as a negative number or losing its leading zeros.
  it('prints form ids as eight upper-case hex digits', () => {
    expect(formatFormId(0x12345)).toBe('00012345');
    expect(formatFormId(0xfe000abc)).toBe('FE000ABC');
  });

  // Invariant (regression guard): a unit boundary bug that shows 1024 bytes as "1024 B" or a 0 timestamp as 1970.
  it('formats sizes and timestamps', () => {
    expect(formatBytes(1023)).toBe('1023 B');
    expect(formatBytes(2048)).toBe('2.0 KiB');
    expect(formatBytes(3 * 1024 * 1024)).toBe('3.0 MiB');
    expect(formatUnix(0)).toBe('unknown');
    expect(formatUnix(86400)).toBe('1970-01-02 00:00 UTC');
  });

  // Invariant (regression guard): an unresolved reference being shown as an empty name instead of the reason it did not resolve.
  it('describes resolved and unresolved forms', () => {
    const base = { raw: 0x12345, formKey: '012345:Sample.esp', signature: 'QUST', editorId: 'SampleQuest', winnerPlugin: 'Sample.esp', deleted: false, overrideCount: 0 };
    expect(describeForm({ ...base, status: 'resolved' })).toBe('SampleQuest 012345:Sample.esp QUST');
    expect(describeForm({ ...base, status: 'resolved', editorId: '', deleted: true })).toBe('012345:Sample.esp QUST (deleted)');
    expect(describeForm({ ...base, status: 'outsideLoadOrder' })).toBe('Outside the loaded load order');
  });

  // Invariant (regression guard): an unknown byte comparison being reported as a difference.
  it('names the shadow verdict', () => {
    const base = { script: 'A', looseFile: 'Scripts/A.pex', looseSize: 1, looseModifiedUnix: 1, archiveCopies: [] };
    expect(shadowVerdict({ ...base, identical: true })).toBe('Same bytes as the archive copy');
    expect(shadowVerdict({ ...base, identical: false })).toBe('Differs from the archive copy');
    expect(shadowVerdict({ ...base, identical: null })).toBe('Not compared');
  });

  // Invariant (regression guard): the filter ignoring script names, so a search for a script finds no group.
  it('filters groups by message, title and script', () => {
    const groups = [
      { message: 'Cannot call Fire()', scripts: ['SampleQuestScript'], title: 'None call' },
      { message: 'Unable to bind', scripts: ['OtherScript'], title: 'Bind failed' },
    ];
    expect(filterGroups(groups, '')).toHaveLength(2);
    expect(filterGroups(groups, 'samplequest')).toEqual([groups[0]]);
    expect(filterGroups(groups, 'bind')).toEqual([groups[1]]);
  });
});

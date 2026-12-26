import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { PatcherDiagnostic } from '../../core/backend';
import PatcherIniPanel from './PatcherIniPanel';
import {
  addEntryFields, diagnosticRange, formReference, insertAt, lineStarts, restoreLineEndings, splitLineEndings, utf8ToUtf16Column,
  worstSeverityByLine,
} from './patcherIniModel';

type Mock = ReturnType<typeof vi.fn>;

const clean = { Format: 'bos', EnvironmentLoaded: true, Lines: 0, Errors: 0, Warnings: 0, Infos: 0, Diagnostics: [] };

function install(overrides: { validate?: Mock; host?: Record<string, Mock>; backend?: Record<string, Mock> } = {}) {
  const backend = {
    PatcherIniValidate: overrides.validate ?? vi.fn(async () => JSON.stringify(clean)),
    PatcherIniPreview: vi.fn(async () => JSON.stringify({ Format: 'bos', TotalEntries: 0, Truncated: false, Entries: [] })),
    PatcherIniAddEntry: vi.fn(async () => JSON.stringify({ Text: '[Forms]\nX|Y\n', Line: 'X|Y', LineNumber: 2 })),
    SearchRecords: vi.fn(async () => JSON.stringify([{ FormKey: '000801:Base.esm', EditorID: 'ModScrap', Type: 'MISC', Plugin: 'Mod.esp' }])),
    ...overrides.backend,
  };
  const host = {
    BrowseForOpen: vi.fn(async () => ''),
    BrowseForSave: vi.fn(async () => ''),
    Read: vi.fn(async () => ''),
    Write: vi.fn(async () => ''),
    ...overrides.host,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { backend, patcherini: host } } } });
  return { backend, host };
}

const editor = () => screen.getByLabelText('INI text') as HTMLTextAreaElement;
const type = (value: string) => fireEvent.change(editor(), { target: { value } });

beforeEach(() => { vi.spyOn(window, 'confirm').mockReturnValue(true); });
afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
  Reflect.deleteProperty(window, 'chrome');
});

describe('PatcherIniPanel', () => {
  // Detects: typing must trigger a Radicle validation with the current text and format, and the counts and findings must be shown.
  it('validates typed text and lists the findings', async () => {
    const validate = vi.fn(async (_format: string, text: string) => JSON.stringify({
      ...clean, Errors: 1, Diagnostics: [{ Line: 1, Start: 0, End: 3, Severity: 'error', Code: 'unresolved_form', Message: `unknown ${text.length}` }],
    }));
    install({ validate });
    render(<PatcherIniPanel onClose={() => {}} />);
    type('Abc|Def');
    await screen.findByText(/1 errors/);
    expect(validate).toHaveBeenLastCalledWith('bos', 'Abc|Def', null);
    fireEvent.click(await screen.findByText(/Line 1: unknown 7/));
    expect(editor().selectionStart).toBe(0);
    expect(editor().selectionEnd).toBe(3);
  });

  // Detects: a slow answer for older text must not replace the findings of newer text, which would mark the wrong lines.
  it('shows only the newest validation answer', async () => {
    let releaseOld: (value: string) => void = () => {};
    const validate = vi.fn((_format: string, text: string) => {
      if (text === 'old') return new Promise<string>(resolve => { releaseOld = resolve; });
      return Promise.resolve(JSON.stringify({ ...clean, Warnings: 2 }));
    });
    install({ validate });
    render(<PatcherIniPanel onClose={() => {}} />);
    type('old');
    await waitFor(() => expect(validate).toHaveBeenCalledWith('bos', 'old', null), { timeout: 2000 });
    type('new');
    await screen.findByText(/2 warnings/, undefined, { timeout: 2000 });
    await act(async () => { releaseOld(JSON.stringify({ ...clean, Errors: 9 })); });
    expect(screen.queryByText(/9 errors/)).toBeNull();
    expect(screen.getByText(/2 warnings/)).toBeTruthy();
  });

  // Detects: a save into the game Data folder must surface the refusal and leave the text marked unsaved, never report it as saved.
  it('keeps the file dirty and shows the error when the save is refused', async () => {
    const Write = vi.fn(async () => { throw new Error('patcherini.Write: PatcherIniGameData: Save into the mod\'s own folder'); });
    const { host } = install({ host: { BrowseForSave: vi.fn(async () => 'D:/Game/Data/Mod_SWAP.ini'), Write } });
    render(<PatcherIniPanel onClose={() => {}} />);
    type('[Forms]\nA|B\n');
    fireEvent.click(screen.getByRole('button', { name: /^Save$/ }));
    await screen.findByText(/mod's own folder/);
    expect(host.Write).toHaveBeenCalledWith('D:/Game/Data/Mod_SWAP.ini', '[Forms]\nA|B\n');
    expect(screen.getByText(/Unsaved/).textContent).toContain('*');
    expect(screen.queryByText(/^Saved /)).toBeNull();
  });

  // Detects: Save on a file that already has a path must write there without asking again, and Save as must always ask.
  it('saves to the known path and asks only for Save as', async () => {
    const { host } = install({
      host: {
        BrowseForOpen: vi.fn(async () => 'C:/Mods/My_SWAP.ini'),
        Read: vi.fn(async () => JSON.stringify({ Path: 'C:/Mods/My_SWAP.ini', Text: '[Forms]\n', Format: 'bos' })),
        BrowseForSave: vi.fn(async () => 'C:/Mods/Other_SWAP.ini'),
      },
    });
    render(<PatcherIniPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Open/ }));
    await screen.findByText(/Opened My_SWAP\.ini/);
    expect(editor().value).toBe('[Forms]\n');
    type('[Forms]\nA|B\n');
    fireEvent.click(screen.getByRole('button', { name: /^Save$/ }));
    await waitFor(() => expect(host.Write).toHaveBeenCalledWith('C:/Mods/My_SWAP.ini', '[Forms]\nA|B\n'));
    expect(host.BrowseForSave).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: /Save as/ }));
    await waitFor(() => expect(host.Write).toHaveBeenCalledWith('C:/Mods/Other_SWAP.ini', '[Forms]\nA|B\n'));
  });

  // Detects: opening a _DISTR.ini must switch the card to the SPID format reported by the file name, so its lines are not checked as another format.
  it('switches format to the one the opened file reports', async () => {
    const validate = vi.fn(async () => JSON.stringify(clean));
    install({
      validate,
      host: {
        BrowseForOpen: vi.fn(async () => 'C:/Mods/My_DISTR.ini'),
        Read: vi.fn(async () => JSON.stringify({ Path: 'C:/Mods/My_DISTR.ini', Text: 'Spell = X\n', Format: 'spid' })),
      },
    });
    render(<PatcherIniPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Open/ }));
    await waitFor(() => expect(validate).toHaveBeenLastCalledWith('spid', 'Spell = X\n', null), { timeout: 2000 });
    expect((screen.getByLabelText('Patcher format') as HTMLSelectElement).value).toBe('spid');
  });

  // Detects: a CRLF file must keep its CRLF line ends on save, because the textarea reports LF and a plain write would rewrite every line ending.
  it('writes CRLF back for a file that was opened with CRLF', async () => {
    const validate = vi.fn(async () => JSON.stringify(clean));
    const { host } = install({
      validate,
      host: {
        BrowseForOpen: vi.fn(async () => 'C:/Mods/Crlf_SWAP.ini'),
        Read: vi.fn(async () => JSON.stringify({ Path: 'C:/Mods/Crlf_SWAP.ini', Text: '[Forms]\r\nA|B\r\n', Format: 'bos' })),
      },
    });
    render(<PatcherIniPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Open/ }));
    await screen.findByText(/Opened Crlf_SWAP/);
    expect(editor().value).toBe('[Forms]\nA|B\n');
    expect(screen.getByTitle('C:/Mods/Crlf_SWAP.ini').textContent).not.toContain('*');
    type('[Forms]\nA|B\nC|D\n');
    fireEvent.click(screen.getByRole('button', { name: /^Save$/ }));
    await waitFor(() => expect(host.Write).toHaveBeenCalledWith('C:/Mods/Crlf_SWAP.ini', '[Forms]\r\nA|B\r\nC|D\r\n'));
  });

  // Detects: the add-entry form must send its fields to Radicle and take the returned text, never build the line itself.
  it('adds an entry through the Radicle formatter', async () => {
    const { backend } = install();
    render(<PatcherIniPanel onClose={() => {}} />);
    const [original, swap] = screen.getAllByPlaceholderText('EditorID or 0x800~Plugin.esp');
    fireEvent.change(original, { target: { value: 'X' } });
    fireEvent.change(swap, { target: { value: 'Y' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add to file' }));
    await waitFor(() => expect(editor().value).toBe('[Forms]\nX|Y\n'));
    expect(backend.PatcherIniAddEntry).toHaveBeenCalledWith('bos', '', [
      ['section', 'Forms'], ['original', 'X'], ['swaps', 'Y'], ['transforms', ''], ['chance', ''], ['filters', ''],
    ]);
  });

  // Detects: a looked-up record must be inserted at the caret in the syntax of the chosen format.
  it('inserts a looked-up record at the caret', async () => {
    install();
    render(<PatcherIniPanel onClose={() => {}} />);
    type('[Forms]\n|Y');
    editor().setSelectionRange(8, 8);
    fireEvent.change(screen.getByLabelText('Look up a record'), { target: { value: 'scrap' } });
    fireEvent.click(await screen.findByRole('button', { name: /ModScrap/ }, { timeout: 2000 }));
    expect(editor().value).toBe('[Forms]\nModScrap|Y');
  });

  // Detects: a failed record lookup must not look like a search with no matches.
  it('shows why a record lookup failed', async () => {
    install({ backend: { SearchRecords: vi.fn(async () => { throw new Error('no plugins loaded'); }) } });
    render(<PatcherIniPanel onClose={() => {}} />);
    fireEvent.change(screen.getByLabelText('Look up a record'), { target: { value: 'scrap' } });
    expect((await screen.findByText(/Lookup failed:/, undefined, { timeout: 2000 })).textContent).toContain('no plugins loaded');
  });

  // Detects: the preview must show each entry's targeted records and surface a backend refusal such as no plugins loaded.
  it('shows preview targets and the refusal when no plugins are loaded', async () => {
    const preview = vi.fn()
      .mockResolvedValueOnce(JSON.stringify({
        Format: 'bos', TotalEntries: 1, Truncated: false,
        Entries: [{ Line: 2, Summary: 'Swap A for B', TotalTargets: 1, Truncated: false, Notes: [], Targets: [{ Role: 'original', FormKey: '000800:Base.esm', Plugin: 'Base.esm', EditorID: 'BaseA', Name: 'Plain A', Type: 'MISC' }] }],
      }))
      .mockRejectedValueOnce(new Error('backend.PatcherIniPreview: NoPluginsLoaded: Load plugins before previewing'));
    install({ backend: { PatcherIniPreview: preview } });
    render(<PatcherIniPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /Show targeted records/ }));
    await screen.findByText(/Line 2: Swap A for B/);
    expect(screen.getByText(/BaseA/)).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: /Show targeted records/ }));
    await screen.findByText(/Load plugins before previewing/);
    expect(screen.queryByText(/Swap A for B/)).toBeNull();
  });

  // Detects: closing with unsaved text must ask first, and declining must keep the card open.
  it('asks before closing unsaved text', () => {
    install();
    const onClose = vi.fn();
    const confirm = vi.spyOn(window, 'confirm').mockReturnValueOnce(false).mockReturnValueOnce(true);
    render(<PatcherIniPanel onClose={onClose} />);
    type('x');
    fireEvent.click(screen.getByTitle('Close'));
    expect(onClose).not.toHaveBeenCalled();
    fireEvent.click(screen.getByTitle('Close'));
    expect(onClose).toHaveBeenCalledTimes(1);
    expect(confirm).toHaveBeenCalledTimes(2);
  });

  // Detects: without the native bridge the card must say so and keep save disabled instead of throwing.
  it('shows the unavailable warning without a host', () => {
    render(<PatcherIniPanel onClose={() => {}} />);
    expect(screen.getByText(/bridge not available/)).toBeTruthy();
    expect((screen.getByRole('button', { name: /^Save$/ }) as HTMLButtonElement).disabled).toBe(true);
  });
});

const diag = (Line: number, Start: number, End: number, Severity: PatcherDiagnostic['Severity'] = 'error'): PatcherDiagnostic =>
  ({ Line, Start, End, Severity, Code: 'x', Message: 'm' });

describe('diagnosticRange', () => {
  // Detects: Radicle spans are UTF-8 byte offsets, so a multi-byte character before the error must not shift the highlight by its extra bytes.
  it('converts byte offsets to UTF-16 columns past non-ASCII text', () => {
    const text = '; café 😀\nItem = Bad';
    expect(utf8ToUtf16Column('café x', 6)).toBe(5);
    expect(diagnosticRange(text, diag(2, 7, 10))).toEqual({ from: text.indexOf('Bad'), to: text.length });
    const accented = 'Spell = éclair\n';
    expect(diagnosticRange(accented, diag(1, 8, 15))).toEqual({ from: 8, to: 14 });
  });

  // Detects: a BOM must not shift line 1 findings, because Radicle holds the BOM apart and its spans start after it.
  it('ignores a leading BOM and the CR of CRLF lines', () => {
    const text = '﻿[Forms]\r\nA|B\r\nC|D\r\n';
    expect(lineStarts(text)).toEqual([1, 10, 15, 20]);
    expect(diagnosticRange(text, diag(1, 0, 7))).toEqual({ from: 1, to: 8 });
    expect(diagnosticRange(text, diag(3, 2, 3))).toEqual({ from: 17, to: 18 });
  });

  // Detects: a diagnostic whose span runs past the line end must clamp to the line, not select into the next line.
  it('clamps a span to the end of its line', () => {
    expect(diagnosticRange('ab\ncd', diag(1, 1, 99))).toEqual({ from: 1, to: 2 });
    expect(diagnosticRange('ab', diag(9, 0, 1))).toEqual({ from: 0, to: 1 });
  });
});

describe('worstSeverityByLine', () => {
  // Detects: the gutter must show the worst finding for a line, so an info note cannot hide an error on the same line.
  it('keeps the highest severity per line', () => {
    const marks = worstSeverityByLine([diag(1, 0, 1, 'info'), diag(1, 0, 1, 'error'), diag(1, 0, 1, 'warning'), diag(2, 0, 1, 'warning')]);
    expect(marks.get(1)).toBe('error');
    expect(marks.get(2)).toBe('warning');
  });
});

describe('formReference', () => {
  // Detects: RobCo needs Plugin|HEX while SPID and Base Object Swapper take an EditorID or 0xHEX~Plugin, and the plugin must be the one in the FormKey, not the winning override.
  it('builds the syntax each format documents', () => {
    const hit = { FormKey: '000801:Base.esm', EditorID: 'MyKeyword', Plugin: 'Winner.esp' };
    expect(formReference('robco', hit)).toBe('Base.esm|000801');
    expect(formReference('spid', hit)).toBe('MyKeyword');
    expect(formReference('bos', { ...hit, EditorID: '' })).toBe('0x801~Base.esm');
  });

  // Detects: a light plugin record must keep its short local id, and a zero id must still print as 0x0, never an empty hex literal.
  it('keeps light-plugin ids and never prints an empty hex literal', () => {
    expect(formReference('spid', { FormKey: '000801:Light.esl', EditorID: '' })).toBe('0x801~Light.esl');
    expect(formReference('spid', { FormKey: '000000:Base.esm', EditorID: '' })).toBe('0x0~Base.esm');
  });
});

describe('insertAt', () => {
  // Detects: the lookup must insert at the caret and report the caret after the snippet, and a caret past the end must clamp.
  it('inserts at the caret and clamps', () => {
    expect(insertAt('ab', 1, 'XY')).toEqual({ text: 'aXYb', caret: 3 });
    expect(insertAt('ab', 99, 'Z')).toEqual({ text: 'abZ', caret: 3 });
  });
});

describe('line endings', () => {
  // Detects: a file mixing LF and CRLF must come back byte for byte, so saving does not rewrite every untouched line ending.
  it('keeps mixed endings and gives a new line the usual ending', () => {
    const mixed = '[Forms]\r\nA|B\nC|D\r\n';
    const { text, endings } = splitLineEndings(mixed);
    expect(text).toBe('[Forms]\nA|B\nC|D\n');
    expect(restoreLineEndings(text, endings)).toBe(mixed);
    expect(restoreLineEndings('[Forms]\nA|B\nE|F\nC|D\n', endings)).toBe('[Forms]\r\nA|B\nE|F\r\nC|D\r\n');
    expect(restoreLineEndings('X\nY', splitLineEndings('').endings)).toBe('X\nY');
  });
});

describe('addEntryFields', () => {
  // Detects: the form must send fields in the order Radicle documents and default a select to its first option, so an untouched Type or Section is not sent empty.
  it('defaults selects and orders the fields', () => {
    const bos = addEntryFields('bos', { original: 'A', swaps: 'B' }, []);
    expect(bos[0]).toEqual(['section', 'Forms']);
    expect(bos.slice(1, 3)).toEqual([['original', 'A'], ['swaps', 'B']]);
    expect(addEntryFields('spid', { form: 'X', type: 'Perk' }, []).slice(0, 2)).toEqual([['type', 'Perk'], ['form', 'X']]);
  });

  // Detects: RobCo rows must keep their order and an empty key row must be dropped rather than sent as an empty segment.
  it('keeps RobCo rows in order and skips blank keys', () => {
    expect(addEntryFields('robco', {}, [{ key: 'filterByRaces', value: 'A' }, { key: ' ', value: 'z' }, { key: 'spellsToAdd', value: 'B' }]))
      .toEqual([['filterByRaces', 'A'], ['spellsToAdd', 'B']]);
  });
});

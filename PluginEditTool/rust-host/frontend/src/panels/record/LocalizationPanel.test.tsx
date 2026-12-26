import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { StringsHost, StringsPage } from '../../core/backend';
import LocalizationPanel from './LocalizationPanel';
import { LANGUAGE_STORAGE_KEY } from '../../i18n/languages';
import type { ConfirmRequest } from '../../core/useDialogs';
import { bumpPreviewGeneration } from '../../assetBrowser/preview/previewGeneration';

const confirm = vi.hoisted(() => vi.fn<(req: ConfirmRequest) => Promise<boolean>>());
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm }) }));

const pageJson = (page: Partial<StringsPage> & Pick<StringsPage, 'rows'>) =>
  JSON.stringify({ total: page.rows.length, offset: 0, limit: 200, ...page });

const tablesJson = (skippedArchives: { path: string; reason: string }[] = []) => JSON.stringify({
  tables: [
    { kind: 'STRINGS', path: 'Data/Strings/Mod_en.STRINGS', count: 3, source: 'loose' },
    { kind: 'DLSTRINGS', path: 'Data/Strings/Mod_en.DLSTRINGS', count: 1, source: 'loose' },
  ],
  skippedArchives,
});

const EMPTY_TABLES = JSON.stringify({ tables: [], skippedArchives: [] });

function installHost(): StringsHost {
  const host: StringsHost = {
    ListStringTables: vi.fn(async () => tablesJson()),
    GetStrings: vi.fn(async () => pageJson({
      total: 2,
      rows: [
        { id: 10, text: 'Apple pie' },
        { id: 20, text: 'Banana' },
      ],
    })),
    LookupString: vi.fn(async () => '[]'),
    SetString: vi.fn(async () => '{"id":10,"pending":true}'),
    LocalizePlugin: vi.fn(async () => '{"ok":true,"status":"converted","converted":4,"staged":true}'),
    ApplyStringEdits: vi.fn(async () => '{"ok":true,"applied":1,"results":[{"status":"updated"}]}'),
    AddString: vi.fn(async () => '{"id":30,"pending":true}'),
    RemoveString: vi.fn(async () => '{"id":10,"pending":true}'),
    ImportStrings: vi.fn(async () => '{"rows":1,"mode":"merge","pending":true}'),
    ExportStrings: vi.fn(async () => '{"kind":"STRINGS","language":"en","rows":[]}'),
    SaveStringTables: vi.fn(async () => '{"saved":[]}'),
    DiscardStringEdits: vi.fn(async () => '{"discarded":0}'),
    TranslationCollect: vi.fn(async () => '{}'),
    TranslationApply: vi.fn(async () => '{}'),
    TranslationDictionaryBuild: vi.fn(async () => '{}'),
  };
  Object.assign(window, {
    chrome: {
      webview: {
        hostObjects: {
          strings: host,
          appInterop: {
            GetPlugins: vi.fn(async () => JSON.stringify([{ Key: 'Mod.esp' }, { Key: 'Other.esp' }])),
          },
        },
      },
    },
  });
  return host;
}

async function pickPlugin(firstRow = 'Apple pie') {
  await screen.findByRole('option', { name: 'Mod.esp' }, { timeout: 15000 });
  fireEvent.change(screen.getByRole('combobox', { name: 'Plugin' }), { target: { value: 'Mod.esp' } });
  await screen.findByText(firstRow);
}

beforeEach(() => { confirm.mockReset(); confirm.mockResolvedValue(true); });

afterEach(() => {
  cleanup();
  localStorage.clear();
  Reflect.deleteProperty(window, 'chrome');
});

function installBackend() {
  const openPlugin = vi.fn(async () => '{"sessionId":1}');
  Object.assign(window.chrome!.webview!.hostObjects!, { backend: { OpenPlugin: openPlugin } });
  return openPlugin;
}

function stageRecordEdit(formId: string, text: string) {
  fireEvent.change(screen.getByRole('textbox', { name: 'Local FormID (hex)' }), { target: { value: formId } });
  fireEvent.change(screen.getByRole('textbox', { name: 'Record text' }), { target: { value: text } });
  fireEvent.click(screen.getByRole('button', { name: 'Stage record edit' }));
}

describe('LocalizationPanel', () => {
  it('switches to the translation grid and collects texts for the chosen plugin', async () => {
    const host = installHost();
    vi.mocked(host.TranslationCollect).mockResolvedValue(JSON.stringify({
      plugin: 'Mod.esp', localized: true, sourceLanguage: 'en', targetLanguage: 'fr', total: 1, offset: 0, limit: 500,
      counts: { all: 1, translated: 0, untranslated: 1 },
      rows: [{ key: 'k', formKey: '000800:Mod.esp', record: 'RACE', subrecord: 'FULL', index: 0, editorId: 'R',
               state: 'table', source: 'Race name', target: '', status: 'untranslated' }],
    }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Translate' }));

    expect(await screen.findByText('Race name')).toBeTruthy();
    expect(host.TranslationCollect).toHaveBeenCalledWith('Mod.esp', 'en', 'fr', '', 'all', 0, 500, '', '');
  }, 20000);

  it('says the bridge is unavailable outside the desktop host', () => {
    render(<LocalizationPanel onClose={() => {}} />);
    expect(screen.getByText(/Strings bridge not available/)).toBeTruthy();
  });

  it('lists tables for the chosen plugin and shows their rows', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    expect(host.ListStringTables).toHaveBeenCalledWith('Mod.esp', 'en');
    expect(host.GetStrings).toHaveBeenCalledWith('Mod.esp', 'en', 'STRINGS', '', 0, 200);
    expect(screen.getByText('Banana')).toBeTruthy();
  }, 20000);

  it('sends the trimmed search text and resets to the first page', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const input = screen.getByRole('textbox', { name: 'Search text or ID' });
    fireEvent.change(input, { target: { value: '  apple ' } });
    fireEvent.submit(input.closest('form')!);

    await vi.waitFor(() =>
      expect(host.GetStrings).toHaveBeenLastCalledWith('Mod.esp', 'en', 'STRINGS', 'apple', 0, 200));
  });

  it('lists every table that holds a numeric ID', async () => {
    const host = installHost();
    vi.mocked(host.LookupString).mockResolvedValue(JSON.stringify([
      { kind: 'STRINGS', id: 10, text: 'Apple pie' },
      { kind: 'DLSTRINGS', id: 10, text: 'Apple dessert' },
    ]));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const input = screen.getByRole('textbox', { name: 'Search text or ID' });
    fireEvent.change(input, { target: { value: '10' } });
    fireEvent.submit(input.closest('form')!);

    expect(await screen.findByText('Apple dessert')).toBeTruthy();
    expect(screen.getByText('DLSTRINGS')).toBeTruthy();
    expect(host.LookupString).toHaveBeenCalledWith('Mod.esp', 'en', 10);
  });

  it('pages forward by the page size', async () => {
    const host = installHost();
    vi.mocked(host.GetStrings).mockImplementation(async (_p, _l, _t, _f, offset) => pageJson({
      total: 450,
      offset,
      rows: [{ id: 10 + offset, text: `row ${offset}` }],
    }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin('row 0');

    fireEvent.click(screen.getByText('Next', { exact: false }));
    await vi.waitFor(() =>
      expect(host.GetStrings).toHaveBeenLastCalledWith('Mod.esp', 'en', 'STRINGS', '', 200, 200));
  });

  it('shows read failures through errorText', async () => {
    const host = installHost();
    vi.mocked(host.GetStrings).mockRejectedValue(new Error('boom'));
    render(<LocalizationPanel onClose={() => {}} />);
    await screen.findByRole('option', { name: 'Mod.esp' }, { timeout: 15000 });
    fireEvent.change(screen.getByRole('combobox', { name: 'Plugin' }), { target: { value: 'Mod.esp' } });

    expect(await screen.findByText('Could not read strings: boom')).toBeTruthy();
  });

  it('does not stay on Loading when the language has no tables', async () => {
    const host = installHost();
    vi.mocked(host.ListStringTables).mockImplementation(async (_p, lang) => lang === 'de' ? EMPTY_TABLES : tablesJson());
    vi.mocked(host.GetStrings).mockImplementation(async (_p, _l, t) =>
      t === 'DLSTRINGS' ? new Promise<string>(() => {}) : pageJson({ total: 2, rows: [{ id: 10, text: 'Apple pie' }] }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.change(screen.getByRole('combobox', { name: 'String table' }), { target: { value: 'DLSTRINGS' } });
    fireEvent.change(screen.getByRole('combobox', { name: 'Language' }), { target: { value: 'de' } });
    expect(await screen.findByText('No string tables for this plugin and language.')).toBeTruthy();
    expect(screen.queryByText('Loading…')).toBeNull();
  });

  it('defaults the strings language to the app language until one is picked in the panel', () => {
    installHost();
    localStorage.setItem(LANGUAGE_STORAGE_KEY, 'pt-BR');
    render(<LocalizationPanel onClose={() => {}} />);
    expect((screen.getByRole('combobox', { name: 'Language' }) as HTMLSelectElement).value).toBe('ptbr');
    cleanup();
    localStorage.setItem('localization.language', 'fr');
    render(<LocalizationPanel onClose={() => {}} />);
    expect((screen.getByRole('combobox', { name: 'Language' }) as HTMLSelectElement).value).toBe('fr');
  });

  it('keeps the chosen table and stores the language when the language changes', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.change(screen.getByRole('combobox', { name: 'String table' }), { target: { value: 'DLSTRINGS' } });
    fireEvent.change(screen.getByRole('combobox', { name: 'Language' }), { target: { value: 'fr' } });

    await vi.waitFor(() =>
      expect(host.GetStrings).toHaveBeenLastCalledWith('Mod.esp', 'fr', 'DLSTRINGS', '', 0, 200));
    expect(localStorage.getItem('localization.language')).toBe('fr');
  });

  it('disables Prev on the first page and Next on the last, and Prev steps back one page', async () => {
    const host = installHost();
    vi.mocked(host.GetStrings).mockImplementation(async (_p, _l, _t, _f, offset) => pageJson({
      total: 450,
      offset,
      rows: [{ id: 10 + offset, text: `row ${offset}` }],
    }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin('row 0');
    const prev = () => screen.getByRole('button', { name: /Prev/ }) as HTMLButtonElement;
    const next = () => screen.getByRole('button', { name: /Next/ }) as HTMLButtonElement;

    await vi.waitFor(() => expect(next().disabled).toBe(false));
    expect(prev().disabled).toBe(true);

    fireEvent.click(next());
    await screen.findByText('row 200');
    await vi.waitFor(() => expect(next().disabled).toBe(false));
    fireEvent.click(next());
    await screen.findByText('row 400');
    await vi.waitFor(() => expect(prev().disabled).toBe(false));
    expect(next().disabled).toBe(true);

    fireEvent.click(prev());
    await screen.findByText('201-201 of 450');
    await vi.waitFor(() =>
      expect(host.GetStrings).toHaveBeenLastCalledWith('Mod.esp', 'en', 'STRINGS', '', 200, 200));
  });

  it('blocks navigation while a row draft is unsaved so the draft cannot be dropped', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });

    expect((screen.getByRole('combobox', { name: 'String table' }) as HTMLSelectElement).disabled).toBe(true);
    expect((screen.getByRole('combobox', { name: 'Language' }) as HTMLSelectElement).disabled).toBe(true);
    expect((screen.getByRole('combobox', { name: 'Plugin' }) as HTMLSelectElement).disabled).toBe(true);
    fireEvent.change(screen.getByRole('combobox', { name: 'Language' }), { target: { value: 'fr' } });
    expect(host.GetStrings).not.toHaveBeenCalledWith('Mod.esp', 'fr', 'STRINGS', '', 0, 200);
    expect((screen.getByRole('textbox', { name: 'Text for string 10' }) as HTMLTextAreaElement).value).toBe('Apple tart');

    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    expect((screen.getByRole('combobox', { name: 'String table' }) as HTMLSelectElement).disabled).toBe(false);
  });

  it('disables every write while a row draft is open so no write reloads and drops the draft (detects a write enabled over an open draft)', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });
    fireEvent.change(screen.getByRole('textbox', { name: 'New string text' }), { target: { value: 'Cherry' } });

    expect((screen.getByRole('button', { name: 'Add string' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Import' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Save string tables' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Discard edits' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('button', { name: 'Remove string 20' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByRole('textbox', { name: 'Text for string 10' }) as HTMLTextAreaElement).value).toBe('Apple tart');
    expect(host.AddString).not.toHaveBeenCalled();
    expect(host.SaveStringTables).not.toHaveBeenCalled();
  });

  it('asks before discarding edits and names the tables the discard covers', async () => {
    const host = installHost();
    confirm.mockResolvedValue(false);
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Discard edits' }));

    await vi.waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    expect(confirm.mock.calls[0][0].message).toMatch(/all en string tables/i);
    expect(host.DiscardStringEdits).not.toHaveBeenCalled();
  });

  it('keeps text typed while a save request is still pending', async () => {
    const host = installHost();
    let finishSave: (value: string) => void = () => {};
    vi.mocked(host.SetString).mockImplementation(() => new Promise<string>(resolve => { finishSave = resolve; }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save edit' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart v2' } });

    await act(async () => { finishSave('{"id":10,"pending":true}'); });

    expect((screen.getByRole('textbox', { name: 'Text for string 10' }) as HTMLTextAreaElement).value).toBe('Apple tart v2');
    expect(host.ListStringTables).toHaveBeenCalledTimes(1);
  });

  it('keeps the plugin the user switched to when an earlier write finishes', async () => {
    const host = installHost();
    let finishAdd: (value: string) => void = () => {};
    vi.mocked(host.AddString).mockImplementation(() => new Promise<string>(resolve => { finishAdd = resolve; }));
    vi.mocked(host.GetStrings).mockImplementation(async (p) => pageJson({
      total: 1,
      rows: [{ id: 10, text: p === 'Other.esp' ? 'Other row' : 'Apple pie' }],
    }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.change(screen.getByLabelText('New string text'), { target: { value: 'Added' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add string' }));
    fireEvent.change(screen.getByRole('combobox', { name: 'Plugin' }), { target: { value: 'Other.esp' } });
    await screen.findByText('Other row');

    await act(async () => { finishAdd('{"id":30,"pending":true}'); });

    expect(screen.getByText('Other row')).toBeTruthy();
    expect(host.GetStrings).toHaveBeenLastCalledWith('Other.esp', 'en', 'STRINGS', '', 0, 200);
  });

  it('refuses an export whose recorded table and language do not match the panel', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const json = JSON.stringify({ kind: 'DLSTRINGS', language: 'de', rows: [{ id: 10, text: 'Pear' }] });
    const file = { text: async () => json } as unknown as File;
    fireEvent.change(screen.getByLabelText('Import file'), { target: { files: [file] } });

    expect(await screen.findByText(/holds DLSTRINGS strings for de, not STRINGS \(en\)/)).toBeTruthy();
    expect(host.ImportStrings).not.toHaveBeenCalled();
  });

  it('stages an edit and saves it: SetString runs before SaveStringTables', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save edit' }));
    await vi.waitFor(() => expect(host.ListStringTables).toHaveBeenCalledTimes(2));
    expect(host.SetString).toHaveBeenCalledWith('Mod.esp', 'en', 'STRINGS', 10, 'Apple tart');

    const save = () => screen.getByRole('button', { name: 'Save string tables' }) as HTMLButtonElement;
    await vi.waitFor(() => expect(save().disabled).toBe(false));
    fireEvent.click(save());
    await vi.waitFor(() => expect(host.SaveStringTables).toHaveBeenCalledWith('Mod.esp', 'en'));
    expect(vi.mocked(host.SetString).mock.invocationCallOrder[0])
      .toBeLessThan(vi.mocked(host.SaveStringTables).mock.invocationCallOrder[0]);
  });

  it('imports the chosen file with the chosen mode', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const json = JSON.stringify({ kind: 'STRINGS', language: 'en', rows: [{ id: 10, text: 'Pear' }] });
    const file = { text: async () => json } as unknown as File;
    fireEvent.change(screen.getByRole('combobox', { name: 'Import mode' }), { target: { value: 'replace' } });
    fireEvent.change(screen.getByLabelText('Import file'), { target: { files: [file] } });

    await vi.waitFor(() =>
      expect(host.ImportStrings).toHaveBeenCalledWith('Mod.esp', 'en', 'STRINGS', json, 'replace'));
  });

  it('asks before removing a string and sends nothing when the user declines', async () => {
    const host = installHost();
    confirm.mockResolvedValue(false);
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Remove string 10' }));
    await vi.waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    expect(host.RemoveString).not.toHaveBeenCalled();
  });

  it('removes a string once the user confirms', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Remove string 10' }));
    await vi.waitFor(() => expect(host.RemoveString).toHaveBeenCalledWith('Mod.esp', 'en', 'STRINGS', 10));
  });

  it('asks before a replace import and sends nothing when the user declines', async () => {
    const host = installHost();
    confirm.mockResolvedValue(false);
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const file = { text: async () => '{"rows":[]}' } as unknown as File;
    fireEvent.change(screen.getByRole('combobox', { name: 'Import mode' }), { target: { value: 'replace' } });
    fireEvent.change(screen.getByLabelText('Import file'), { target: { files: [file] } });
    await vi.waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    expect(confirm.mock.calls[0][0].confirmLabel).toBe('Replace');
    expect(host.ImportStrings).not.toHaveBeenCalled();
  });

  it('does not ask before a merge import', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const json = '{"rows":[]}';
    const file = { text: async () => json } as unknown as File;
    fireEvent.change(screen.getByRole('combobox', { name: 'Import mode' }), { target: { value: 'merge' } });
    fireEvent.change(screen.getByLabelText('Import file'), { target: { files: [file] } });
    await vi.waitFor(() =>
      expect(host.ImportStrings).toHaveBeenCalledWith('Mod.esp', 'en', 'STRINGS', json, 'merge'));
    expect(confirm).not.toHaveBeenCalled();
  });

  it('keeps ID lookup rows read-only', async () => {
    const host = installHost();
    vi.mocked(host.LookupString).mockResolvedValue(JSON.stringify([{ kind: 'DLSTRINGS', id: 10, text: 'Apple dessert' }]));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const input = screen.getByRole('textbox', { name: 'Search text or ID' });
    fireEvent.change(input, { target: { value: '10' } });
    fireEvent.submit(input.closest('form')!);

    expect(await screen.findByText('Apple dessert')).toBeTruthy();
    expect(screen.queryByRole('button', { name: /(Edit|Remove) string/ })).toBeNull();
  });

  it('drops a cancelled row draft without writing or discarding anything', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));

    expect(screen.queryByRole('textbox', { name: 'Text for string 10' })).toBeNull();
    expect(screen.getByText('Apple pie')).toBeTruthy();
    expect(host.SetString).not.toHaveBeenCalled();
    expect(host.DiscardStringEdits).not.toHaveBeenCalled();
  });

  it('discards with the plugin and language once the user confirms', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Discard edits' }));
    await vi.waitFor(() => expect(host.DiscardStringEdits).toHaveBeenCalledWith('Mod.esp', 'en'));
  });

  it('keeps staged edits when the plugin and language are switched', async () => {
    const host = installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Edit string 10' }));
    fireEvent.change(screen.getByRole('textbox', { name: 'Text for string 10' }), { target: { value: 'Apple tart' } });
    fireEvent.click(screen.getByRole('button', { name: 'Save edit' }));
    const select = (name: string) => screen.getByRole('combobox', { name }) as HTMLSelectElement;
    await vi.waitFor(() => expect(select('Plugin').disabled).toBe(false));
    fireEvent.change(select('Plugin'), { target: { value: 'Other.esp' } });
    fireEvent.change(select('Language'), { target: { value: 'fr' } });

    await vi.waitFor(() => expect(host.ListStringTables).toHaveBeenLastCalledWith('Other.esp', 'fr'));
    expect(host.DiscardStringEdits).not.toHaveBeenCalled();
    expect(host.SaveStringTables).not.toHaveBeenCalled();
  });

  it('shows skipped archives as a warning', async () => {
    const host = installHost();
    vi.mocked(host.ListStringTables).mockResolvedValue(
      tablesJson([{ path: 'Data/Patch - Junk.ba2', reason: 'not a BA2 archive' }]));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    expect(screen.getByText(/Patch - Junk\.ba2/)).toBeTruthy();
  });

  it('shows why a confirmed discard failed', async () => {
    const host = installHost();
    vi.mocked(host.DiscardStringEdits).mockRejectedValue(new Error('StringsStillReferenced'));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Discard edits' }));

    expect(await screen.findByText(/Could not discard string edits: StringsStillReferenced/)).toBeTruthy();
  });

  it('warns when a localized plugin is missing a string table', async () => {
    installHost();
    Object.assign(window.chrome!.webview!.hostObjects!, {
      appInterop: { GetPlugins: vi.fn(async () => JSON.stringify([{ Key: 'Mod.esp', IsLocalized: true }])) },
    });
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    expect(screen.getByText('Mod.esp is localized but has no ILSTRINGS table for en.')).toBeTruthy();
  });

  it('looks up a hex ID and reports one that several tables use', async () => {
    const host = installHost();
    vi.mocked(host.LookupString).mockResolvedValue(JSON.stringify([
      { kind: 'STRINGS', id: 10, text: 'Apple pie' },
      { kind: 'DLSTRINGS', id: 10, text: 'Apple dessert' },
    ]));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    const input = screen.getByRole('textbox', { name: 'Search text or ID' });
    fireEvent.change(input, { target: { value: '0x0A' } });
    fireEvent.submit(input.closest('form')!);

    expect(await screen.findByText('Duplicate string ID 10 appears in several tables (STRINGS, DLSTRINGS).')).toBeTruthy();
    expect(host.LookupString).toHaveBeenCalledWith('Mod.esp', 'en', 10);
  });

  it('opens the plugin and applies the staged record edits with their bindings', async () => {
    const host = installHost();
    const openPlugin = installBackend();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    stageRecordEdit('0x800', 'Old name');
    stageRecordEdit('000800', 'Laser rifle');
    expect(host.ApplyStringEdits).not.toHaveBeenCalled();
    fireEvent.click(screen.getByRole('button', { name: 'Apply record edits' }));

    expect(await screen.findByText(/^Applied 1 record edit\(s\) to Mod.esp \(en\)\. String tables are written to disk immediately/)).toBeTruthy();
    expect(openPlugin).toHaveBeenCalledExactlyOnceWith('Mod.esp');
    expect(host.ApplyStringEdits).toHaveBeenCalledExactlyOnceWith('Mod.esp', 'en', [
      { recordPlugin: 'Mod.esp', localId: 0x800, subrecord: 'FULL', index: 0, text: 'Laser rifle' },
    ]);
    expect(screen.queryByRole('button', { name: 'Apply record edits' })).toBeNull();
  });

  it('keeps the staged record edits when the apply is refused', async () => {
    const host = installHost();
    installBackend();
    vi.mocked(host.ApplyStringEdits).mockRejectedValue(new Error('Close Fallout 4 first'));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    stageRecordEdit('800', 'Laser rifle');
    fireEvent.click(screen.getByRole('button', { name: 'Apply record edits' }));

    expect(await screen.findByText(/Could not apply record edits to Mod.esp: Close Fallout 4 first/)).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Apply record edits' })).toBeTruthy();
  });

  it('drops only the record edits the host updated or left unchanged and names the others', async () => {
    const host = installHost();
    installBackend();
    vi.mocked(host.ApplyStringEdits).mockResolvedValue(JSON.stringify({
      ok: true, applied: 3, results: [{ status: 'updated' }, { status: 'recordMissing' }, { status: 'unchanged' }],
    }));
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    stageRecordEdit('800', 'Laser rifle');
    stageRecordEdit('801', 'Plasma rifle');
    stageRecordEdit('802', 'Pipe rifle');
    fireEvent.click(screen.getByRole('button', { name: 'Apply record edits' }));

    expect(await screen.findByText(/Applied 2 record edit\(s\).*Not applied, still staged: 000801:Mod\.esp FULL\[0\] \(recordMissing\)\./)).toBeTruthy();
    expect(screen.getByText('Plasma rifle')).toBeTruthy();
    expect(screen.queryByText('Laser rifle')).toBeNull();
    expect(screen.queryByText('Pipe rifle')).toBeNull();
  });

  it('keeps record edit drafts apart per plugin and per loaded environment', async () => {
    installHost();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();
    const choose = (name: string) =>
      fireEvent.change(screen.getByRole('combobox', { name: 'Plugin' }), { target: { value: name } });

    stageRecordEdit('800', 'Laser rifle');
    await act(async () => { choose('Other.esp'); });
    expect(screen.queryByText('Laser rifle')).toBeNull();
    await act(async () => { choose('Mod.esp'); });
    expect(screen.getByText('Laser rifle')).toBeTruthy();

    await act(async () => { bumpPreviewGeneration(); });
    expect(screen.queryByText('Laser rifle')).toBeNull();
  });

  it('localizes the plugin once the user confirms', async () => {
    const host = installHost();
    const openPlugin = installBackend();
    render(<LocalizationPanel onClose={() => {}} />);
    await pickPlugin();

    fireEvent.click(screen.getByRole('button', { name: 'Localize plugin' }));

    expect(await screen.findByText(/^Localized 4 string\(s\) in Mod.esp/)).toBeTruthy();
    expect(openPlugin).toHaveBeenCalledExactlyOnceWith('Mod.esp');
    expect(host.LocalizePlugin).toHaveBeenCalledExactlyOnceWith('Mod.esp', 'en');
  });
});

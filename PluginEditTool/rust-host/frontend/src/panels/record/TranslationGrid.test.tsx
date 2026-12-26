import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { StringsHost, TranslationApplyRow, TranslationPage, TranslationRowData } from '../../core/backend';
import TranslationGrid from './TranslationGrid';
import {
  editsToRows, filterRows, importedEdits, mergeSuggestions, rowStatus, setEdit, type Edits,
} from './translationModel';

vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: vi.fn() }) }));

const row = (key: string, source: string, target: string, extra: Partial<TranslationRowData> = {}): TranslationRowData => ({
  key, formKey: '000800:Mod.esp', record: 'RACE', subrecord: 'FULL', index: 0, editorId: `Id${key}`,
  state: 'table', source, target, status: target ? 'translated' : 'untranslated', ...extra,
});

const pageJson = (rows: TranslationRowData[], localized = true, extra: Partial<TranslationPage> = {}) => JSON.stringify({
  plugin: 'Mod.esp', localized, sourceLanguage: 'en', targetLanguage: 'fr', total: rows.length, offset: 0, limit: 500,
  counts: { all: rows.length, translated: rows.filter(r => r.target).length, untranslated: rows.filter(r => !r.target).length },
  rows, ...extra,
} satisfies TranslationPage);

const applyJson = (extra: object = {}) => JSON.stringify({
  plugin: 'Mod.esp', mode: 'tables', dryRun: false, applied: 1, filled: 0, counts: { applied: 1 }, results: [], pending: true, ...extra,
});

const echo = (sent: string, status: string, refused: string[] = []) =>
  (JSON.parse(sent) as TranslationApplyRow[]).map(r => ({ ...r, status: refused.includes(r.key) ? 'conflict' : status }));

function host(rows: TranslationRowData[], localized = true) {
  const h: StringsHost = {
    ListStringTables: vi.fn(), GetStrings: vi.fn(), LookupString: vi.fn(), SetString: vi.fn(), AddString: vi.fn(),
    RemoveString: vi.fn(), ImportStrings: vi.fn(), ExportStrings: vi.fn(), LocalizePlugin: vi.fn(), ApplyStringEdits: vi.fn(),
    SaveStringTables: vi.fn(async () => '{"saved":[]}'),
    DiscardStringEdits: vi.fn(),
    TranslationCollect: vi.fn(async () => pageJson(rows, localized)),
    TranslationApply: vi.fn(async (_plugin: string, sent: string) => applyJson({ results: echo(sent, 'applied') })),
    TranslationDictionaryBuild: vi.fn(async () => '{"name":"en>fr"}'),
  };
  return h;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
  Reflect.deleteProperty(window, '__FO4IDE_HTTP_BRIDGE__');
});

const open = (h: StringsHost, onDirty = vi.fn()) =>
  render(<TranslationGrid strings={h} plugin="Mod.esp" language="fr" onDirty={onDirty} />);

describe('TranslationGrid', () => {
  it('lists source and target and filters to untranslated rows', async () => {
    const h = host([row('a', 'Hello', 'Bonjour'), row('b', 'World', '')]);
    open(h);
    await screen.findByText('Hello');
    expect(h.TranslationCollect).toHaveBeenCalledWith('Mod.esp', 'en', 'fr', '', 'all', 0, 500, '', '');

    fireEvent.change(screen.getByLabelText('Filter rows'), { target: { value: 'untranslated' } });
    expect(screen.queryByText('Hello')).toBeNull();
    expect(screen.getByText('World')).toBeTruthy();
  });

  it('applies edited targets, then saves the target string tables', async () => {
    const h = host([row('b', 'World', '')]);
    const onDirty = vi.fn();
    open(h, onDirty);
    await screen.findByText('World');

    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    expect(screen.getByRole('cell', { name: 'Changed' })).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    await waitFor(() => expect(h.TranslationApply).toHaveBeenCalledWith(
      'Mod.esp', JSON.stringify([{ key: 'b', source: 'World', target: 'Monde', status: '' }]), 'en', 'fr', true, false));

    const save = screen.getByRole('button', { name: 'Save' });
    await waitFor(() => expect((save as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(save);
    await waitFor(() => expect(h.SaveStringTables).toHaveBeenCalledWith('Mod.esp', 'fr'));
    await waitFor(() => expect(onDirty).toHaveBeenLastCalledWith(false));
  });

  it('saves an inline plugin through the plugin bridge', async () => {
    const h = host([row('b', 'World', '')], false);
    const SavePlugin = vi.fn(async () => 'saved');
    Object.assign(window, { chrome: { webview: { hostObjects: { backend: { SavePlugin } } } } });
    open(h);
    await screen.findByText('World');

    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    const save = screen.getByRole('button', { name: 'Save' });
    await waitFor(() => expect((save as HTMLButtonElement).disabled).toBe(false));
    fireEvent.click(save);
    await waitFor(() => expect(SavePlugin).toHaveBeenCalledWith('Mod.esp', ''));
    expect(h.SaveStringTables).not.toHaveBeenCalled();
  });

  it('builds the dictionary of a localized plugin before suggesting', async () => {
    const h = host([row('b', 'World', '')]);
    vi.mocked(h.TranslationCollect)
      .mockResolvedValueOnce(pageJson([row('b', 'World', '')]))
      .mockResolvedValueOnce(pageJson([row('b', 'World', '', { suggestion: 'Monde' })]));
    open(h);
    await screen.findByText('World');

    fireEvent.click(screen.getByRole('button', { name: 'Suggest from dictionary' }));
    await waitFor(() => expect((screen.getByLabelText('Target for b') as HTMLTextAreaElement).value).toBe('Monde'));
    expect(h.TranslationDictionaryBuild).toHaveBeenCalledWith('Mod.esp', 'en', 'fr', '', 0, 1);
    expect(h.TranslationCollect).toHaveBeenLastCalledWith('Mod.esp', 'en', 'fr', '', 'all', 0, 500, 'en>fr', '');
  });

  it('fills blank targets of a plain plugin from an existing dictionary', async () => {
    const h = host([row('b', 'World', '')], false);
    vi.mocked(h.TranslationCollect)
      .mockResolvedValueOnce(pageJson([row('b', 'World', '')], false, { hasDictionary: true }))
      .mockResolvedValueOnce(pageJson([row('b', 'World', '', { suggestion: 'Monde' })], false, { hasDictionary: true }));
    open(h);
    await screen.findByText('World');

    fireEvent.click(screen.getByRole('button', { name: 'Suggest from dictionary' }));
    await waitFor(() => expect((screen.getByLabelText('Target for b') as HTMLTextAreaElement).value).toBe('Monde'));
    expect(h.TranslationDictionaryBuild).not.toHaveBeenCalled();
    expect(h.TranslationCollect).toHaveBeenLastCalledWith('Mod.esp', 'en', 'fr', '', 'all', 0, 500, 'en>fr', '');
  });

  it('disables suggestions for a plain plugin without a dictionary', async () => {
    open(host([row('b', 'World', '')], false));
    await screen.findByText('World');
    const suggest = screen.getByRole('button', { name: 'Suggest from dictionary' }) as HTMLButtonElement;
    expect(suggest.disabled).toBe(true);
  });

  it('offers Save and reports dirty for tables that are already unsaved', async () => {
    const h = host([row('b', 'World', '')]);
    vi.mocked(h.TranslationCollect).mockResolvedValue(pageJson([row('b', 'World', '')], true, { pending: true }));
    const onDirty = vi.fn();
    open(h, onDirty);
    await screen.findByText('World');
    expect((screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement).disabled).toBe(false);
    await waitFor(() => expect(onDirty).toHaveBeenLastCalledWith(true));
  });

  it('keeps the languages while a Save is pending and drops it on a plugin switch', async () => {
    const h = host([row('b', 'World', '')], false);
    const onDirty = vi.fn();
    const view = open(h, onDirty);
    await screen.findByText('World');
    const save = () => screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement;
    const source = () => screen.getByLabelText('Source language') as HTMLSelectElement;
    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    await waitFor(() => expect(save().disabled).toBe(false));
    expect(source().disabled).toBe(true);

    view.rerender(<TranslationGrid strings={h} plugin="Other.esp" language="fr" onDirty={onDirty} />);
    await waitFor(() => expect(source().disabled).toBe(false));
    expect(save().disabled).toBe(true);
    expect(onDirty).toHaveBeenLastCalledWith(false);
  });

  it('previews without clearing the edits', async () => {
    const h = host([row('b', 'World', '')]);
    open(h);
    await screen.findByText('World');
    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Preview' }));

    await waitFor(() => expect(h.TranslationApply).toHaveBeenCalledWith('Mod.esp', expect.any(String), 'en', 'fr', true, true));
    expect((screen.getByLabelText('Target for b') as HTMLTextAreaElement).value).toBe('Monde');
  });

  it('locks the target language after Apply so Save publishes the applied language', async () => {
    const h = host([row('b', 'World', '')]);
    open(h);
    await screen.findByText('World');
    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    await waitFor(() => expect((screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement).disabled).toBe(false));
    expect((screen.getByLabelText('Target language') as HTMLSelectElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Save' }));
    await waitFor(() => expect(h.SaveStringTables).toHaveBeenCalledWith('Mod.esp', 'fr'));
  });

  it('keeps an edit typed while Apply is in flight', async () => {
    const h = host([row('a', 'Hi', ''), row('b', 'World', '')]);
    let release: (v: string) => void = () => {};
    vi.mocked(h.TranslationApply).mockImplementation(() => new Promise<string>(res => { release = res; }));
    open(h);
    await screen.findByText('World');
    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    fireEvent.change(screen.getByLabelText('Target for a'), { target: { value: 'Salut' } });
    release(applyJson({ results: [{ key: 'b', source: 'World', target: 'Monde', status: 'applied' }] }));
    await waitFor(() => expect((screen.getByLabelText('Target for a') as HTMLTextAreaElement).value).toBe('Salut'));
    expect(screen.getByText('1 unapplied edits')).toBeTruthy();
  });

  it('keeps edits the host refused and stays unsaved after a no-op Apply', async () => {
    const h = host([row('a', 'Hi', ''), row('b', 'World', '')]);
    vi.mocked(h.TranslationApply)
      .mockImplementationOnce(async (_p, sent) => applyJson({ results: echo(sent, 'applied', ['a']) }))
      .mockImplementationOnce(async (_p, sent) =>
        applyJson({ applied: 0, counts: { conflict: 1 }, results: echo(sent, 'applied', ['a']), pending: undefined }));
    open(h);
    await screen.findByText('World');
    fireEvent.change(screen.getByLabelText('Target for a'), { target: { value: 'Salut' } });
    fireEvent.change(screen.getByLabelText('Target for b'), { target: { value: 'Monde' } });
    fireEvent.click(screen.getByRole('button', { name: 'Apply' }));
    await screen.findByText(/1 edits were not applied and are kept/);
    expect((screen.getByLabelText('Target for a') as HTMLTextAreaElement).value).toBe('Salut');
    expect(screen.getByText('1 unapplied edits')).toBeTruthy();

    const apply = screen.getByRole('button', { name: 'Apply' }) as HTMLButtonElement;
    await waitFor(() => expect(apply.disabled).toBe(false));
    fireEvent.click(apply);
    await screen.findByText(/1 conflict/);
    fireEvent.change(screen.getByLabelText('Target for a'), { target: { value: '' } });
    await waitFor(() => expect((screen.getByRole('button', { name: 'Save' }) as HTMLButtonElement).disabled).toBe(false));
    expect(h.TranslationApply).toHaveBeenCalledTimes(2);
    expect(screen.getByText('Unsaved string tables')).toBeTruthy();
  });

  it('ignores a stale collect that finishes after a newer one', async () => {
    const h = host([row('b', 'World', '')]);
    let releaseFirst: (v: string) => void = () => {};
    vi.mocked(h.TranslationCollect)
      .mockImplementationOnce(() => new Promise<string>(res => { releaseFirst = res; }))
      .mockResolvedValueOnce(pageJson([row('n', 'New', '')]));
    const { rerender } = render(<TranslationGrid strings={h} plugin="Mod.esp" language="fr" onDirty={vi.fn()} />);
    rerender(<TranslationGrid strings={h} plugin="Other.esp" language="fr" onDirty={vi.fn()} />);
    await screen.findByText('New');
    releaseFirst(pageJson([row('b', 'World', '')]));
    await Promise.resolve();
    expect(screen.queryByText('World')).toBeNull();
    expect(screen.getByText('New')).toBeTruthy();
  });

  it('shows a host failure instead of rows', async () => {
    const h = host([]);
    vi.mocked(h.TranslationCollect).mockRejectedValue(new Error('PluginNotLoaded'));
    open(h);
    expect(await screen.findByText(/PluginNotLoaded/)).toBeTruthy();
  });

  it('shows the host message when dictionary suggestions are refused', async () => {
    const h = host([row('b', 'World', '')], false);
    vi.mocked(h.TranslationCollect)
      .mockResolvedValueOnce(pageJson([row('b', 'World', '')], false, { hasDictionary: true }))
      .mockRejectedValue(new Error('TranslationDictionaryMissing: No dictionary named en>fr'));
    open(h);
    await screen.findByText('World');
    fireEvent.click(screen.getByRole('button', { name: 'Suggest from dictionary' }));
    expect(await screen.findByText(/TranslationDictionaryMissing: No dictionary/)).toBeTruthy();
  });
});

const modelRow = (key: string, source: string, target: string, extra: Partial<TranslationRowData> = {}): TranslationRowData => ({
  key, formKey: '000800:Mod.esp', record: 'RACE', subrecord: 'FULL', index: 0, editorId: 'Race',
  state: 'inline', source, target, status: target ? 'translated' : 'untranslated', ...extra,
});

const modelRows = [
  modelRow('a', 'Hello', 'Bonjour'),
  modelRow('b', 'World', ''),
  modelRow('c', 'Same', 'Same'),
];

describe('translationModel', () => {
  it('counts a blank or source-identical target as untranslated', () => {
    expect(modelRows.map(r => rowStatus(r, {}))).toEqual(['translated', 'untranslated', 'untranslated']);
  });

  it('marks a row changed only while its edit differs from the loaded target', () => {
    let edits: Edits = setEdit({}, modelRows[1], 'Monde');
    expect(rowStatus(modelRows[1], edits)).toBe('changed');
    edits = setEdit(edits, modelRows[1], '');
    expect(edits).toEqual({});
  });

  it('filters by status and searches source, target and editor ID', () => {
    const edits = setEdit({}, modelRows[1], 'Monde');
    expect(filterRows(modelRows, edits, 'all', '').length).toBe(3);
    expect(filterRows(modelRows, edits, 'untranslated', '').map(r => r.key)).toEqual(['c']);
    expect(filterRows(modelRows, edits, 'changed', '').map(r => r.key)).toEqual(['b']);
    expect(filterRows(modelRows, edits, 'all', 'monde').map(r => r.key)).toEqual(['b']);
    expect(filterRows(modelRows, edits, 'all', ' RACE').length).toBe(3);
  });

  it('fills only blank targets from suggestions and keeps a typed edit', () => {
    const suggested = [
      modelRow('a', 'Hello', 'Bonjour', { suggestion: 'Salut' }),
      modelRow('b', 'World', '', { suggestion: 'Monde' }),
      modelRow('d', 'Typed', '', { suggestion: 'Auto' }),
    ];
    const typed = setEdit({}, suggested[2], 'Mine');
    const merged = mergeSuggestions(suggested, typed);
    expect(merged.b.target).toBe('Monde');
    expect(merged.a).toBeUndefined();
    expect(merged.d.target).toBe('Mine');
  });

  it('builds apply rows from non-blank edits and imports only applicable results', () => {
    const edits = setEdit(setEdit({}, modelRows[1], 'Monde'), modelRows[0], '   ');
    expect(editsToRows(edits)).toEqual([{ key: 'b', source: 'World', target: 'Monde', status: '' }]);
    const imported = importedEdits([
      { key: 'x', source: 'X', target: 'Y', status: 'applied' },
      { key: 'z', source: 'Z', target: 'W', status: 'stale' },
    ], {});
    expect(Object.keys(imported)).toEqual(['x']);
  });
});

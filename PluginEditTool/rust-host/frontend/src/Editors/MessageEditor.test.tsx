import { act, cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import MessageEditor from './MessageEditor';
import { matrixJson, stubRecordBackend, type RowSpec } from './record/recordTestHarness';
import { LINK_TARGETS } from './record/linkTargets';
import { OTHER_SECTION, placeFields } from './record/recordModel';
import { loadSchema } from './record/schemaFixture';
import { SPELL_CHECK_KEY, setSpellCheckEnabled } from './spellCheck';
import { parseBookText } from './text/bookMarkup';
import { TEXT_LAYOUTS, TEXT_TYPES } from './text/textData';

const CREATED = '000B00:Patch.esp';
const NOUNS: Record<string, string> = { MESG: 'message', BOOK: 'book', NOTE: 'holotape', TERM: 'terminal' };

let rows: Record<string, string | RowSpec> = {};

function install(extra: Record<string, unknown> = {}) {
  return stubRecordBackend({
    CreateRecord: vi.fn(async () => JSON.stringify({ formKey: CREATED })),
    GetConflictMatrix: async () => {
      const kind = (document.querySelector('select[aria-label="Record kind"]') as HTMLSelectElement).value;
      return matrixJson(kind, CREATED, 'Patch.esp', 'NewText', rows);
    },
    ...extra,
  });
}

async function createOne(kind: string) {
  render(<MessageEditor onBack={() => undefined} />);
  fireEvent.change(screen.getByLabelText('Record kind'), { target: { value: kind } });
  const noun = NOUNS[kind];
  fireEvent.change(screen.getByLabelText(`New ${noun} editor ID`), { target: { value: 'NewText' } });
  await waitFor(() => expect((screen.getByLabelText(`Create ${noun} in plugin`) as HTMLSelectElement).value).toBe('Patch.esp'));
  fireEvent.click(screen.getByRole('button', { name: `New ${noun}` }));
  await screen.findByText(/Editing NewText/);
}

const TERMINAL = {
  localized: false, header: null, welcome: { text: 'Welcome' },
  body: [{ text: { text: 'First' }, conditions: 1 }, { text: { text: 'Second' }, conditions: 0 }],
  items: [{ text: { text: 'Read log' }, response: null, display: { text: 'Log' }, type: 8, id: 1, image: '', submenu: null, conditions: 2 }],
};

const MESSAGE = { Full: 'Hello', Description: 'Pick one', Flags: '1', DisplayTime: '2', 'ButtonText[0]': 'Yes', 'ButtonText[1]': 'No' };

afterEach(() => {
  cleanup();
  setSpellCheckEnabled(true);
});

describe('MessageEditor', () => {
  it('previews a message box with its title, text and buttons and writes the text with SetField', async () => {
    rows = MESSAGE;
    const backend = install();
    await createOne('MESG');
    expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'MESG', { schema: true, editorId: 'NewText' });
    fireEvent.click(screen.getByRole('tab', { name: 'Text' }));
    const preview = within(screen.getByRole('group', { name: 'Message box preview' }));
    expect(preview.getByText('Hello')).toBeTruthy();
    expect(preview.getByText('Pick one')).toBeTruthy();
    expect(preview.getByText('No')).toBeTruthy();
    const text = screen.getByLabelText('Message text') as HTMLTextAreaElement;
    expect(text.tagName).toBe('TEXTAREA');
    fireEvent.change(text, { target: { value: 'Pick two' } });
    fireEvent.blur(text);
    await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', CREATED, 'MESG\\Description', 'Pick two'));
  });

  it('shows a notification preview when the message box flag is off', async () => {
    rows = { ...MESSAGE, Flags: '0' };
    install();
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Text' }));
    expect(screen.getByRole('group', { name: 'Notification preview' })).toBeTruthy();
    expect(screen.getByText('Shown in the corner for 2 seconds.')).toBeTruthy();
  });

  it('adds a button by rewriting the list and puts back the conditions of the buttons that stay', async () => {
    rows = MESSAGE;
    const conditions = ['[{"function":"GetIsID"}]', '[]'];
    const backend = install({
      GetConditionsAt: vi.fn(async (_p: string, _r: string, path: string) => conditions[Number(/\[(\d+)\]/.exec(path)![1])]),
      SetConditionsAt: vi.fn(async () => 'ok'),
      SetMessageButtons: vi.fn(async () => 'ok'),
    });
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Buttons' }));
    fireEvent.change(screen.getByLabelText('New button text'), { target: { value: 'Maybe' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add button' }));
    await waitFor(() => expect(backend.SetMessageButtons).toHaveBeenCalledWith('Patch.esp', CREATED, '["Yes","No","Maybe"]'));
    expect(backend.GetConditionsAt.mock.invocationCallOrder[1]).toBeLessThan(backend.SetMessageButtons.mock.invocationCallOrder[0]);
    expect(backend.SetConditionsAt).toHaveBeenCalledTimes(1);
    expect(backend.SetConditionsAt).toHaveBeenCalledWith('Patch.esp', CREATED, 'Menu Buttons[0].Conditions', conditions[0]);
  });

  it('removes a button and moves the conditions of a later button to its new place', async () => {
    rows = MESSAGE;
    const conditions = ['[]', '[{"function":"GetStage"}]'];
    const backend = install({
      GetConditionsAt: vi.fn(async (_p: string, _r: string, path: string) => conditions[Number(/\[(\d+)\]/.exec(path)![1])]),
      SetConditionsAt: vi.fn(async () => 'ok'),
      SetMessageButtons: vi.fn(async () => 'ok'),
    });
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Buttons' }));
    fireEvent.click(screen.getByRole('button', { name: 'Remove button 1' }));
    await waitFor(() => expect(backend.SetMessageButtons).toHaveBeenCalledWith('Patch.esp', CREATED, '["No"]'));
    expect(backend.SetConditionsAt).toHaveBeenCalledWith('Patch.esp', CREATED, 'Menu Buttons[0].Conditions', conditions[1]);
  });

  it('says which button lost its conditions when putting them back fails', async () => {
    rows = MESSAGE;
    const backend = install({
      GetConditionsAt: vi.fn(async () => '[{"function":"GetStage"}]'),
      SetConditionsAt: vi.fn(async (_p: string, _r: string, path: string) => {
        if (path.includes('[1]')) throw new Error('write refused');
        return 'ok';
      }),
      SetMessageButtons: vi.fn(async () => 'ok'),
    });
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Buttons' }));
    fireEvent.change(screen.getByLabelText('New button text'), { target: { value: 'Maybe' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add button' }));
    expect(await screen.findByText(/conditions of button 2 could not be put back/)).toBeTruthy();
    expect(backend.SetConditionsAt).toHaveBeenCalledTimes(2);
  });

  it('warns that changing the buttons of a notification turns on the message box flag', async () => {
    rows = { ...MESSAGE, Flags: '0' };
    install();
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Buttons' }));
    expect(screen.getByText(/also turns on the Message Box flag/)).toBeTruthy();
  });

  it('refuses to rewrite the buttons when a button\'s conditions cannot be read', async () => {
    rows = MESSAGE;
    const backend = install({
      GetConditionsAt: vi.fn(async () => 'not json'),
      SetMessageButtons: vi.fn(async () => 'ok'),
    });
    await createOne('MESG');
    fireEvent.click(screen.getByRole('tab', { name: 'Buttons' }));
    fireEvent.click(screen.getByRole('button', { name: 'Remove button 2' }));
    await waitFor(() => expect(backend.GetConditionsAt).toHaveBeenCalled());
    expect(backend.SetMessageButtons).not.toHaveBeenCalled();
  });

  it('draws book tags as elements, splits pages and never runs markup it does not know', async () => {
    rows = { BookText: '<p align="center"><b>Title</b></p><script>alert(1)</script>[pagebreak]<font color="#ff0000" size="20">Red</font>', TextOffsetX: '0' };
    install();
    await createOne('BOOK');
    fireEvent.click(screen.getByRole('tab', { name: 'Book text' }));
    const preview = screen.getByRole('group', { name: 'Book preview' });
    expect(within(preview).getAllByRole('region').length).toBe(2);
    expect(within(preview).getByText('Title').tagName).toBe('STRONG');
    expect((within(preview).getByText('Red') as HTMLElement).style.color).toBe('rgb(255, 0, 0)');
    expect(preview.querySelector('script')).toBeNull();
    expect(within(preview).getByText(/Tags the game does not draw: <script>/)).toBeTruthy();
  });

  it('shows only the holotape target that matches its type', async () => {
    rows = { Type: '1', VoiceTarget: { value: 'NULL', ref: true } };
    install();
    await createOne('NOTE');
    fireEvent.click(screen.getByRole('tab', { name: 'Holotape' }));
    expect(screen.getByRole('button', { name: 'Choose Scene' })).toBeTruthy();
    expect(screen.queryByRole('button', { name: 'Choose Sound' })).toBeNull();
  });

  it('reads a terminal and moves a body text with its conditions while keeping the other rows as they are', async () => {
    rows = {};
    const backend = install({
      GetTerminalEntries: vi.fn(async () => JSON.stringify(TERMINAL)),
      SetTerminalEntries: vi.fn(async () => 'ok'),
    });
    await createOne('TERM');
    fireEvent.click(screen.getByRole('tab', { name: 'Screen text' }));
    const preview = within(await screen.findByRole('group', { name: 'Terminal preview' }));
    expect(preview.getByText('First')).toBeTruthy();
    expect(preview.getByText('> Read log')).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Conditions of body text 1' }).textContent).toBe('Conditions (1)');
    fireEvent.click(screen.getByRole('button', { name: 'Move body text 2 up' }));
    await waitFor(() => expect(backend.SetTerminalEntries).toHaveBeenCalled());
    const [plugin, record, json] = backend.SetTerminalEntries.mock.calls[0] as [string, string, string];
    expect([plugin, record]).toEqual(['Patch.esp', CREATED]);
    const sent = JSON.parse(json);
    expect(sent.body).toEqual([{ text: { text: 'Second' }, from: 1 }, { text: { text: 'First' }, from: 0 }]);
    expect(sent.welcome).toEqual({ text: 'Welcome' });
    expect(sent.header).toBeNull();
    expect(sent.items).toEqual([{ text: { text: 'Read log' }, response: null, display: { text: 'Log' }, type: 8, id: 1, image: '',
      submenu: null, from: 0 }]);
  });

  it('locks the terminal rows while a write is in flight so a second action cannot send a stale list', async () => {
    rows = {};
    let release: () => void = () => undefined;
    const backend = install({
      GetTerminalEntries: vi.fn(async () => JSON.stringify(TERMINAL)),
      SetTerminalEntries: vi.fn(() => new Promise<string>(resolve => { release = () => resolve('ok'); })),
    });
    await createOne('TERM');
    fireEvent.click(screen.getByRole('tab', { name: 'Screen text' }));
    await screen.findByRole('group', { name: 'Terminal preview' });
    fireEvent.click(screen.getByRole('button', { name: 'Move body text 2 up' }));
    await waitFor(() => expect(backend.SetTerminalEntries).toHaveBeenCalledTimes(1));
    expect((screen.getByRole('button', { name: 'Remove body text 1' }) as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByLabelText('Body text 1') as HTMLTextAreaElement).disabled).toBe(true);
    fireEvent.click(screen.getByRole('button', { name: 'Remove body text 1' }));
    await act(async () => { release(); });
    await waitFor(() => expect((screen.getByRole('button', { name: 'Remove body text 1' }) as HTMLButtonElement).disabled).toBe(false));
    expect(backend.SetTerminalEntries).toHaveBeenCalledTimes(1);
  });

  it('adds a terminal menu item and keeps the string ids of rows it did not change in a localized plugin', async () => {
    rows = {};
    const localized = {
      localized: true, header: null, welcome: { id: 50, text: 'Hi' },
      body: [{ text: { id: 60, text: 'Body' }, conditions: 0 }],
      items: [{ text: { id: 61, text: 'Open' }, response: null, display: null, type: 4, id: 1, image: '', submenu: '000801:Patch.esp', conditions: 1 }],
    };
    const backend = install({
      GetTerminalEntries: vi.fn(async () => JSON.stringify(localized)),
      SetTerminalEntries: vi.fn(async () => 'ok'),
    });
    await createOne('TERM');
    fireEvent.click(screen.getByRole('tab', { name: 'Menu items' }));
    expect(await screen.findByLabelText('Menu item 1 submenu')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('New menu item text'), { target: { value: 'Read' } });
    fireEvent.click(screen.getByRole('button', { name: 'Add menu item' }));
    await waitFor(() => expect(backend.SetTerminalEntries).toHaveBeenCalled());
    const sent = JSON.parse((backend.SetTerminalEntries.mock.calls[0] as string[])[2]);
    expect(sent.welcome).toEqual({ id: 50 });
    expect(sent.body).toEqual([{ text: { id: 60 }, from: 0 }]);
    expect(sent.items[0]).toMatchObject({ text: { id: 61 }, type: 4, submenu: '000801:Patch.esp', from: 0 });
    expect(sent.items[1]).toEqual({ text: { text: 'Read' }, response: null, display: null, type: 8, id: 2, image: '', submenu: null });
  });

  it('writes a terminal menu item fragment without a kmyQuest and lists bound and orphaned fragments', async () => {
    rows = {};
    const entries = {
      ...TERMINAL,
      items: [...TERMINAL.items, { ...TERMINAL.items[0], text: { text: 'Unlock' }, id: 3, conditions: 0 }],
      fragmentScript: 'TERM_Co', fragments: [{ id: 1, script: 'TERM_Co', function: 'Fragment_Terminal_01' },
        { id: 7, script: 'TERM_Co', function: 'Fragment_Terminal_07' }],
    };
    const backend = install({
      GetTerminalEntries: vi.fn(async () => JSON.stringify(entries)),
      SetTerminalFragmentCode: vi.fn(async () => ({ script: 'TERM_Co', function: 'Fragment_Terminal_03', source: 'a', pex: 'b' })),
    });
    await createOne('TERM');
    fireEvent.click(screen.getByRole('tab', { name: 'Fragments' }));
    const list = within(await screen.findByRole('list', { name: 'Attached fragments' }));
    expect(list.getByText('Item 1 (ID 1): Read log: TERM_Co · Fragment_Terminal_01')).toBeTruthy();
    expect(list.getByText('Item ID 7 (no longer on the menu): TERM_Co · Fragment_Terminal_07')).toBeTruthy();
    expect(screen.queryByLabelText('Fragment kmyQuest type')).toBeNull();
    expect((screen.getByLabelText('Fragment script name') as HTMLInputElement).value).toBe('TERM_Co');
    fireEvent.change(screen.getByLabelText('Fragment'), { target: { value: '3' } });
    expect(screen.getByText('This adds Fragment_Terminal_03 to the terminal.')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('Fragment output folder'), { target: { value: 'C:/out' } });
    fireEvent.change(screen.getByLabelText('Fragment imports folder'), { target: { value: 'C:/imports' } });
    fireEvent.change(screen.getByLabelText('Fragment code'), { target: { value: 'akTerminalRef.Lock(false)' } });
    fireEvent.click(screen.getByRole('button', { name: 'Write fragment' }));
    await waitFor(() => expect(backend.SetTerminalFragmentCode).toHaveBeenCalled());
    expect(backend.SetTerminalFragmentCode.mock.calls[0]).toEqual(
      ['Patch.esp', CREATED, 3, 'TERM_Co', 'C:/out', 'C:/imports', 'akTerminalRef.Lock(false)']);
    expect(await screen.findByText('Wrote Fragment_Terminal_03 in script TERM_Co. Save the plugin to keep the change.')).toBeTruthy();
  });

  it('lists the holotapes a terminal holds and adds and removes a holotape row', async () => {
    rows = {
      'Holotape\\Count': '2', 'Holotape[0]': { value: '000C01:Patch.esp', ref: true }, 'HolotapeCount[0]': '1',
      'Holotape[1]': { value: '000C02:Patch.esp', ref: true }, 'HolotapeCount[1]': '2',
    };
    const backend = install({
      GetTerminalEntries: vi.fn(async () => JSON.stringify(TERMINAL)),
      AddElement: vi.fn(async () => 'ok'),
      RemoveElement: vi.fn(async () => 'ok'),
    });
    await createOne('TERM');
    fireEvent.click(screen.getByRole('tab', { name: 'Holotapes' }));
    const second = within(screen.getByRole('group', { name: 'Holotape 2' }));
    expect((second.getByLabelText('Holotape 2 count') as HTMLInputElement).value).toBe('2');
    fireEvent.click(screen.getByRole('button', { name: 'Add holotape' }));
    await waitFor(() => expect(backend.AddElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'TERM\\Holotapes', 'Element'));
    fireEvent.click(screen.getByRole('button', { name: 'Remove holotape 1' }));
    await waitFor(() => expect(backend.RemoveElement).toHaveBeenCalledWith('Patch.esp', CREATED, 'TERM\\Holotapes[0]'));
  });

  it('turns the spell check attribute off and stores the choice', async () => {
    rows = MESSAGE;
    install();
    await createOne('MESG');
    expect(screen.getByLabelText('Title').getAttribute('spellcheck')).toBe('true');
    act(() => setSpellCheckEnabled(false));
    await waitFor(() => expect(screen.getByLabelText('Title').getAttribute('spellcheck')).toBe('false'));
    expect(localStorage.getItem(SPELL_CHECK_KEY)).toBe('off');
  });
});

describe('text records', () => {
  it('book markup keeps only safe colours and records unknown tags once', () => {
    const doc = parseBookText('<font color="javascript:x">a</font><blink>b</blink><blink>c</blink> &lt;i&gt;');
    expect(doc.unknownTags).toEqual(['blink']);
    const font = doc.nodes[0];
    expect(font.kind === 'element' && font.color).toBeUndefined();
    expect(doc.nodes.some(node => node.kind === 'text' && node.text.includes('<i>'))).toBe(true);
  });

  it.each(TEXT_TYPES)('%s places every schema field and names only schema fields in hints', async type => {
    const schema = (await loadSchema([type])).get(type)!;
    expect(placeFields(schema.bases, TEXT_LAYOUTS[type].sections).get(OTHER_SECTION)).toEqual([]);
    const known = new Set([...schema.bases, 'Full']);
    expect(Object.keys(TEXT_LAYOUTS[type].hints).filter(base => !known.has(base))).toEqual([]);
  });

  it('link target table agrees with the schema', async () => {
    const schema = await loadSchema(TEXT_TYPES);
    for (const type of TEXT_TYPES) {
      for (const [base, targets] of schema.get(type)!.targets) {
        expect(LINK_TARGETS[type]?.[base], `${type}\\${base}`).toBe(targets.length <= 6 ? targets.join(',') : undefined);
      }
    }
  });
});

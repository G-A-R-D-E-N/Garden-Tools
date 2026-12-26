import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { setAppLanguage } from '../i18n';
import HelpModal from '../shell/HelpModal';
import Assistant from './Assistant';
import AssistantSettings from './AssistantSettings';
import { HELP_TOPICS } from './helpTopics';
import { buildKnowledge, getKnowledge } from './knowledge';
import { setOpenRecordContext } from './openRecordContext';
import { buildAskRequest } from './provider';
import { searchPassages, tokenize, type Passage } from './search';

vi.mock('./knowledge', async importOriginal => {
  const actual = await importOriginal<typeof import('./knowledge')>();
  const knowledge = actual.buildKnowledge([
    { id: '01-previs', title: 'Previs basics', summary: 'Previs', body: 'Precombined meshes break when you move a static reference. Run the Previs tab audit.' },
  ]);
  return { ...actual, getKnowledge: () => knowledge };
});

type Host = { GetStatus: ReturnType<typeof vi.fn>; Ask: ReturnType<typeof vi.fn> };

function stubHost(status: object, ask?: object): Host {
  const host: Host = {
    GetStatus: vi.fn(async () => JSON.stringify(status)),
    Ask: vi.fn(async () => JSON.stringify(ask ?? { configured: true, answer: 'AI says hi', provider: 'anthropic' })),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { assistant: host } } });
  return host;
}

beforeEach(() => {
  localStorage.clear();
  setAppLanguage('en');
  localStorage.clear();
  setOpenRecordContext(null);
  window.location.hash = '#/main';
});

afterEach(() => {
  cleanup();
  vi.unstubAllGlobals();
});

describe('Assistant chat', () => {
  it('shows a keyboard reachable helper button and opens and minimises the chat', () => {
    vi.stubGlobal('chrome', undefined);
    render(<Assistant />);
    const robot = screen.getByRole('button', { name: 'Ask the helper' });
    expect(robot.tagName).toBe('BUTTON');
    // Regression: the button and chat header fall back to an emoji robot instead of the app's own mark.
    expect(robot.querySelector('svg.assistant-mark')).not.toBeNull();
    expect(robot.textContent).toBe('');
    expect(robot.getAttribute('aria-expanded')).toBe('false');
    fireEvent.click(robot);
    expect(screen.getByRole('dialog', { name: 'FO4IDE helper' })).toBeTruthy();
    expect(screen.getByRole('button', { name: 'Minimise the helper', expanded: true })).toBeTruthy();
    fireEvent.keyDown(screen.getByRole('dialog'), { key: 'Escape' });
    expect(screen.queryByRole('dialog')).toBeNull();
  });

  it('answers offline from the knowledge base with an Open lesson link and a settings hint', async () => {
    stubHost({ configured: false, provider: 'none', model: '', hint: 'Add a key in Settings > AI Provider.' });
    const onLesson = vi.fn();
    window.addEventListener('fo4:open-lesson', onLesson);
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    await waitFor(() => expect(screen.getByRole('textbox')).toBeTruthy());
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'why did my edit break previs' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('Here is what I found in the built-in help.')).toBeTruthy());
    expect(screen.getByText('Add a key in Settings > AI Provider.')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Open lesson: Previs basics' }));
    expect(onLesson).toHaveBeenCalledTimes(1);
    expect((onLesson.mock.calls[0][0] as CustomEvent).detail).toEqual({ id: '01-previs' });
    window.removeEventListener('fo4:open-lesson', onLesson);
  });

  it('says so when nothing matches and clears the conversation', async () => {
    stubHost({ configured: false, provider: 'none', model: '', hint: '' });
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'quantum entanglement' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText(/could not find anything about that/)).toBeTruthy());
    fireEvent.click(screen.getByRole('button', { name: 'Clear the conversation' }));
    expect(screen.queryByText(/could not find anything about that/)).toBeNull();
  });

  it('can be hidden from the chat window and stays hidden until Settings turns it back on', () => {
    vi.stubGlobal('chrome', undefined);
    render(<><Assistant /><AssistantSettings /></>);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.click(screen.getByRole('button', { name: 'Hide the helper' }));
    expect(screen.queryByRole('button', { name: 'Ask the helper' })).toBeNull();
    expect(localStorage.getItem('assistant.visible')).toBe('0');
    const showToggle = screen.getByLabelText('Show the helper in the corner') as HTMLInputElement;
    expect(showToggle.checked).toBe(false);
    fireEvent.click(showToggle);
    expect(screen.getByRole('button', { name: 'Ask the helper' })).toBeTruthy();
  });

  it('is visible and uses the AI provider by default, and is hidden in popout windows', () => {
    vi.stubGlobal('chrome', undefined);
    const { unmount } = render(<AssistantSettings />);
    expect((screen.getByLabelText('Show the helper in the corner') as HTMLInputElement).checked).toBe(true);
    expect((screen.getByLabelText('Use my AI provider for helper answers when I have added one') as HTMLInputElement).checked).toBe(true);
    unmount();
    window.location.hash = '#/popout/cell-window-1';
    render(<Assistant />);
    expect(screen.queryByRole('button', { name: 'Ask the helper' })).toBeNull();
  });
});

describe('Assistant AI provider path', () => {
  it('asks the provider with grounding passages and no key or record unless the checkbox is ticked', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'claude-sonnet-4-6', hint: '' });
    setOpenRecordContext({ title: 'Iron Sword', formKey: '012345:Fallout4.esm' });
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    await waitFor(() => expect(screen.getByLabelText(/Share the open record/)).toBeTruthy());
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'why did my edit break previs' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('AI says hi')).toBeTruthy());

    const sent = JSON.parse(host.Ask.mock.calls[0][0] as string) as Record<string, unknown>;
    expect(Object.keys(sent).sort()).toEqual(['passages', 'question']);
    expect(sent.passages).not.toEqual([]);
    expect(host.Ask.mock.calls[0][0]).not.toMatch(/api.?key|secret|token/i);

    fireEvent.click(screen.getByLabelText(/Share the open record/));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(host.Ask).toHaveBeenCalledTimes(2));
    expect((JSON.parse(host.Ask.mock.calls[1][0] as string) as { context: string }).context).toBe('Iron Sword [012345:Fallout4.esm]');
    expect((screen.getByLabelText(/Share the open record/) as HTMLInputElement).checked).toBe(false);
  });

  it('skips the provider when the user turned it off and falls back to the offline answer on a provider error', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'm', hint: '' }, { configured: true, error: 'anthropic returned HTTP 401: invalid' });
    localStorage.setItem('assistant.useAi', '0');
    const { unmount } = render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('Here is what I found in the built-in help.')).toBeTruthy());
    expect(host.Ask).not.toHaveBeenCalled();
    unmount();

    localStorage.setItem('assistant.useAi', '1');
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText(/could not answer \(anthropic returned HTTP 401: invalid\)/)).toBeTruthy());
  });
});

describe('Assistant offline-first behaviour', () => {
  it('shows the offline answer at once and appends the AI answer when it arrives', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'm', hint: '' });
    let release: (value: string) => void = () => {};
    host.Ask.mockImplementation(() => new Promise<string>(resolve => { release = resolve; }));
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('Thinking…')).toBeTruthy());
    expect(screen.getByText('Here is what I found in the built-in help.')).toBeTruthy();
    release(JSON.stringify({ configured: true, provider: 'anthropic', answer: 'Late AI answer' }));
    await waitFor(() => expect(screen.getByText('Late AI answer')).toBeTruthy());
    expect(screen.getByText('Here is what I found in the built-in help.')).toBeTruthy();
  });

  it('sends one request when the form is submitted twice before the status check returns', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'm', hint: '' });
    const releases: Array<(value: string) => void> = [];
    host.GetStatus.mockImplementation(() => new Promise<string>(resolve => { releases.push(resolve); }));
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    const form = screen.getByRole('textbox').closest('form') as HTMLFormElement;
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.submit(form);
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.submit(form);
    for (const release of releases) release(JSON.stringify({ configured: true, provider: 'anthropic', model: 'm', hint: '' }));
    await waitFor(() => expect(screen.getByText('AI says hi')).toBeTruthy());
    expect(host.Ask).toHaveBeenCalledTimes(1);
  });

  it('drops an AI reply that was in flight when the conversation was cleared', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'm', hint: '' });
    let release: (value: string) => void = () => {};
    host.Ask.mockImplementation(() => new Promise<string>(resolve => { release = resolve; }));
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('Thinking…')).toBeTruthy());
    fireEvent.click(screen.getByRole('button', { name: 'Clear the conversation' }));
    release(JSON.stringify({ configured: true, provider: 'anthropic', answer: 'Stale AI answer' }));
    await waitFor(() => expect(screen.queryByText('Thinking…')).toBeNull());
    expect(screen.queryByText('Stale AI answer')).toBeNull();
  });

  it('says no key was used when the provider status cannot be read', async () => {
    const host = stubHost({ configured: true, provider: 'anthropic', model: 'm', hint: '' });
    host.GetStatus.mockImplementation(async () => { throw new Error('boom'); });
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText(/so no API key was used/)).toBeTruthy());
    expect(host.Ask).not.toHaveBeenCalled();
  });

  it('notices a provider added while the chat is open', async () => {
    const host = stubHost({ configured: false, provider: 'none', model: '', hint: 'Add a key in Settings > AI Provider.' });
    render(<Assistant />);
    fireEvent.click(screen.getByRole('button', { name: 'Ask the helper' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is the esl flag' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('Add a key in Settings > AI Provider.')).toBeTruthy());
    expect(host.Ask).not.toHaveBeenCalled();

    host.GetStatus.mockImplementation(async () => JSON.stringify({ configured: true, provider: 'anthropic', model: 'm', hint: '' }));
    fireEvent.change(screen.getByRole('textbox'), { target: { value: 'what is a master' } });
    fireEvent.click(screen.getByRole('button', { name: 'Send' }));
    await waitFor(() => expect(screen.getByText('AI says hi')).toBeTruthy());
    expect(host.Ask).toHaveBeenCalledTimes(1);
  });
});

describe('assistant payloads and help content', () => {
  it('builds a provider request holding only the question, passages and optional context', () => {
    const knowledge = buildKnowledge([{ id: 'l', title: 'L', summary: 'L', body: 'ESL light plugin text' }]);
    const hits = searchPassages('esl light plugin', knowledge.passages);
    const request = buildAskRequest('esl?', hits, null);
    expect(Object.keys(request).sort()).toEqual(['passages', 'question']);
    expect(Object.keys(buildAskRequest('esl?', hits, 'Rec [1:A.esm]')).sort()).toEqual(['context', 'passages', 'question']);
    expect(JSON.stringify(request)).not.toMatch(/api.?key/i);
  });

  it('answers Find Text and cell hotkey questions offline from the help topics', () => {
    const find = searchPassages('how do I find text in every record', getKnowledge().passages);
    expect(find[0].passage.title).toBe('Find Text');
    const keys = searchPassages('cell viewport hotkeys', getKnowledge().passages);
    expect(keys[0].passage.title).toBe('Cell viewport hotkeys');
  });

  it('keeps the assistant help topics in step with the Help modal text', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    const shown = (container.textContent ?? '').replace(/\s+/g, ' ');
    for (const topic of HELP_TOPICS.slice(0, 6)) {
      expect(shown).toContain(topic.text.slice(0, 30));
    }
  });
});

const samplePassages: Passage[] = [
  { id: 'a', source: 'faq', title: 'What is the ESL flag?', text: 'Light plugins hold at most 4096 records and do not use a load order slot.' },
  { id: 'b', source: 'faq', title: 'How do I clean ITM records?', text: 'Remove identical to master records from the plugin, then save.' },
  { id: 'c', source: 'faq', title: 'What is Papyrus?', text: 'Papyrus is the scripting language. Compile a .psc file into a .pex file.' },
  { id: 'd', source: 'help', title: 'Search', text: 'Press Ctrl+K to search records in the plugin list.' },
];

describe('assistant search', () => {
  it('drops stop words and folds simple plurals', () => {
    expect(tokenize('How do the Plugins work?')).toEqual(['plugin', 'work']);
  });

  it('ranks the passage that covers the question first', () => {
    expect(searchPassages('what is the esl flag', samplePassages)[0].passage.id).toBe('a');
    expect(searchPassages('how do I clean ITM records in my plugin', samplePassages)[0].passage.id).toBe('b');
    expect(searchPassages('compile a papyrus script', samplePassages)[0].passage.id).toBe('c');
  });

  it('matches plural and singular forms and weighs titles', () => {
    expect(searchPassages('clean itm', samplePassages)[0].passage.id).toBe('b');
    expect(searchPassages('light plugin limit', samplePassages)[0].passage.id).toBe('a');
  });

  it('returns nothing for unrelated or empty questions', () => {
    expect(searchPassages('quantum entanglement', samplePassages)).toEqual([]);
    expect(searchPassages('the and of', samplePassages)).toEqual([]);
    expect(searchPassages('esl', [])).toEqual([]);
  });

  it('respects the result limit and orders by score', () => {
    const hits = searchPassages('plugin records', samplePassages, 2);
    expect(hits).toHaveLength(2);
    expect(hits[0].score).toBeGreaterThanOrEqual(hits[1].score);
  });
});

describe('assistant knowledge base', () => {
  const knowledge = buildKnowledge([
    { id: '01-first', title: 'First steps', summary: 'First', body: '# First steps\n\nIntro.\n\n## Loading a plugin\n\nUse Load Game / Mods to open a plugin.' },
  ]);

  it('chunks lessons by heading', () => {
    expect(knowledge.lessons.get('01-first')?.title).toBe('First steps');
    const lessonPassages = knowledge.passages.filter(p => p.source === 'lesson');
    expect(lessonPassages.map(p => p.title)).toContain('First steps: Loading a plugin');
    expect(lessonPassages.every(p => p.lessonId === '01-first')).toBe(true);
  });

  it.each([
    ['what is a master', 'What is a master?'],
    ['how does load order work', 'How does load order work?'],
    ['what is the esl flag', 'What is the ESL flag and what are light plugins?'],
    ['what is a formid', 'What are FormIDs and FormKeys?'],
    ['how do I clean itm records', 'What are ITM records and how do I clean them?'],
    ['how do I clean udr deleted references', 'What are UDR records and how do I clean them?'],
    ['what is a ba2 archive', 'What is a BA2 archive?'],
    ['why did my edit break previs', 'What are previs and precombined meshes, and why did my edit break them?'],
    ['how do I write a papyrus script', 'What is Papyrus and how do I write a script?'],
    ['what does the cell viewer tab do', 'Which tab does what?'],
  ])('the FAQ answers "%s"', (question, title) => {
    expect(searchPassages(question, knowledge.passages)[0]?.passage.title).toBe(title);
  });
});

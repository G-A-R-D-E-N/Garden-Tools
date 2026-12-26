import { cleanup, fireEvent, render, screen, waitFor, within } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import QuestEditor from '../QuestEditor';
import { openQuest, openTab, QUEST, stubBackend } from './questTestHarness';

vi.mock('../../core/useDialogs', async importOriginal => ({
  ...await importOriginal<typeof import('../../core/useDialogs')>(),
  useDialogs: () => ({ confirm: vi.fn(), prompt: vi.fn() }),
}));

const PROPERTIES = [
  { owner: 'quest', alias: -1, script: 'CourierScript', name: 'Reward', valueSummary: '000F00:Patch.esp' },
  { owner: 'alias', alias: 0, script: 'CourierAliasScript', name: 'Delay', valueSummary: '5' },
];

const DIALOGUE = {
  topics: [{ formKey: '000900:Patch.esp', editorId: 'CourierHello', subtypeName: 'Hello', infoCount: 3 }],
  scenes: [{ formKey: '000901:Patch.esp', editorId: '', phaseCount: 2, actorCount: 1, actionCount: 4 }],
};

const PEX = 'D:\\Data\\Scripts\\CourierScript.pex';

function stubHosts() {
  stubBackend();
  const papyrus = {
    GetQuestProperties: vi.fn(async () => PROPERTIES),
    GetQuestDialogueSummary: vi.fn(async () => DIALOGUE),
  };
  const nif = { ResolveAsset: vi.fn(async () => JSON.stringify({ ExtractedTo: PEX })) };
  const { chrome } = window as unknown as { chrome: { webview: { hostObjects: Record<string, unknown> } } };
  Object.assign(chrome.webview.hostObjects, { papyrus, nif });
  return { papyrus, nif };
}

async function openQuestTab(name: 'Properties' | 'Dialogue') {
  render(<QuestEditor onBack={() => {}} envLoads={0} />);
  await openQuest();
  openTab(name);
}

describe('quest script properties and dialogue', () => {
  beforeEach(() => localStorage.clear());
  afterEach(() => {
    cleanup();
    vi.unstubAllGlobals();
  });

  it('lists the script properties and narrows them by name', async () => {
    const { papyrus } = stubHosts();
    await openQuestTab('Properties');
    expect(await screen.findByRole('cell', { name: 'alias #0' })).toBeTruthy();
    expect(papyrus.GetQuestProperties).toHaveBeenCalledWith(QUEST);
    expect(screen.getByRole('cell', { name: 'Reward' })).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Filter by script or property name'), { target: { value: 'delay' } });
    expect(screen.queryByRole('cell', { name: 'Reward' })).toBeNull();
    expect(screen.getByRole('cell', { name: 'Delay' })).toBeTruthy();
  });

  it('opens a property script in the Papyrus decompiler', async () => {
    const { nif } = stubHosts();
    await openQuestTab('Properties');
    fireEvent.click(await screen.findByRole('button', { name: 'CourierScript' }));
    const source = screen.getByPlaceholderText(/Path, or drag a/) as HTMLInputElement;
    await waitFor(() => expect(source.value).toBe(PEX));
    expect(nif.ResolveAsset).toHaveBeenCalledWith('Scripts/CourierScript.pex', true, 1);
    expect(screen.getByText('OUTPUT -- decompiled source (.psc)')).toBeTruthy();
  });

  it('lists the dialogue topics and scenes of the quest', async () => {
    stubHosts();
    await openQuestTab('Dialogue');
    const topics = await screen.findByRole('list', { name: 'Dialogue topics' });
    expect(within(topics).getByText('CourierHello -- Hello, 3 infos')).toBeTruthy();
    expect(screen.getByRole('list', { name: 'Scenes' }).textContent).toContain('000901:Patch.esp -- 2 phases, 1 actors, 4 actions');
  });
});

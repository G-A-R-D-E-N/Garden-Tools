import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import SwfPanel from './SwfPanel';

afterEach(cleanup);

vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm: vi.fn(async () => true) }) }));

function stubArchiveBridge() {
  const swf = {
    ArchiveSwfs: vi.fn(async () => JSON.stringify({ entries: [{ path: 'interface/test.swf', archive: 'Fallout4 - Interface.ba2', size: 10 }, { path: 'interface/pipboy.swf', archive: 'Fallout4 - Interface.ba2', size: 20 }] })),
    OpenArchived: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false, archived: true })),
    OpenAsset: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false, archived: true })),
    SaveAs: vi.fn(async () => JSON.stringify({ saved: 'D:\\Out\\test.swf' })),
    Save: vi.fn(async () => JSON.stringify({ saved: 'interface/test.swf' })),
    Open: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false })),
    State: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false })),
    Characters: vi.fn(async () => JSON.stringify({ characters: [] })),
    Timeline: vi.fn(async () => JSON.stringify({ characterId: 0, frameCount: 1 })),
    FrameLabels: vi.fn(async () => JSON.stringify({ labels: [] })),
    Frame: vi.fn(async () => JSON.stringify({ rows: [] })),
    Placements: vi.fn(async () => JSON.stringify({ placements: [] })),
    AbcBlocks: vi.fn(async () => JSON.stringify({ blocks: [] })),
    InspectText: vi.fn(async () => JSON.stringify({ text: '' })),
    ActionTags: vi.fn(async () => JSON.stringify({ tags: [] })),
    FrameSvg: vi.fn(async () => JSON.stringify({ svg: '' })),
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { swf } } });
  return swf;
}

async function openArchiveEntry() {
  render(<SwfPanel onClose={() => {}} />);
  await act(async () => { fireEvent.click(screen.getByText('From game archives…')); });
  fireEvent.change(await screen.findByLabelText('Game archive SWFs'), { target: { value: 'interface/test.swf' } });
}

describe('SwfPanel game archives', () => {
  it('lists the game archive SWFs and opens the picked one by its resolved name', async () => {
    const swf = stubArchiveBridge();
    await openArchiveEntry();
    await waitFor(() => expect(swf.OpenArchived).toHaveBeenCalledWith('interface/test.swf'));
    expect(swf.Open).not.toHaveBeenCalled();
    expect(screen.queryByLabelText('Game archive SWFs')).toBeNull();
  });

  it('saves an archive-opened movie only through Save As', async () => {
    const swf = stubArchiveBridge();
    await openArchiveEntry();
    const saveAs = await screen.findByTitle('Save As');
    await act(async () => { fireEvent.click(saveAs); });
    await waitFor(() => expect(swf.SaveAs).toHaveBeenCalledWith('Save the SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*'));
    expect(swf.Save).not.toHaveBeenCalled();
    expect(await screen.findByTitle('Save')).toBeTruthy();
  });

  it('filters the archive list by name and closes it when a typed path opens', async () => {
    const swf = stubArchiveBridge();
    render(<SwfPanel onClose={() => {}} />);
    await act(async () => { fireEvent.click(screen.getByText('From game archives…')); });
    const list = await screen.findByLabelText('Game archive SWFs');
    expect(list.querySelectorAll('option')).toHaveLength(2);
    fireEvent.change(screen.getByPlaceholderText(/Filter by name/), { target: { value: 'pipboy' } });
    expect(list.querySelectorAll('option')).toHaveLength(1);
    expect(screen.getByText('1 of 2 movies')).toBeTruthy();
    fireEvent.change(screen.getByLabelText('SWF path'), { target: { value: 'E:/Data/Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(swf.Open).toHaveBeenCalledWith('E:/Data/Interface/Test.swf');
    expect(screen.queryByLabelText('Game archive SWFs')).toBeNull();
  });

  // Detects: a mod's SWF picked from the Data list must open by its data path through the load-order winner, not by a guessed disk path.
  it('opens a SWF picked from the Data list by its data path and keeps it on Save As', async () => {
    const swf = stubArchiveBridge();
    const row = { path: 'interface/hudmenu.swf', provider: 'Better HUD', archive: 'Better HUD - Main.ba2', size: 30 };
    const dataFiles = { Query: vi.fn(async () => JSON.stringify({ total: 1, matched: 1, directFiles: 0, folders: [], providers: [], items: [row] })) };
    vi.stubGlobal('chrome', { webview: { hostObjects: { swf, dataFiles } } });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.click(screen.getByRole('button', { name: /From Data/ }));
    const listed = await screen.findByTitle(/interface\/hudmenu\.swf/);
    await act(async () => { fireEvent.click(listed); });
    await waitFor(() => expect(swf.OpenAsset).toHaveBeenCalledWith('interface/hudmenu.swf'));
    expect(swf.Open).not.toHaveBeenCalled();
    expect(await screen.findByTitle('Save As')).toBeTruthy();
    expect(screen.queryByRole('list', { name: 'SWF files' })).toBeNull();
  });
});

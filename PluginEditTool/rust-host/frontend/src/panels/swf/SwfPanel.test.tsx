import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import SwfPanel from './SwfPanel';
import type { ConfirmRequest } from '../../core/useDialogs';

afterEach(cleanup);

const PATH_HINT = 'Full path to a .swf in your Data, MO2 or output folder';

const confirm = vi.hoisted(() => vi.fn<(req: ConfirmRequest) => Promise<boolean>>());
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ confirm }) }));
beforeEach(() => { confirm.mockReset(); confirm.mockResolvedValue(true); });

function stubBridge(overrides: Record<string, unknown> = {}) {
  const swf = {
    Open: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false })),
    Characters: vi.fn(async () => JSON.stringify({ characters: [{ id: 11, kind: 'EditText', tagIndex: 0, name: '', imported: '' }] })),
    FrameLabels: vi.fn(async () => JSON.stringify({ labels: [{ labelIndex: 0, frame: 0, name: 'start' }] })),
    Frame: vi.fn(async () => JSON.stringify({ rows: [{ depth: 1, character: 11, name: '', x: 10, y: 20, scaleX: 1, scaleY: 1, rotation: 0, instanceId: 7, boundsX: 5, boundsY: 6, boundsWidth: 40, boundsHeight: 30, hasBounds: true, clipDepth: 0 }] })),
    Timeline: vi.fn(async (index: number) => JSON.stringify({ characterId: index === 1 ? 14 : 0, frameCount: 1 })),
    RenameLabel: vi.fn(async () => JSON.stringify({ changed: true, revision: 1, undo: 1, redo: 0, dirty: true })),
    Undo: vi.fn(async () => JSON.stringify({ changed: true, revision: 2, undo: 0, redo: 1, dirty: true })),
    Redo: vi.fn(async () => JSON.stringify({ changed: true, revision: 3, undo: 1, redo: 0, dirty: true })),
    State: vi.fn(async () => JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false })),
    Save: vi.fn(async () => JSON.stringify({ saved: 'Interface/Test.swf' })),
    AddLabel: vi.fn(async () => JSON.stringify({ changed: true, revision: 5, undo: 3, redo: 0, dirty: true })),
    RemoveLabel: vi.fn(async () => JSON.stringify({ changed: true, revision: 9, undo: 7, redo: 0, dirty: true })),
    Placements: vi.fn(async () => JSON.stringify({ placements: [{ tagIndex: 2, depth: 1, character: 11, insideSprite: false }] })),
    SetDepth: vi.fn(async () => JSON.stringify({ changed: true, revision: 6, undo: 4, redo: 0, dirty: true })),
    PlacementMatrix: vi.fn(async () => JSON.stringify({ x: 0, y: 0, scaleX: 0, scaleY: 0, rotate0: 0, rotate1: 0 })),
    SetTransform: vi.fn(async () => JSON.stringify({ changed: true, revision: 7, undo: 5, redo: 0, dirty: true })),
    InsertKeyframe: vi.fn(async () => JSON.stringify({ changed: true, revision: 8, undo: 6, redo: 0, dirty: true })),
    ReadEditText: vi.fn(async () => JSON.stringify({ id: 11, text: 'hello', color: 'FF112233', x0: 0, x1: 400, y0: 0, y1: 200 })),
    EditEditText: vi.fn(async () => JSON.stringify({ changed: true, revision: 4, undo: 2, redo: 0, dirty: true })),
    AbcBlocks: vi.fn(async () => JSON.stringify({ blocks: [{ abc: 0, name: 'Interface', classes: ['MenuClass'], scripts: ['Menu'], methods: [{ index: 0, name: 'onLoad', returnType: 'void', hasBody: true }] }] })),
    Disassemble: vi.fn(async () => JSON.stringify({ text: '      0 getlocal0\n      1 returnvoid\n' })),
    InspectText: vi.fn(async () => JSON.stringify({ text: '## Interface\\Test.swf\nStage 11000x8000\nRoot frame labels: start@1\n' })),
    ActionTags: vi.fn(async () => JSON.stringify({ tags: [{ tagIndex: 9, code: 12, insideSprite: false }] })),
    Avm1Disassemble: vi.fn(async () => JSON.stringify({ text: '0000  Play\n0001  End\n' })),
    FrameSvg: vi.fn(async () => JSON.stringify({ svg: '<svg></svg>' })),
    ShapeSvg: vi.fn(async () => JSON.stringify({ svg: '<svg></svg>' })),
    BitmapPng: vi.fn(async () => JSON.stringify({ png: '' })),
    BitmapJpeg: vi.fn(async () => JSON.stringify({ jpeg: '' })),
    AbcText: vi.fn(async () => JSON.stringify({ text: 'abc 46.16\n  string 1 "Foo"\n' })),
    ApplyAbcText: vi.fn(async () => JSON.stringify({ changed: true, revision: 1, undo: 1, redo: 0, dirty: true })),
    Decompile: vi.fn(async () => JSON.stringify({ text: 'public function onLoad():void {\n  return;\n}\n', issues: [] })),
    CompileAbcAs3: vi.fn(async () => JSON.stringify({ changed: true, revision: 13, undo: 1, redo: 0, dirty: true })),
    EditAbcAs3Class: vi.fn(async () => JSON.stringify({ changed: true, revision: 13, undo: 1, redo: 0, dirty: true })),
    BrowseForFile: vi.fn(async () => ''),
    ...overrides,
  };
  vi.stubGlobal('chrome', { webview: { hostObjects: { swf } } });
  return swf;
}

async function openAbcTab(): Promise<HTMLTextAreaElement> {
  render(<SwfPanel onClose={() => {}} />);
  fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
  await act(async () => { fireEvent.click(screen.getByText('Open')); });
  await act(async () => { fireEvent.click(screen.getByRole('tab', { name: 'ActionScript 3' })); });
  await waitFor(() => expect((screen.getByLabelText('ABC script') as HTMLTextAreaElement).value).toContain('"Foo"'));
  return screen.getByLabelText('ABC script') as HTMLTextAreaElement;
}

describe('SwfPanel', () => {
  it('clears both selections when opening another movie', async () => {
    stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'first.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await act(async () => { fireEvent.click(screen.getByText(/EditText #11/)); });
    await act(async () => { fireEvent.click(screen.getByTestId('swf-row-7')); });
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'second.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(screen.queryByText('Apply')).toBeNull();
    expect(screen.queryByText('Apply transform')).toBeNull();
  });

  it('ignores slow text and placement replies after selecting another tag', async () => {
    let resolveText: (value: string) => void = () => {};
    let resolveMatrix: (value: string) => void = () => {};
    const characters = [11, 12].map((id, tagIndex) => ({ id, kind: 'EditText', tagIndex, name: '', imported: '' }));
    const placements = [2, 3].map((tagIndex, index) => ({ tagIndex, depth: index + 1, character: 11, insideSprite: false }));
    stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters })),
      Placements: vi.fn(async () => JSON.stringify({ placements })),
      ReadEditText: vi.fn().mockImplementationOnce(() => new Promise<string>(resolve => { resolveText = resolve; }))
        .mockResolvedValueOnce(JSON.stringify({ text: 'new text', color: 'fff', x0: 0, x1: 1, y0: 0, y1: 1 })),
      PlacementMatrix: vi.fn().mockImplementationOnce(() => new Promise<string>(resolve => { resolveMatrix = resolve; }))
        .mockResolvedValueOnce(JSON.stringify({ x: 22, y: 0, scaleX: 1, scaleY: 1, rotate0: 0, rotate1: 0 })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'first.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(screen.getByText(/EditText #11/));
    fireEvent.click(screen.getByText(/EditText #12/));
    await screen.findByDisplayValue('new text');
    fireEvent.click(screen.getByText(/depth 1/));
    expect(screen.queryByText('Apply transform')).toBeNull();
    fireEvent.click(screen.getByText(/depth 2/));
    await waitFor(() => expect((screen.getByLabelText('X') as HTMLInputElement).value).toBe('1.1'));
    await act(async () => {
      resolveText(JSON.stringify({ text: 'old text', color: 'fff', x0: 0, x1: 1, y0: 0, y1: 1 }));
      resolveMatrix(JSON.stringify({ x: 99, y: 0, scaleX: 1, scaleY: 1, rotate0: 0, rotate1: 0 }));
    });
    expect(screen.getByDisplayValue('new text')).toBeTruthy();
    expect((screen.getByLabelText('X') as HTMLInputElement).value).toBe('1.1');
  });

  it('selects, renames, undoes, redoes and saves through the history', async () => {
    const swf = stubBridge({ State: vi.fn(async () => JSON.stringify({ revision: 2, undo: 1, redo: 1, dirty: true })) });
    render(<SwfPanel onClose={() => {}} />);

    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await waitFor(() => expect(swf.Characters).toHaveBeenCalled());
    expect(screen.getByText(/EditText #11/)).toBeTruthy();
    expect(await screen.findByText(/root · start/)).toBeTruthy();

    fireEvent.click(screen.getByText(/root · start/));
    fireEvent.change(screen.getByDisplayValue('start'), { target: { value: 'menu' } });
    await act(async () => { fireEvent.click(screen.getByText('Rename')); });
    await waitFor(() => expect(swf.RenameLabel).toHaveBeenCalledWith(0, 0, 'menu'));

    await act(async () => { fireEvent.click(screen.getByTitle('Undo')); });
    await waitFor(() => expect(swf.Undo).toHaveBeenCalled());
    await act(async () => { fireEvent.click(screen.getByTitle('Redo')); });
    await waitFor(() => expect(swf.Redo).toHaveBeenCalled());
    await act(async () => { fireEvent.click(screen.getByTitle('Save')); });
    await waitFor(() => expect(swf.Save).toHaveBeenCalled());
  });

  it('shows a Radicle refusal verbatim', async () => {
    stubBridge({ RenameLabel: vi.fn(async () => JSON.stringify({ error: 'a frame label with that name already exists on this timeline' })) });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/root · start/));
    await act(async () => { fireEvent.click(screen.getByText('Rename')); });
    expect(await screen.findByText(/already exists on this timeline/)).toBeTruthy();
  });

  it('edits edit-text fields and keeps them in the history', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await act(async () => { fireEvent.click(await screen.findByText(/EditText #11/)); });
    await waitFor(() => expect(swf.ReadEditText).toHaveBeenCalledWith(0));

    const textField = await screen.findByDisplayValue('hello');
    fireEvent.change(textField, { target: { value: 'hello world' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply')); });
    await waitFor(() => expect(swf.EditEditText).toHaveBeenCalledWith(0, 'hello world', 'FF112233', 0, 400, 0, 200));
  });

  it('changes a placement depth through the history', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await act(async () => { fireEvent.click(await screen.findByTestId('swf-row-7')); });
    await waitFor(() => expect(swf.PlacementMatrix).toHaveBeenCalledWith(2));
    const depthField = await screen.findByDisplayValue('1');
    fireEvent.change(depthField, { target: { value: '7' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply depth')); });
    await waitFor(() => expect(swf.SetDepth).toHaveBeenCalledWith(2, 7));

    await act(async () => { fireEvent.click(screen.getByText('Apply transform')); });
    await waitFor(() => expect(swf.SetTransform).toHaveBeenCalledWith(2, 0, 0, 0, 0, 0, 0));
    expect(screen.getByTestId('swf-box-7')).toBeTruthy();
  });

  it('shows placements in pixels and sends untouched fields back unchanged', async () => {
    const swf = stubBridge({
      PlacementMatrix: vi.fn(async () => JSON.stringify({ x: 2640, y: -1660, scaleX: 65536, scaleY: 98304, rotate0: 123, rotate1: 0 })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await act(async () => { fireEvent.click(await screen.findByTestId('swf-row-7')); });
    await waitFor(() => expect((screen.getByLabelText('X') as HTMLInputElement).value).toBe('132'));
    expect((screen.getByLabelText('Y') as HTMLInputElement).value).toBe('-83');
    expect((screen.getByLabelText('Scale Y') as HTMLInputElement).value).toBe('1.5');
    fireEvent.change(screen.getByLabelText('X'), { target: { value: '150' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply transform')); });
    await waitFor(() => expect(swf.SetTransform).toHaveBeenCalledWith(2, 3000, -1660, 65536, 98304, 123, 0));
  });

  it('opens the typed path when Enter is pressed', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    const box = screen.getByPlaceholderText(PATH_HINT);
    fireEvent.change(box, { target: { value: 'E:/Data/Interface/Test.swf' } });
    await act(async () => { fireEvent.submit(box.closest('form')!); });
    expect(swf.Open).toHaveBeenCalledWith('E:/Data/Interface/Test.swf');
    expect(await screen.findByRole('tab', { name: 'Stage' })).toBeTruthy();
  });

  it('shows the inspect text and the disassembly of a picked DoAction tag', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/Root frame labels: start@1/)).toBeTruthy();
    await act(async () => { fireEvent.click(screen.getByText('DoAction @9')); });
    await waitFor(() => expect(swf.Avm1Disassemble).toHaveBeenCalledWith(9));
    await waitFor(() => expect(screen.getByLabelText('avm1 disassembly').textContent).toContain('0000  Play'));
  });

  // Detects: the ActionTags error replacing the InspectText error, so only one failure is shown
  it('shows both report errors when the inspect text and the action tags fail', async () => {
    stubBridge({
      InspectText: vi.fn(async () => JSON.stringify({ error: 'inspect failed' })),
      ActionTags: vi.fn(async () => JSON.stringify({ error: 'tags failed' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/inspect failed; tags failed/)).toBeTruthy();
  });

  // Detects: a rejected disassembly call that leaves an empty listing and no error
  it('shows the error when the disassembly call rejects', async () => {
    stubBridge({ Avm1Disassemble: vi.fn(async () => { throw new Error('disassembly bridge lost'); }) });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await act(async () => { fireEvent.click(await screen.findByText('DoAction @9')); });
    expect(await screen.findByText(/disassembly bridge lost/)).toBeTruthy();
  });

  it('lists ABC classes and methods and shows the selected method instructions', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/class MenuClass/)).toBeTruthy();
    expect(screen.getByText(/script Menu/)).toBeTruthy();
    await act(async () => { fireEvent.click(screen.getByText(/onLoad : void/)); });
    await waitFor(() => expect(swf.Disassemble).toHaveBeenCalledWith(0, 0));
    await waitFor(() => expect(screen.getByLabelText('instructions').textContent).toContain('returnvoid'));
  });

  it('shows the empty state when the SWF has no ABC blocks', async () => {
    stubBridge({ AbcBlocks: vi.fn(async () => JSON.stringify({ blocks: [] })) });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText('No ABC scripts in this SWF.')).toBeTruthy();
  });

  it('shows an ABC listing refusal instead of the empty state', async () => {
    stubBridge({ AbcBlocks: vi.fn(async () => JSON.stringify({ error: 'ABC block 0 is malformed' })) });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/ABC block 0 is malformed/)).toBeTruthy();
    expect(screen.queryByText('No ABC scripts in this SWF.')).toBeNull();
  });

  it('drops a Disassemble reply for a method that is no longer selected', async () => {
    let resolveFirst: (text: string) => void = () => {};
    stubBridge({
      AbcBlocks: vi.fn(async () => JSON.stringify({ blocks: [{ abc: 0, name: 'Interface', classes: [], scripts: [], methods: [
        { index: 0, name: 'onLoad', returnType: 'void', hasBody: true },
        { index: 1, name: 'onUnload', returnType: 'void', hasBody: true },
      ] }] })),
      Disassemble: vi.fn()
        .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirst = resolve; }))
        .mockImplementationOnce(async () => JSON.stringify({ text: 'second listing' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/onLoad : void/));
    fireEvent.click(screen.getByText(/onUnload : void/));
    await waitFor(() => expect(screen.getByLabelText('instructions').textContent).toBe('second listing'));
    await act(async () => {
      resolveFirst(JSON.stringify({ text: 'stale listing' }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(screen.getByLabelText('instructions').textContent).toBe('second listing');
    expect(screen.getByText(/onUnload : void/).getAttribute('aria-pressed')).toBe('true');
  });

  it('clears the ABC listing when a re-open is refused', async () => {
    stubBridge({
      Open: vi.fn()
        .mockResolvedValueOnce(JSON.stringify({ revision: 0, undo: 0, redo: 0, dirty: false }))
        .mockResolvedValue(JSON.stringify({ error: 'Interface/Missing.swf was not found' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/class MenuClass/)).toBeTruthy();
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/was not found/)).toBeTruthy();
    expect(screen.queryByText(/class MenuClass/)).toBeNull();
    expect(screen.getByText('No ABC scripts in this SWF.')).toBeTruthy();
  });

  it('lists the labels of the selected timeline and renames the one picked from it', async () => {
    const swf = stubBridge({
      Frame: vi.fn(async (timeline: number) => timeline === 14
        ? JSON.stringify({ error: 'timeline 14 is not a frame index' })
        : JSON.stringify({ rows: [] })),
      FrameLabels: vi.fn(async (characterId: number) => JSON.stringify({
        labels: characterId === 14 ? [{ labelIndex: 0, frame: 0, name: 'inner' }] : [{ labelIndex: 0, frame: 0, name: 'start' }],
      })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/root · start/)).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Timeline'), { target: { value: '1' } });
    expect(await screen.findByText(/sprite 14 · inner/)).toBeTruthy();
    expect(swf.Timeline).toHaveBeenCalledWith(1);
    expect(swf.FrameLabels).toHaveBeenLastCalledWith(14);
    expect(swf.Frame).toHaveBeenLastCalledWith(1, 0);

    fireEvent.click(screen.getByText(/sprite 14 · inner/));
    fireEvent.change(screen.getByDisplayValue('inner'), { target: { value: 'outer' } });
    await act(async () => { fireEvent.click(screen.getByText('Rename')); });
    await waitFor(() => expect(swf.RenameLabel).toHaveBeenCalledWith(14, 0, 'outer'));
  });

  it('drops a label reply for a timeline the scrubber has already left', async () => {
    let resolveSprite: (text: string) => void = () => {};
    const swf = stubBridge({
      FrameLabels: vi.fn((characterId: number) => characterId === 14
        ? new Promise<string>(resolve => { resolveSprite = resolve; })
        : Promise.resolve(JSON.stringify({ labels: [{ labelIndex: 0, frame: 0, name: 'start' }] }))),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/root · start/)).toBeTruthy();

    fireEvent.change(screen.getByLabelText('Timeline'), { target: { value: '1' } });
    await waitFor(() => expect(swf.FrameLabels).toHaveBeenLastCalledWith(14));
    fireEvent.change(screen.getByLabelText('Timeline'), { target: { value: '0' } });
    await waitFor(() => expect(swf.FrameLabels).toHaveBeenLastCalledWith(0));
    await act(async () => {
      resolveSprite(JSON.stringify({ labels: [{ labelIndex: 0, frame: 0, name: 'inner' }] }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(await screen.findByText(/root · start/)).toBeTruthy();
    expect(screen.queryByText(/inner/)).toBeNull();
  });

  it('keeps the picked label selected through a reload of its timeline', async () => {
    const swf = stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/root · start/));
    fireEvent.change(screen.getByDisplayValue('start'), { target: { value: 'menu' } });
    await act(async () => { fireEvent.click(screen.getByText('Rename')); });
    await waitFor(() => expect(swf.FrameLabels).toHaveBeenCalledTimes(2));
    await act(async () => { fireEvent.click(screen.getByText('Remove')); });
    await waitFor(() => expect(swf.RemoveLabel).toHaveBeenCalledWith(0, 0));
  });

  it('clears the label selection after Remove so the label that moves into its index is not acted on', async () => {
    const swf = stubBridge({
      FrameLabels: vi.fn()
        .mockResolvedValueOnce(JSON.stringify({ labels: [{ labelIndex: 0, frame: 0, name: 'start' }, { labelIndex: 1, frame: 2, name: 'a' }] }))
        .mockResolvedValue(JSON.stringify({ labels: [{ labelIndex: 0, frame: 2, name: 'a' }] })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/root · start/));
    await act(async () => { fireEvent.click(screen.getByText('Remove')); });
    await waitFor(() => expect(swf.RemoveLabel).toHaveBeenCalledWith(0, 0));
    await waitFor(() => expect(screen.queryByText(/root · start/)).toBeNull());
    expect(screen.getByText(/root · a/)).toBeTruthy();
    expect((screen.getByText('Remove') as HTMLButtonElement).disabled).toBe(true);
    expect((screen.getByText('Rename') as HTMLButtonElement).disabled).toBe(true);
  });

  it('removes the selected label by its timeline and label index', async () => {
    const swf = stubBridge({ FrameLabels: vi.fn(async () => JSON.stringify({ labels: [{ labelIndex: 2, frame: 4, name: 'loop' }] })) });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/root · loop/));
    await act(async () => { fireEvent.click(screen.getByText('Remove')); });
    await waitFor(() => expect(swf.RemoveLabel).toHaveBeenCalledWith(0, 2));
  });

  it('reloads the label list from the history after an undo', async () => {
    const swf = stubBridge({
      Open: vi.fn(async () => JSON.stringify({ revision: 1, undo: 1, redo: 0, dirty: true })),
      FrameLabels: vi.fn()
        .mockResolvedValueOnce(JSON.stringify({ labels: [{ labelIndex: 0, frame: 0, name: 'start' }] }))
        .mockResolvedValue(JSON.stringify({ labels: [] })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/root · start/)).toBeTruthy();
    await act(async () => { fireEvent.click(screen.getByTitle('Undo')); });
    await waitFor(() => expect(screen.queryByText(/root · start/)).toBeNull());
    expect(swf.FrameLabels).toHaveBeenCalledTimes(2);
    expect(swf.Characters).toHaveBeenCalledTimes(2);
  });

  it('previews a selected shape as an SVG image and drops a stale ShapeSvg reply', async () => {
    let resolveFirst: (text: string) => void = () => {};
    const second = '<svg xmlns="http://www.w3.org/2000/svg" id="second"></svg>';
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 20, kind: 'Shape', tagIndex: 0, name: '', imported: '' },
        { id: 21, kind: 'Shape', tagIndex: 1, name: '', imported: '' },
        { id: 22, kind: 'EditText', tagIndex: 2, name: '', imported: '' },
      ] })),
      ShapeSvg: vi.fn()
        .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirst = resolve; }))
        .mockImplementationOnce(async () => JSON.stringify({ svg: second })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Shape #20/));
    fireEvent.click(screen.getByText(/Shape #21/));
    expect((await screen.findByAltText('Shape preview')).getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(second)}`);
    await act(async () => {
      resolveFirst(JSON.stringify({ svg: '<svg id="stale"></svg>' }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(screen.getByAltText('Shape preview').getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(second)}`);
    expect(swf.ShapeSvg).toHaveBeenNthCalledWith(1, 20);
    expect(swf.ShapeSvg).toHaveBeenNthCalledWith(2, 21);

    fireEvent.click(screen.getByText(/EditText #22/));
    await waitFor(() => expect(screen.queryByAltText('Shape preview')).toBeNull());
    expect(swf.ShapeSvg).toHaveBeenCalledTimes(2);
  });

  it('drops a stale ReadEditText reply that lands after a newer selection', async () => {
    let resolveEditText: (text: string) => void = () => {};
    const shape = '<svg xmlns="http://www.w3.org/2000/svg" id="shape"></svg>';
    stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 11, kind: 'EditText', tagIndex: 0, name: '', imported: '' },
        { id: 21, kind: 'Shape', tagIndex: 1, name: '', imported: '' },
      ] })),
      ReadEditText: vi.fn(() => new Promise<string>(resolve => { resolveEditText = resolve; })),
      ShapeSvg: vi.fn(async () => JSON.stringify({ svg: shape })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/EditText #11/));
    fireEvent.click(screen.getByText(/Shape #21/));
    expect((await screen.findByAltText('Shape preview')).getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(shape)}`);
    await act(async () => {
      resolveEditText(JSON.stringify({ id: 11, text: 'stale', color: 'FF000000', x0: 0, x1: 1, y0: 0, y1: 1 }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(screen.getByText('Pick a text field in the library, or click an object on the stage or in the list, to edit it here.')).toBeTruthy();
    expect(screen.queryByDisplayValue('stale')).toBeNull();
    expect(screen.getByAltText('Shape preview').getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(shape)}`);
  });

  it('previews a picked bitmap as a PNG data URL by its flat tag index and shows a refused BitmapPng in the error bar', async () => {
    const png = 'iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg==';
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 30, kind: 'Bitmap', tagIndex: 4, name: '', imported: '' },
        { id: 31, kind: 'Bitmap', tagIndex: 5, name: '', imported: '' },
      ] })),
      BitmapPng: vi.fn()
        .mockImplementationOnce(async () => JSON.stringify({ png }))
        .mockImplementationOnce(async () => JSON.stringify({ error: 'the tag carries no decoded bitmap' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Bitmap #30/));
    expect((await screen.findByAltText('Bitmap preview')).getAttribute('src'))
      .toBe(`data:image/png;base64,${png}`);
    expect(swf.BitmapPng).toHaveBeenNthCalledWith(1, 4);

    fireEvent.click(screen.getByText(/Bitmap #31/));
    expect(await screen.findByText('the tag carries no decoded bitmap')).toBeTruthy();
    expect(screen.queryByAltText('Bitmap preview')).toBeNull();
    expect(swf.BitmapPng).toHaveBeenNthCalledWith(2, 5);
  });

  it('falls back to BitmapJpeg when BitmapPng refuses a JPEG-defined bitmap as NotFound and shows the JPEG as an image/jpeg data URL', async () => {
    const jpeg = '/9j/2Q==';
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 30, kind: 'Bitmap', tagIndex: 4, name: '', imported: '' },
      ] })),
      BitmapPng: vi.fn(async () => JSON.stringify({ error: 'the tag carries no decoded bitmap', status: 'NotFound' })),
      BitmapJpeg: vi.fn(async () => JSON.stringify({ jpeg })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Bitmap #30/));
    expect((await screen.findByAltText('Bitmap preview')).getAttribute('src'))
      .toBe(`data:image/jpeg;base64,${jpeg}`);
    expect(swf.BitmapPng).toHaveBeenCalledWith(4);
    expect(swf.BitmapJpeg).toHaveBeenCalledWith(4);
    expect(screen.queryByText('the tag carries no decoded bitmap')).toBeNull();
  });

  it('shows a PNG-encodable bitmap from its PNG reply without asking BitmapJpeg', async () => {
    const png = 'iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg==';
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 30, kind: 'Bitmap', tagIndex: 4, name: '', imported: '' },
      ] })),
      BitmapPng: vi.fn(async () => JSON.stringify({ png })),
      BitmapJpeg: vi.fn(async () => JSON.stringify({ jpeg: '/9j/2Q==' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Bitmap #30/));
    expect((await screen.findByAltText('Bitmap preview')).getAttribute('src'))
      .toBe(`data:image/png;base64,${png}`);
    expect(swf.BitmapJpeg).not.toHaveBeenCalled();
  });

  it('shows the BitmapJpeg refusal in the error bar when BitmapPng and BitmapJpeg both refuse the bitmap', async () => {
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 30, kind: 'Bitmap', tagIndex: 4, name: '', imported: '' },
      ] })),
      BitmapPng: vi.fn(async () => JSON.stringify({ error: 'the tag carries no decoded bitmap', status: 'NotFound' })),
      BitmapJpeg: vi.fn(async () => JSON.stringify({ error: 'the tag carries no JPEG without alpha', status: 'NotFound' })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Bitmap #30/));
    expect(await screen.findByText('the tag carries no JPEG without alpha')).toBeTruthy();
    expect(screen.queryByText('the tag carries no decoded bitmap')).toBeNull();
    expect(screen.queryByAltText('Bitmap preview')).toBeNull();
    expect(swf.BitmapJpeg).toHaveBeenCalledWith(4);
  });

  it('previews a chosen root frame through FrameSvg bounded to the root frame count and sends a refused frame to the error bar', async () => {
    const swf = stubBridge({
      Timeline: vi.fn(async (index: number) => JSON.stringify({ characterId: index === 1 ? 14 : 0, frameCount: 3 })),
      FrameSvg: vi.fn(async (frame: number) => frame === 1
        ? JSON.stringify({ error: 'could not compose root frame 1' })
        : JSON.stringify({ svg: `<svg id="f${frame}"></svg>` })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await waitFor(() => expect(screen.getByLabelText('Preview frame').getAttribute('max')).toBe('2'));
    expect(swf.FrameSvg).toHaveBeenCalledTimes(1);
    expect(swf.FrameSvg).toHaveBeenCalledWith(0);

    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '2' } });
    expect((await screen.findByAltText('Frame preview')).getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent('<svg id="f2"></svg>')}`);

    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '9' } });
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(3));

    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '-3' } });
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(4));
    expect((await screen.findByAltText('Frame preview')).getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent('<svg id="f0"></svg>')}`);

    await act(async () => { fireEvent.click(screen.getByText('Next')); });
    expect(await screen.findByText('could not compose root frame 1')).toBeTruthy();
    expect(screen.queryByAltText('Frame preview')).toBeNull();
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(1, 0);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(2, 2);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(3, 2);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(4, 0);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(5, 1);
  });

  it('drops a stale FrameSvg reply that lands after a newer frame', async () => {
    let resolveFirst: (text: string) => void = () => {};
    const second = '<svg xmlns="http://www.w3.org/2000/svg" id="second"></svg>';
    const swf = stubBridge({
      Timeline: vi.fn(async (index: number) => JSON.stringify({ characterId: index === 1 ? 14 : 0, frameCount: 3 })),
      FrameSvg: vi.fn()
        .mockImplementationOnce(async () => JSON.stringify({ svg: '<svg id="open"></svg>' }))
        .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirst = resolve; }))
        .mockImplementationOnce(async () => JSON.stringify({ svg: second })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await waitFor(() => expect(screen.getByLabelText('Preview frame').getAttribute('max')).toBe('2'));

    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '1' } });
    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '2' } });
    expect((await screen.findByAltText('Frame preview')).getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(second)}`);
    await act(async () => {
      resolveFirst(JSON.stringify({ svg: '<svg id="stale"></svg>' }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(screen.getByAltText('Frame preview').getAttribute('src'))
      .toBe(`data:image/svg+xml;utf8,${encodeURIComponent(second)}`);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(2, 1);
    expect(swf.FrameSvg).toHaveBeenNthCalledWith(3, 2);
  });

  it('redraws the previewed frame after a document edit so the image shows the change', async () => {
    const swf = stubBridge({
      Timeline: vi.fn(async (index: number) => JSON.stringify({ characterId: index === 1 ? 14 : 0, frameCount: 3 })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await waitFor(() => expect(screen.getByLabelText('Preview frame').getAttribute('max')).toBe('2'));
    fireEvent.change(screen.getByLabelText('Preview frame'), { target: { value: '2' } });
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(2));

    await act(async () => { fireEvent.click(await screen.findByTestId('swf-row-7')); });
    await waitFor(() => expect(swf.PlacementMatrix).toHaveBeenCalledWith(2));
    await act(async () => { fireEvent.click(screen.getByText('Apply depth')); });
    await waitFor(() => expect(swf.SetDepth).toHaveBeenCalledWith(2, 1));
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(3));
    expect(swf.FrameSvg).toHaveBeenLastCalledWith(2);
  });

  it('drops a stale BitmapPng reply that lands after a newer bitmap pick', async () => {
    let resolveFirst: (text: string) => void = () => {};
    const second = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII=';
    const swf = stubBridge({
      Characters: vi.fn(async () => JSON.stringify({ characters: [
        { id: 30, kind: 'Bitmap', tagIndex: 4, name: '', imported: '' },
        { id: 31, kind: 'Bitmap', tagIndex: 5, name: '', imported: '' },
      ] })),
      BitmapPng: vi.fn()
        .mockImplementationOnce(() => new Promise<string>(resolve => { resolveFirst = resolve; }))
        .mockImplementationOnce(async () => JSON.stringify({ png: second })),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    fireEvent.click(await screen.findByText(/Bitmap #30/));
    fireEvent.click(screen.getByText(/Bitmap #31/));
    expect((await screen.findByAltText('Bitmap preview')).getAttribute('src'))
      .toBe(`data:image/png;base64,${second}`);
    await act(async () => {
      resolveFirst(JSON.stringify({ png: 'iVBORw0KGgoAAAANSUhEUgAAAAIAAAACCAYAAABytg==' }));
      await new Promise(done => setTimeout(done, 0));
    });
    expect(screen.getByAltText('Bitmap preview').getAttribute('src'))
      .toBe(`data:image/png;base64,${second}`);
    expect(swf.BitmapPng).toHaveBeenNthCalledWith(1, 4);
    expect(swf.BitmapPng).toHaveBeenNthCalledWith(2, 5);
  });

  it('browses to a SWF anywhere on disk and opens the picked path at once', async () => {
    const picked = 'D:\\Mods\\Menu.swf';
    const swf = stubBridge({ BrowseForFile: vi.fn(async () => picked) });
    render(<SwfPanel onClose={() => {}} />);
    await act(async () => { fireEvent.click(screen.getByText('Open file…')); });
    await waitFor(() => expect(swf.Open).toHaveBeenCalledWith(picked));
    expect(swf.BrowseForFile).toHaveBeenCalledWith('Open a SWF movie', 'SWF movie (*.swf)|*.swf|All files|*.*');
    expect((screen.getByPlaceholderText(PATH_HINT) as HTMLInputElement).value).toBe(picked);
  });

  it('calls no Open when the Browse dialog is cancelled', async () => {
    const swf = stubBridge({ BrowseForFile: vi.fn(async () => '') });
    render(<SwfPanel onClose={() => {}} />);
    await act(async () => { fireEvent.click(screen.getByText('Open file…')); });
    expect(swf.BrowseForFile).toHaveBeenCalledTimes(1);
    expect(swf.Open).not.toHaveBeenCalled();
  });

  it('shows the ABC page in place of the movie page through the tab row', async () => {
    stubBridge();
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(await screen.findByText(/root · start/)).toBeTruthy();
    expect(screen.getByText(/root · start/).closest('[hidden]')).toBeNull();

    await act(async () => { fireEvent.click(screen.getByRole('tab', { name: 'ActionScript 3' })); });
    expect(screen.getByRole('tab', { name: 'ActionScript 3' }).getAttribute('aria-selected')).toBe('true');
    expect(screen.getByRole('tab', { name: 'Stage' }).getAttribute('aria-selected')).toBe('false');
    expect(screen.getByText(/root · start/).closest('[hidden]')).not.toBeNull();
    expect(screen.getByLabelText('ABC script').closest('[hidden]')).toBeNull();
  });

  it('applies the edited ABC block text and redraws the preview without reading State', async () => {
    const swf = stubBridge();
    const script = await openAbcTab();
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(1));
    fireEvent.change(script, { target: { value: 'abc 46.16\n  string 1 "Bar"\n' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply script')); });
    await waitFor(() => expect(swf.ApplyAbcText).toHaveBeenCalledWith(0, 'abc 46.16\n  string 1 "Bar"\n'));
    await waitFor(() => expect(swf.FrameSvg).toHaveBeenCalledTimes(2));
    expect(swf.State).not.toHaveBeenCalled();
  });

  it('shows a refused ABC apply verbatim and keeps the edited draft', async () => {
    stubBridge({ ApplyAbcText: vi.fn(async () => JSON.stringify({ error: 'line 2: unknown instruction frob', status: 'ParseError' })) });
    const script = await openAbcTab();
    fireEvent.change(script, { target: { value: 'frob' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply script')); });
    expect(await screen.findByText('line 2: unknown instruction frob')).toBeTruthy();
    expect((screen.getByLabelText('ABC script') as HTMLTextAreaElement).value).toBe('frob');
  });

  it('keeps Ctrl+Z typed in the ABC script box out of the document Undo', async () => {
    const swf = stubBridge();
    const script = await openAbcTab();
    fireEvent.keyDown(script, { key: 'z', ctrlKey: true });
    expect(swf.Undo).not.toHaveBeenCalled();
    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    await waitFor(() => expect(swf.Undo).toHaveBeenCalledTimes(1));
  });

  it('keeps an unapplied ABC draft when a document undo changes the revision', async () => {
    const swf = stubBridge({
      State: vi.fn()
        .mockResolvedValue(JSON.stringify({ revision: 2, undo: 0, redo: 1, dirty: true })),
    });
    const script = await openAbcTab();
    fireEvent.change(script, { target: { value: 'draft text' } });
    const calls = swf.AbcText.mock.calls.length;
    fireEvent.keyDown(window, { key: 'z', ctrlKey: true });
    await waitFor(() => expect(swf.AbcText.mock.calls.length).toBeGreaterThan(calls));
    expect((screen.getByLabelText('ABC script') as HTMLTextAreaElement).value).toBe('draft text');
  });

  it('replaces the draft with the text Radicle reports after a successful apply', async () => {
    const swf = stubBridge({
      ApplyAbcText: vi.fn(async () => JSON.stringify({ changed: true, revision: 12, undo: 1, redo: 0, dirty: true })),
    });
    const script = await openAbcTab();
    swf.AbcText.mockImplementation(async () => JSON.stringify({ text: 'canonical text' }));
    fireEvent.change(script, { target: { value: 'typed text' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply script')); });
    await waitFor(() => expect((screen.getByLabelText('ABC script') as HTMLTextAreaElement).value).toBe('canonical text'));
    expect((screen.getByText('Apply script') as HTMLButtonElement).disabled).toBe(true);
  });

  it('keeps an apply refusal on screen when a method is picked', async () => {
    stubBridge({ ApplyAbcText: vi.fn(async () => JSON.stringify({ error: 'line 2: unknown instruction frob' })) });
    const script = await openAbcTab();
    fireEvent.change(script, { target: { value: 'frob' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply script')); });
    await act(async () => { fireEvent.click(screen.getByText(/onLoad : void/)); });
    await waitFor(() => expect(screen.getByLabelText('instructions').textContent).toContain('returnvoid'));
    expect(screen.getByText('line 2: unknown instruction frob')).toBeTruthy();
  });

  it('compiles edited ActionScript 3 into the picked method and reports a refusal without losing the source', async () => {
    const swf = stubBridge({
      CompileAbcAs3: vi.fn()
        .mockResolvedValueOnce(JSON.stringify({ error: 'line 1, column 5: expected a value' }))
        .mockResolvedValue(JSON.stringify({ changed: true, revision: 13, undo: 1, redo: 0, dirty: true })),
    });
    await openAbcTab();
    await act(async () => { fireEvent.click(screen.getByText(/onLoad : void/)); });
    const source = screen.getByLabelText('ActionScript 3 source') as HTMLTextAreaElement;
    await waitFor(() => expect(source.value).toContain('function onLoad'));
    expect(swf.Decompile).toHaveBeenCalledWith(0, 'as3', 'method', 0);
    fireEvent.change(source, { target: { value: 'var = 1;' } });
    await act(async () => { fireEvent.click(screen.getByText('Compile AS3')); });
    expect(await screen.findByText('line 1, column 5: expected a value')).toBeTruthy();
    expect(source.value).toBe('var = 1;');
    fireEvent.change(source, { target: { value: 'return;' } });
    await act(async () => { fireEvent.click(screen.getByText('Compile AS3')); });
    await waitFor(() => expect(swf.CompileAbcAs3).toHaveBeenLastCalledWith(0, 0, 'return;'));
    await waitFor(() => expect(swf.Decompile.mock.calls.length).toBeGreaterThan(1));
  });

  it('adds a member to the chosen class and keeps the text when it is refused', async () => {
    const swf = stubBridge();
    swf.EditAbcAs3Class.mockResolvedValueOnce(JSON.stringify({ error: 'no such class' }));
    await openAbcTab();
    const member = screen.getByLabelText('ActionScript 3 class change') as HTMLTextAreaElement;
    fireEvent.change(member, { target: { value: 'public var count:int = 3;' } });
    await act(async () => { fireEvent.click(screen.getByText('Apply class change')); });
    expect(await screen.findByText('no such class')).toBeTruthy();
    expect(member.value).toBe('public var count:int = 3;');
    await act(async () => { fireEvent.click(screen.getByText('Apply class change')); });
    await waitFor(() => expect(swf.EditAbcAs3Class).toHaveBeenLastCalledWith(0, 0, 0, 'public var count:int = 3;'));
    await waitFor(() => expect(member.value).toBe(''));
  });

  it('keeps an unapplied ABC draft when the tab is switched away and back', async () => {
    stubBridge();
    const script = await openAbcTab();
    fireEvent.change(script, { target: { value: 'draft text' } });
    await act(async () => { fireEvent.click(screen.getByRole('tab', { name: 'Stage' })); });
    await act(async () => { fireEvent.click(screen.getByRole('tab', { name: 'ActionScript 3' })); });
    expect((screen.getByLabelText('ABC script') as HTMLTextAreaElement).value).toBe('draft text');
    expect((screen.getByText('Apply script') as HTMLButtonElement).disabled).toBe(false);
  });

  it('asks before closing with unsaved changes and keeps the document when refused', async () => {
    stubBridge({ Open: vi.fn(async () => JSON.stringify({ revision: 1, undo: 1, redo: 0, dirty: true })) });
    const onClose = vi.fn();
    render(<SwfPanel onClose={onClose} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    confirm.mockResolvedValueOnce(false);
    fireEvent.click(screen.getByText('Close'));
    await waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    expect(onClose).not.toHaveBeenCalled();
    expect(screen.getByText('Unsaved changes')).toBeTruthy();
  });

  it('closes a clean document without asking', async () => {
    stubBridge();
    const onClose = vi.fn();
    render(<SwfPanel onClose={onClose} />);
    fireEvent.click(screen.getByText('Close'));
    await waitFor(() => expect(onClose).toHaveBeenCalledTimes(1));
    expect(confirm).not.toHaveBeenCalled();
  });

  it('asks before Browse or Open replaces a dirty document', async () => {
    const swf = stubBridge({
      Open: vi.fn(async () => JSON.stringify({ revision: 1, undo: 1, redo: 0, dirty: true })),
      BrowseForFile: vi.fn(async () => 'Interface/Other.swf'),
    });
    render(<SwfPanel onClose={() => {}} />);
    fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    expect(swf.Open).toHaveBeenCalledTimes(1);
    confirm.mockResolvedValue(false);
    await act(async () => { fireEvent.click(screen.getByText('Open')); });
    await waitFor(() => expect(confirm).toHaveBeenCalledTimes(1));
    await act(async () => { fireEvent.click(screen.getByText('Open file…')); });
    await waitFor(() => expect(confirm).toHaveBeenCalledTimes(2));
    expect(swf.Open).toHaveBeenCalledTimes(1);
  });
});

// Detects: the trace button sending smoothing in pixels where the host reads tenths, or keeping a refusal quiet.
it('imports a PNG as a vector shape and reports a refusal', async () => {
  const ImportBitmap = vi.fn<(path: string, colours: number, tenths: number) => Promise<string>>(async () =>
    JSON.stringify({ changed: true, revision: 11, undo: 1, redo: 0, dirty: true }));
  stubBridge({ ImportBitmap });
  render(<SwfPanel onClose={() => {}} />);
  fireEvent.change(screen.getByPlaceholderText(PATH_HINT), { target: { value: 'Interface/Test.swf' } });
  await act(async () => { fireEvent.click(screen.getByText('Open')); });
  fireEvent.change(screen.getByLabelText('Image file'), { target: { value: 'C:/Data/icon.png' } });
  await act(async () => { fireEvent.click(screen.getByText('Trace onto frame 1')); });
  expect(ImportBitmap).toHaveBeenCalledWith('C:/Data/icon.png', 16, 8);

  ImportBitmap.mockResolvedValueOnce(JSON.stringify({ error: 'the image is not a PNG' }));
  fireEvent.change(screen.getByLabelText('Image file'), { target: { value: 'C:/Data/icon.png' } });
  await act(async () => { fireEvent.click(screen.getByText('Trace onto frame 1')); });
  expect(await screen.findByText(/the image is not a PNG/)).toBeTruthy();
});

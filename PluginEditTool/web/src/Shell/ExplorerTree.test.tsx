import { act, cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import type { AppInterop } from '../core/backend';
import ExplorerTree, { type RecordNode } from './ExplorerTree';
import { RECORD_DRAG_MIME, draggedRecord } from '../panels/record/recordDragDrop';

const group = (Key: string): RecordNode => ({
  Key, ConflictStatus: 0, IsRecordNode: false, HasChildren: true, FilePath: '',
});

afterEach(cleanup);

it('refetches expanded children when the node object is replaced and keeps the node expanded', async () => {
  const GetChildren = vi.fn()
    .mockResolvedValueOnce(JSON.stringify([group('CLMT (1)')]))
    .mockResolvedValueOnce(JSON.stringify([group('CLMT (2)')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => (
    <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />
  );
  const { container, rerender } = render(tree(root));

  fireEvent.click(screen.getByText('W0.esp'));
  expect(await screen.findByText('CLMT (1)')).toBeTruthy();

  rerender(tree({ ...root }));
  expect(await screen.findByText('CLMT (2)')).toBeTruthy();
  expect(screen.queryByText('CLMT (1)')).toBeNull();
  expect(container.querySelector('.tree-children')).not.toBeNull();
  expect(GetChildren).toHaveBeenCalledTimes(2);
  expect(GetChildren).toHaveBeenLastCalledWith('W0.esp');
});

it('opens the plugin File Header from the row under a plugin node', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([group('CLMT (1)')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const onOpenFileHeader = vi.fn();
  render(<ExplorerTree path="W0.esp" node={group('W0.esp')} backend={backend} onOpenRecord={vi.fn()}
    onOpenFileHeader={onOpenFileHeader} />);

  fireEvent.click(screen.getByText('W0.esp'));
  fireEvent.click(await screen.findByText('File Header'));
  expect(onOpenFileHeader).toHaveBeenCalledWith('W0.esp');
});

it('does not refetch when rerendered with the same node object', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([group('CLMT (1)')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => (
    <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />
  );
  const { rerender } = render(tree(root));

  fireEvent.click(screen.getByText('W0.esp'));
  expect(await screen.findByText('CLMT (1)')).toBeTruthy();

  rerender(tree(root));
  expect(screen.getByText('CLMT (1)')).toBeTruthy();
  expect(GetChildren).toHaveBeenCalledTimes(1);
});

it('ignores a refresh response that arrives after a newer refresh', async () => {
  const pending: Array<(json: string) => void> = [];
  const later = () => new Promise<string>(resolve => { pending.push(resolve); });
  const GetChildren = vi.fn()
    .mockResolvedValueOnce(JSON.stringify([group('CLMT (1)')]))
    .mockImplementationOnce(later)
    .mockImplementationOnce(later);
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => (
    <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />
  );
  const { rerender } = render(tree(root));

  fireEvent.click(screen.getByText('W0.esp'));
  expect(await screen.findByText('CLMT (1)')).toBeTruthy();

  rerender(tree({ ...root }));
  rerender(tree({ ...root }));
  expect(GetChildren).toHaveBeenCalledTimes(3);

  await act(async () => { pending[1](JSON.stringify([group('CLMT (3)')])); });
  await act(async () => { pending[0](JSON.stringify([group('CLMT (2)')])); });
  expect(screen.getByText('CLMT (3)')).toBeTruthy();
  expect(screen.queryByText('CLMT (2)')).toBeNull();
});

it('clears expanded children when the refreshed node reports no children', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([group('CLMT (1)')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => (
    <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />
  );
  const { rerender } = render(tree(root));

  fireEvent.click(screen.getByText('W0.esp'));
  expect(await screen.findByText('CLMT (1)')).toBeTruthy();

  rerender(tree({ ...root, HasChildren: false }));
  expect(screen.queryByText('CLMT (1)')).toBeNull();
  expect(GetChildren).toHaveBeenCalledTimes(1);
});

it('drops an in-flight fetch when the node is collapsed and refetches on re-expand', async () => {
  const pending: Array<(json: string) => void> = [];
  const later = () => new Promise<string>(resolve => { pending.push(resolve); });
  const GetChildren = vi.fn()
    .mockImplementationOnce(later)
    .mockResolvedValueOnce(JSON.stringify([group('CLMT (2)')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => (
    <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />
  );
  const { container } = render(tree(root));

  fireEvent.click(screen.getByText('W0.esp'));
  fireEvent.click(screen.getByText('W0.esp'));
  await act(async () => { pending[0](JSON.stringify([group('CLMT (1)')])); });
  expect(screen.queryByText('CLMT (1)')).toBeNull();
  expect(container.querySelector('.tree-loading')).toBeNull();

  fireEvent.click(screen.getByText('W0.esp'));
  expect(screen.queryByText('CLMT (1)')).toBeNull();
  expect(await screen.findByText('CLMT (2)')).toBeTruthy();
  expect(GetChildren).toHaveBeenCalledTimes(2);
  expect(GetChildren).toHaveBeenLastCalledWith('W0.esp');
});

it('removes stale children when an expanded branch refresh fails', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([group('Old record')]))
    .mockRejectedValueOnce(new Error('refresh failed'));
  const backend = { GetChildren } as unknown as AppInterop;
  const root = group('W0.esp');
  const tree = (node: RecordNode) => <ExplorerTree path="W0.esp" node={node} backend={backend} onOpenRecord={vi.fn()} />;
  const { rerender } = render(tree(root));
  fireEvent.click(screen.getByText('W0.esp'));
  expect(await screen.findByText('Old record')).toBeTruthy();
  rerender(tree({ ...root }));
  expect(await screen.findByTitle('refresh failed')).toBeTruthy();
  expect(screen.queryByText('Old record')).toBeNull();
});

it('reports a plugin row right-click with its position and ignores child groups', async () => {
  const GetChildren = vi.fn().mockResolvedValue(JSON.stringify([group('WEAP (2)')]));
  const onPluginContextMenu = vi.fn();
  render(<ExplorerTree path="W0.esp" node={group('W0.esp')} backend={{ GetChildren } as unknown as AppInterop}
    onOpenRecord={vi.fn()} onPluginContextMenu={onPluginContextMenu} />);

  fireEvent.click(screen.getByText('W0.esp'));
  fireEvent.contextMenu(await screen.findByText('WEAP (2)'));
  expect(onPluginContextMenu).not.toHaveBeenCalled();

  fireEvent.contextMenu(screen.getByText('W0.esp'), { clientX: 12, clientY: 34 });
  expect(onPluginContextMenu).toHaveBeenCalledWith('W0.esp', 12, 34);
});

it('does not intercept the right-click when no plugin menu handler is given', () => {
  render(<ExplorerTree path="W0.esp" node={group('W0.esp')} backend={{ GetChildren: vi.fn() } as unknown as AppInterop}
    onOpenRecord={vi.fn()} />);
  expect(fireEvent.contextMenu(screen.getByText('W0.esp'))).toBe(true);
});

it('marks the active file on its plugin row only', () => {
  localStorage.setItem('fo4ide.activeFile', 'w0.esp');
  const backend = { GetChildren: vi.fn() } as unknown as AppInterop;
  const row = (name: string) => <ExplorerTree path={name} node={group(name)} backend={backend} onOpenRecord={vi.fn()}
    onPluginContextMenu={vi.fn()} />;
  render(<>{row('W0.esp')}{row('Other.esp')}</>);
  expect(screen.getAllByTitle('Active file')).toHaveLength(1);
  localStorage.clear();
});

const recordNode = (Key: string): RecordNode => ({ Key, ConflictStatus: 0, IsRecordNode: true, HasChildren: false, FilePath: '' });

it('Delete on a focused record row asks the workspace to remove that record', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([recordNode('Raider [NPC_:000800]')]));
  const backend = { GetChildren } as unknown as AppInterop;
  const onDeleteRecord = vi.fn();
  render(<ExplorerTree path="W0.esp" node={group('W0.esp')} backend={backend} onOpenRecord={vi.fn()} onDeleteRecord={onDeleteRecord} />);

  fireEvent.click(screen.getByText('W0.esp'));
  const row = (await screen.findByText('Raider [NPC_:000800]')).closest('.tree-row') as HTMLElement;
  fireEvent.keyDown(row, { key: 'Enter' });
  expect(onDeleteRecord).not.toHaveBeenCalled();
  fireEvent.keyDown(row, { key: 'Delete' });
  expect(onDeleteRecord).toHaveBeenCalledWith('W0.esp\\Raider [NPC_:000800]', expect.objectContaining({ Key: 'Raider [NPC_:000800]' }));
  fireEvent.keyDown(screen.getByText('W0.esp').closest('.tree-row')!, { key: 'Delete' });
  expect(onDeleteRecord).toHaveBeenCalledTimes(1);
});

it('gives the top-level row the tab stop and moves focus between rows with the arrow keys', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([recordNode('A [NPC_:000800]'), recordNode('B [NPC_:000801]')]));
  const onOpenRecord = vi.fn();
  render(<>
    <ExplorerTree path="W0.esp" node={group('W0.esp')} backend={{ GetChildren } as unknown as AppInterop} onOpenRecord={onOpenRecord} />
    <ExplorerTree path="W1.esp" node={group('W1.esp')} backend={{ GetChildren } as unknown as AppInterop} onOpenRecord={onOpenRecord} tabStop={false} />
  </>);
  const rowOf = (text: string) => screen.getByText(text).closest('.tree-row') as HTMLElement;
  const plugin = rowOf('W0.esp');
  expect([plugin.tabIndex, rowOf('W1.esp').tabIndex]).toEqual([0, -1]);

  plugin.focus();
  fireEvent.keyDown(plugin, { key: 'ArrowRight' });
  await screen.findByText('A [NPC_:000800]');
  expect(rowOf('A [NPC_:000800]').tabIndex).toBe(-1);
  fireEvent.keyDown(plugin, { key: 'ArrowDown' });
  expect(document.activeElement).toBe(rowOf('A [NPC_:000800]'));
  fireEvent.keyDown(document.activeElement!, { key: 'ArrowDown' });
  expect(document.activeElement).toBe(rowOf('B [NPC_:000801]'));
  fireEvent.keyDown(document.activeElement!, { key: 'ArrowDown' });
  expect(document.activeElement).toBe(rowOf('W1.esp'));
  fireEvent.keyDown(document.activeElement!, { key: 'ArrowUp' });
  fireEvent.keyDown(document.activeElement!, { key: 'Enter' });
  expect(onOpenRecord).toHaveBeenCalledWith('W0.esp\\B [NPC_:000801]', expect.objectContaining({ Key: 'B [NPC_:000801]' }));
  fireEvent.keyDown(plugin, { key: 'ArrowLeft' });
  expect(screen.queryByText('A [NPC_:000800]')).toBeNull();
});

it('drags a record row with its own MIME type and path, and never a group row', async () => {
  const GetChildren = vi.fn().mockResolvedValueOnce(JSON.stringify([recordNode('Ghoul [RACE:000900]')]));
  render(<ExplorerTree path="W0.esp" node={group('W0.esp')} backend={{ GetChildren } as unknown as AppInterop} onOpenRecord={vi.fn()} />);
  expect((screen.getByText('W0.esp').closest('.tree-row') as HTMLElement).getAttribute('draggable')).toBeNull();
  fireEvent.click(screen.getByText('W0.esp'));
  const row = (await screen.findByText('Ghoul [RACE:000900]')).closest('.tree-row') as HTMLElement;
  const dataTransfer = { setData: vi.fn(), effectAllowed: '' };
  fireEvent.dragStart(row, { dataTransfer });
  const rec = { path: 'W0.esp\\Ghoul [RACE:000900]', key: 'Ghoul [RACE:000900]' };
  expect([dataTransfer.setData.mock.calls[0], dataTransfer.effectAllowed, draggedRecord()]).toEqual([[RECORD_DRAG_MIME, JSON.stringify(rec)], 'link', rec]);
  fireEvent.dragEnd(row, { dataTransfer });
  expect(draggedRecord()).toBeNull();
});

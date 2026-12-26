import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import type { CellListItem } from '../../core/backend';
import CellListMenu from './CellListMenu';
import type { CellListActions } from './patch/cellListActions';

function item(interior: boolean): CellListItem {
  return {
    formKey: '0000A001:Fallout4.esm', editorId: interior ? 'Vault111' : 'Wilderness', name: '', plugin: 'Fallout4.esm', interior,
    worldspaceFormKey: interior ? null : '0000003C:Fallout4.esm', worldspaceEditorId: '', worldspaceName: '', gridX: null, gridY: null,
  };
}

function actions(): CellListActions {
  return {
    canCreate: true, canDuplicate: true, canRename: true, canDelete: true, canCreateWorldspace: true,
    newInteriorCell: vi.fn(async () => {}),
    newWorldspace: vi.fn(async () => {}),
    deleteCell: vi.fn(async () => {}),
    duplicateCell: vi.fn(async () => {}),
    renameCell: vi.fn(async () => {}),
  };
}

afterEach(cleanup);

it('runs duplicate and rename on the clicked interior cell and closes the menu', () => {
  const acts = actions();
  const onClose = vi.fn();
  const target = item(true);
  render(<CellListMenu menu={{ item: target, x: 1, y: 2 }} actions={acts} busy={false} onClose={onClose} />);
  fireEvent.click(screen.getByText(/Duplicate cell/));
  expect(acts.duplicateCell).toHaveBeenCalledExactlyOnceWith(target);
  fireEvent.click(screen.getByText(/Rename cell/));
  expect(acts.renameCell).toHaveBeenCalledExactlyOnceWith(target);
  expect(onClose).toHaveBeenCalled();
});

it('offers only a new interior cell on empty space and keeps duplicate off for exterior cells', () => {
  const acts = actions();
  const { unmount } = render(<CellListMenu menu={{ item: null, x: 1, y: 2 }} actions={acts} busy={false} onClose={() => {}} />);
  expect(screen.queryByText(/Duplicate cell/)).toBeNull();
  fireEvent.click(screen.getByText(/New interior cell/));
  expect(acts.newInteriorCell).toHaveBeenCalledOnce();
  unmount();

  render(<CellListMenu menu={{ item: item(false), x: 1, y: 2 }} actions={acts} busy={false} onClose={() => {}} />);
  const duplicate = screen.getByText(/Duplicate cell/).closest('button')!;
  expect(duplicate.disabled).toBe(true);
  expect(duplicate.title).toMatch(/Only interior cells/);
  expect(screen.getByText(/Rename cell/).closest('button')!.disabled).toBe(false);
});

it('runs delete on the clicked cell, offers a new worldspace anywhere, and keeps delete off for persistent cells', () => {
  const acts = actions();
  const target = item(true);
  const { unmount } = render(<CellListMenu menu={{ item: target, x: 1, y: 2 }} actions={acts} busy={false} onClose={() => {}} />);
  fireEvent.click(screen.getByText(/Delete cell/));
  expect(acts.deleteCell).toHaveBeenCalledExactlyOnceWith(target);
  fireEvent.click(screen.getByText(/New worldspace/));
  expect(acts.newWorldspace).toHaveBeenCalledOnce();
  unmount();

  render(<CellListMenu menu={{ item: { ...item(false), persistent: true }, x: 1, y: 2 }} actions={acts} busy={false} onClose={() => {}} />);
  const remove = screen.getByText(/Delete cell/).closest('button')!;
  expect(remove.disabled).toBe(true);
  expect(remove.title).toMatch(/persistent cell goes with the worldspace/);
});

it('closes on Escape', () => {
  const onClose = vi.fn();
  render(<CellListMenu menu={{ item: null, x: 1, y: 2 }} actions={actions()} busy={false} onClose={onClose} />);
  fireEvent.keyDown(window, { key: 'Escape' });
  expect(onClose).toHaveBeenCalled();
});

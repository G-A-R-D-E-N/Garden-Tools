import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import RecordsWorkspace, { type RecordsWorkspaceProps } from './RecordsWorkspace';

vi.mock('./ExplorerTree', () => ({
  default: ({ onOpenFileHeader, onPluginContextMenu }: {
    onOpenFileHeader: (plugin: string) => void;
    onPluginContextMenu: (plugin: string, x: number, y: number) => void;
  }) => (
    <>
      <button type="button" onClick={() => onOpenFileHeader('A.esp')}>Open header</button>
      <button type="button" onClick={() => onPluginContextMenu('A.esp', 5, 6)}>Plugin menu</button>
    </>
  ),
}));
vi.mock('../panels/plugin/MastersPanel', () => ({ default: () => <div data-testid="masters" /> }));

afterEach(cleanup);

const workspace = (recordLoading: boolean) => (
  <DialogProvider><RecordsWorkspace {...{ treeMode: 'files', plugins: [{ Key: 'A.esp' }], favourites: [], recSel: {}, recPicked: [],
    conflictSel: {}, mcpFeed: [], recordTab: 'grid', openRecords: [], activeKey: '', openRecord: null, recordLoading,
    search: '', onReloadMatrix: async () => {},
  } as unknown as RecordsWorkspaceProps} /></DialogProvider>
);

it('closes the File Header pane when a record starts opening from any source (regression: header stayed over a record opened from search)', () => {
  const { rerender } = render(workspace(false));
  fireEvent.click(screen.getByRole('button', { name: 'Open header' }));
  expect(screen.getByTestId('masters')).toBeTruthy();
  rerender(workspace(true));
  expect(screen.queryByTestId('masters')).toBeNull();
});

it('opens the plugin menu for the right-clicked plugin and the File menu from the action bar', () => {
  render(workspace(false));
  fireEvent.click(screen.getByRole('button', { name: 'Plugin menu' }));
  expect(screen.getByText('Plugin: A.esp')).toBeTruthy();
  expect(screen.getByRole('menuitem', { name: /Close plugin/ })).toBeTruthy();
  fireEvent.keyDown(window, { key: 'Escape' });
  expect(screen.queryByRole('menuitem')).toBeNull();

  fireEvent.click(screen.getByRole('button', { name: 'File' }));
  expect(screen.getByRole('menuitem', { name: /New plugin/ })).toBeTruthy();
  expect(screen.getByRole('menuitem', { name: /Load additional plugin/ })).toBeTruthy();
  fireEvent.click(screen.getByRole('button', { name: 'File' }));
  expect(screen.queryByRole('menuitem')).toBeNull();
});

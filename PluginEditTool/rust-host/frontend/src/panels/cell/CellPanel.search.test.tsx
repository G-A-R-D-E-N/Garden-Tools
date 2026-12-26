import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import CellPanel from './CellPanel';

const searchCells = vi.hoisted(() => vi.fn(async (query: string) => {
  if (query === 'Prydwen') {
    return JSON.stringify([
      {
        FormKey: '00043B3C:Fallout4.esm',
        EditorID: 'PrydwenHull01',
        Name: 'The Prydwen Main Deck',
        Type: 'CELL',
        Plugin: 'Fallout4.esm',
      },
    ]);
  }
  return JSON.stringify([
    {
      FormKey: '00024B89:Fallout4.esm',
      EditorID: 'CroupManor01',
      Name: 'Croup Manor',
      Type: 'CELL',
      Plugin: 'Fallout4.esm',
    },
  ]);
}));

const cell = vi.hoisted(() => ({
  GetPlugins: async () => '["Fallout4.esm"]',
  SearchCells: searchCells,
  SearchWorldspaces: async () => '[]',
}));

vi.mock('../../core/backend', () => ({ getCell: () => cell, getBackend: () => ({}) }));
vi.mock('../../core/useDialogs', () => ({ useDialogs: () => ({ pickPlugin: vi.fn() }) }));
vi.mock('./viewport/CellViewport', () => ({ default: () => null }));

afterEach(() => {
  cleanup();
  localStorage.clear();
  searchCells.mockClear();
});

it('filters By name results when typing Prydwen and clears the loading spinner', async () => {
  const { container } = render(<CellPanel onClose={() => {}} />);

  expect(await screen.findByText('CroupManor01')).toBeTruthy();
  expect(searchCells).toHaveBeenCalledWith('', 30);

  const input = screen.getByPlaceholderText(/Search cells/);
  fireEvent.change(input, { target: { value: 'Prydwen' } });

  expect(await screen.findByText('PrydwenHull01')).toBeTruthy();
  expect(searchCells).toHaveBeenCalledWith('Prydwen', 30);
  expect(screen.queryByText('CroupManor01')).toBeNull();
  await waitFor(() => {
    expect(container.querySelector('.cell-dropdown-spinner')).toBeNull();
  });
});

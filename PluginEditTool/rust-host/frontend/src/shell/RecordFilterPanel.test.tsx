import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import RecordFilterPanel from './RecordFilterPanel';

const search = vi.fn();
const hit = (FormKey: string, EditorID: string, Plugin: string) => ({ FormKey, EditorID, Type: 'WEAP', Plugin });

beforeEach(() => {
  search.mockReset().mockResolvedValue(JSON.stringify([hit('000800:A.esp', 'Gun', 'A.esp')]));
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: { SearchRecords: search } } } });
});
afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

const renderPanel = (onOpenHit = vi.fn(async () => {}), onClose = vi.fn()) => {
  render(<RecordFilterPanel plugins={['A.esp', 'B.esp']} onOpenHit={onOpenHit} onClose={onClose} />);
  return { onOpenHit, onClose };
};

it('does not query until a criterion is set', async () => {
  renderPanel();
  expect(screen.getByText('Pick at least one criterion, or use a preset.')).toBeTruthy();
  await new Promise(r => setTimeout(r, 350));
  expect(search).not.toHaveBeenCalled();
});

it('queries natively with the typed signatures, plugin, category and role', async () => {
  renderPanel();
  fireEvent.change(screen.getByLabelText('Signatures'), { target: { value: 'weap, npc_' } });
  fireEvent.change(screen.getByLabelText('Plugin'), { target: { value: 'B.esp' } });
  fireEvent.click(screen.getByLabelText('Conflict'));
  fireEvent.click(screen.getByLabelText('Conflict loses'));
  await waitFor(() => expect(search).toHaveBeenCalled());
  const args = search.mock.calls.at(-1)!;
  expect(args[1]).toBe('WEAP,NPC_');
  expect(args[7]).toBe('conflict');
  expect(args[11]).toBe('loses');
  expect(args[12]).toBe('B.esp');
  expect(await screen.findByText('Gun')).toBeTruthy();
});

it('does not query a signature that is not four characters', async () => {
  renderPanel();
  fireEvent.change(screen.getByLabelText('Signatures'), { target: { value: 'NPC' } });
  expect(screen.getByText('A signature is four characters, such as NPC_.')).toBeTruthy();
  await new Promise(r => setTimeout(r, 350));
  expect(search).not.toHaveBeenCalled();
});

it('Show conflicts only and Filter for cleaning set their criteria', async () => {
  renderPanel();
  fireEvent.click(screen.getByRole('button', { name: 'Show conflicts only' }));
  await waitFor(() => expect(search).toHaveBeenCalled());
  expect(search.mock.calls.at(-1)![11]).toBe('identical_to_master_wins,wins,loses');
  fireEvent.click(screen.getByRole('button', { name: 'Filter for cleaning' }));
  await waitFor(() => expect(search.mock.calls.at(-1)![11]).toBe(''));
  const args = search.mock.calls.at(-1)!;
  expect([args[13], args[14]]).toEqual([true, true]);
  expect((screen.getByLabelText('Deleted records') as HTMLInputElement).checked).toBe(true);
});

it('opens a hit and Remove Filter clears the criteria and closes the panel', async () => {
  const { onOpenHit, onClose } = renderPanel();
  fireEvent.change(screen.getByLabelText('EditorID or name'), { target: { value: 'gun' } });
  fireEvent.click(await screen.findByText('Gun'));
  expect(onOpenHit).toHaveBeenCalledWith(expect.objectContaining({ FormKey: '000800:A.esp' }));
  fireEvent.click(screen.getByRole('button', { name: /Remove Filter/ }));
  expect(onClose).toHaveBeenCalled();
  expect((screen.getByLabelText('EditorID or name') as HTMLInputElement).value).toBe('');
});

it('shows the backend error, and pages past the cap with Show more', async () => {
  search.mockRejectedValueOnce(new Error('boom'));
  renderPanel();
  fireEvent.change(screen.getByLabelText('EditorID or name'), { target: { value: 'x' } });
  expect((await screen.findByRole('alert')).textContent).toContain('boom');
  const page = (from: number, length: number) =>
    JSON.stringify(Array.from({ length }, (_, i) => hit(`${from + i}:A.esp`, `R${from + i}`, 'A.esp')));
  search.mockResolvedValueOnce(page(0, 500)).mockResolvedValueOnce(page(500, 3));
  fireEvent.change(screen.getByLabelText('EditorID or name'), { target: { value: 'xy' } });
  fireEvent.click(await screen.findByRole('button', { name: 'Show 500 more' }));
  expect(await screen.findByText('R502')).toBeTruthy();
  expect(search.mock.calls.at(-1)![15]).toBe(500);
  expect(screen.getByText(/FILTERED RECORDS \(503\)/)).toBeTruthy();
  expect(screen.queryByRole('button', { name: 'Show 500 more' })).toBeNull();
});

it('Detects: Show more during a pending edit paging the new filter onto the old rows', async () => {
  const page = (length: number) => JSON.stringify(Array.from({ length }, (_, i) => hit(`${i}:A.esp`, `R${i}`, 'A.esp')));
  search.mockResolvedValueOnce(page(500));
  renderPanel();
  fireEvent.change(screen.getByLabelText('EditorID or name'), { target: { value: 'x' } });
  await screen.findByRole('button', { name: 'Show 500 more' });
  const calls = search.mock.calls.length;
  fireEvent.change(screen.getByLabelText('EditorID or name'), { target: { value: 'xz' } });
  expect(screen.queryByRole('button', { name: 'Show 500 more' })).toBeNull();
  expect(search.mock.calls.length).toBe(calls);
});

it('filters by record flags and base object types', async () => {
  renderPanel();
  fireEvent.click(screen.getByLabelText('Persistent'));
  fireEvent.click(screen.getByLabelText('Injected'));
  fireEvent.change(screen.getByLabelText('Base object types'), { target: { value: 'stat door' } });
  await waitFor(() => expect(search.mock.calls.at(-1)?.[17]).toBe('STAT,DOOR'));
  const args = search.mock.calls.at(-1)!;
  expect([args[15], args[16]]).toEqual([0, 'persistent,injected']);
  fireEvent.change(screen.getByLabelText('Base object types'), { target: { value: 'STA' } });
  expect(screen.getByText('A base object type is four characters, such as STAT.')).toBeTruthy();
});

import { act, renderHook } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { useTreeRecordDelete } from './useTreeRecordDelete';

const confirm = vi.hoisted(() => vi.fn());
vi.mock('../core/useDialogs', () => ({ useDialogs: () => ({ confirm }) }));

const node = { Key: 'Raider', ConflictStatus: 0, IsRecordNode: true, HasChildren: false, FilePath: '' };
const OpenRecord = vi.fn(async () => '000800:Master.esm');
const DeleteRecord = vi.fn(async () => 'Deleted');
const onError = vi.fn();
const onDeleted = vi.fn();

beforeEach(() => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { appInterop: { OpenRecord }, backend: { DeleteRecord } } } });
  confirm.mockResolvedValue(true);
});
afterEach(() => { vi.unstubAllGlobals(); vi.clearAllMocks(); });

const run = async () => {
  const { result } = renderHook(() => useTreeRecordDelete(onError, onDeleted));
  await act(async () => { await result.current('Patch.esp\\NPC_ (1)\\Raider', node); });
};

it('confirms, then removes the record from the plugin named by the first path segment', async () => {
  await run();
  expect(confirm).toHaveBeenCalledWith(expect.objectContaining({ danger: true, message: expect.stringContaining('Patch.esp') }));
  expect(DeleteRecord).toHaveBeenCalledWith('Patch.esp', '000800:Master.esm');
  expect(onDeleted).toHaveBeenCalledWith('000800:Master.esm', 'Patch.esp');
});

it('deletes nothing when the confirmation is declined', async () => {
  confirm.mockResolvedValue(false);
  await run();
  expect(DeleteRecord).not.toHaveBeenCalled();
  expect(onDeleted).not.toHaveBeenCalled();
});

it('reports the backend refusal, for example a read-only master', async () => {
  DeleteRecord.mockRejectedValueOnce(new Error('Plugin is read-only'));
  await run();
  expect(onError).toHaveBeenCalledWith(expect.stringContaining('read-only'));
  expect(onDeleted).not.toHaveBeenCalled();
});

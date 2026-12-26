import { fireEvent, renderHook } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { CellHost, CellPlacedReference } from '../../../core/hosts/cell';
import { useReferenceClipboard } from './useReferenceClipboard';
import { clearCopiedReferences, clipboardKey, copiedReferences, copyReferences, parsePasteReply, pasteItems } from './referenceClipboard';

const ref = (formKey: string, x: number, rz = 0): CellPlacedReference => ({
  formKey, editorId: formKey === '0A1:Base.esm' ? 'Crate' : undefined, recordType: 'REFR', baseFormKey: '0B1:Base.esm', baseEditorId: 'BoxBase',
  modelPath: null, position: { x, y: 5, z: 1 }, rotation: { x: 0, y: 0, z: rz }, scale: 1,
});

afterEach(() => clearCopiedReferences());

describe('reference clipboard', () => {
  it('reads Ctrl+C, Ctrl+V and Ctrl+Shift+V and ignores other chords', () => {
    const key = (k: string, extra: Partial<KeyboardEvent> = {}) =>
      clipboardKey({ key: k, ctrlKey: true, metaKey: false, altKey: false, shiftKey: false, repeat: false, ...extra });
    expect(key('c')).toBe('copy');
    expect(key('v')).toBe('paste');
    expect(key('V', { shiftKey: true })).toBe('paste-in-place');
    expect(key('c', { shiftKey: true })).toBeNull();
    expect(key('v', { altKey: true })).toBeNull();
    expect(key('v', { repeat: true })).toBeNull();
    expect(key('v', { ctrlKey: false })).toBeNull();
    expect(key('v', { ctrlKey: false, metaKey: true })).toBe('paste');
  });

  it('copies only the selected references and keeps the last copy when nothing is selected', () => {
    const refs = [ref('0A1:Base.esm', 0), ref('0A2:Base.esm', 10), ref('0A3:Base.esm', 20)];
    expect(copyReferences(refs, ['0A1:Base.esm', '0A3:Base.esm']).map(r => r.label)).toEqual(['Crate', 'BoxBase']);
    expect(copyReferences(refs, [])).toEqual([]);
    expect(copiedReferences().map(r => r.formKey)).toEqual(['0A1:Base.esm', '0A3:Base.esm']);
  });

  // Detects: a paste at a point that drops the group's offsets or rotations, or a paste in place that moves anything.
  it('moves the group centre to the paste point and keeps offsets and rotations, or keeps coordinates in place', () => {
    const copied = copyReferences([ref('0A1:Base.esm', 0, 0.5), ref('0A2:Base.esm', 10, 1)], ['0A1:Base.esm', '0A2:Base.esm']);
    expect(pasteItems(copied, { x: 100, y: 0, z: 0 })).toEqual([
      { formKey: '0A1:Base.esm', x: 95, y: 0, z: 0, rx: 0, ry: 0, rz: 0.5 },
      { formKey: '0A2:Base.esm', x: 105, y: 0, z: 0, rx: 0, ry: 0, rz: 1 },
    ]);
    expect(pasteItems(copied, null)).toEqual([
      { formKey: '0A1:Base.esm', x: 0, y: 5, z: 1, rx: 0, ry: 0, rz: 0.5 },
      { formKey: '0A2:Base.esm', x: 10, y: 5, z: 1, rx: 0, ry: 0, rz: 1 },
    ]);
    expect(pasteItems([], null)).toEqual([]);
  });

  it('reads the new form keys from the paste reply in order', () => {
    expect(parsePasteReply(JSON.stringify({ pasted: [{ formKey: 'a', newFormKey: 'x' }, { formKey: 'b', newFormKey: 'y' }] }))).toEqual(['x', 'y']);
    expect(parsePasteReply('{}')).toEqual([]);
  });

  // Detects: Ctrl+V that centres the paste on the view instead of the point the cell view gives for the mouse.
  it('centres a Ctrl+V paste on the paste point the cell view gives', async () => {
    const refs = [ref('0A1:Base.esm', 0), ref('0A2:Base.esm', 10)];
    copyReferences(refs, ['0A1:Base.esm', '0A2:Base.esm']);
    const paste = vi.fn<(...args: unknown[]) => Promise<string>>(async () => JSON.stringify({ pasted: [] }));
    const editSelected = vi.fn(async (_label: string, _from: string | null, act: (c: CellHost, patch: string) => Promise<string | null>) => {
      await act({ PastePlacedReferences: paste } as unknown as CellHost, 'Patch.esp');
      return true;
    });
    renderHook(() => useReferenceClipboard({
      references: refs, selectionKeys: [], cellKey: '0C1:Base.esm', editSelected, log: vi.fn(), onPasted: vi.fn(),
      pastePoint: () => ({ x: 300, y: 40, z: 7 }),
    }));
    fireEvent.keyDown(window, { key: 'v', ctrlKey: true });
    await vi.waitFor(() => expect(paste).toHaveBeenCalledTimes(1));
    expect(paste).toHaveBeenLastCalledWith('Patch.esp', '0C1:Base.esm', [
      expect.objectContaining({ formKey: '0A1:Base.esm', x: 295, y: 40, z: 7 }),
      expect.objectContaining({ formKey: '0A2:Base.esm', x: 305, y: 40, z: 7 }),
    ]);
  });
});

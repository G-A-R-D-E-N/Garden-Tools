import { act, cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import FindTextModal from './FindTextModal';
import { fieldLabel, parseFindAnswer } from './findText';
import { useFindTextShortcut } from './useFindTextShortcut';

describe('FindTextModal', () => {
  const recordAnswer = JSON.stringify({
    Hits: [{ FormKey: '000810:Base.esm', EditorID: 'TargetStatic', Type: 'STAT', Plugin: 'Base.esm', Field: 'KYWD\\Notes', Excerpt: 'a gadget note' }],
    Truncated: false, Cancelled: false, Scanned: 10,
  });
  const sourceAnswer = JSON.stringify({
    Hits: [{ Path: 'C:\\Scripts\\Alpha.psc', Script: 'Alpha', Line: 12, Text: 'Debug.Trace("gadget")' }],
    Truncated: true, Cancelled: false, Scanned: 3,
  });

  let backend: { FindText: ReturnType<typeof vi.fn>; CancelFindText: ReturnType<typeof vi.fn> };
  let papyrus: { FindText: ReturnType<typeof vi.fn>; CancelFindText: ReturnType<typeof vi.fn> };

  const host = () => vi.stubGlobal('chrome', { webview: { addEventListener: vi.fn(), removeEventListener: vi.fn(), hostObjects: { backend, papyrus } } });

  beforeEach(() => {
    backend = { FindText: vi.fn(async () => recordAnswer), CancelFindText: vi.fn(async () => '') };
    papyrus = { FindText: vi.fn(async () => sourceAnswer), CancelFindText: vi.fn(async () => '') };
    host();
  });
  afterEach(() => { cleanup(); vi.unstubAllGlobals(); });

  const search = (text: string) => {
    fireEvent.change(screen.getByLabelText('Text to find'), { target: { value: text } });
    fireEvent.click(screen.getByRole('button', { name: 'Find' }));
  };

  describe('FindTextModal', () => {
    it('shows record and Papyrus matches and opens the record in its plugin', async () => {
      const onOpen = vi.fn();
      const onClose = vi.fn();
      render(<FindTextModal onClose={onClose} onOpenRecord={onOpen} />);
      search('gadget');
      await screen.findByText('TargetStatic');
      expect(screen.getByText('Notes: a gadget note')).toBeTruthy();
      expect(screen.getByText('Alpha:12')).toBeTruthy();
      expect(screen.getByText(/Showing the first 1 matches/)).toBeTruthy();
      expect(backend.FindText.mock.calls[0][0]).toBe('gadget');

      fireEvent.click(screen.getByText('TargetStatic'));
      expect(onOpen).toHaveBeenCalledWith('000810:Base.esm', 'Base.esm');
      expect(onClose).toHaveBeenCalled();
    });

    it('Stop sends a cancel for the running search id to both hosts and keeps the partial answer', async () => {
      let finish: (raw: string) => void = () => {};
      backend.FindText = vi.fn(() => new Promise<string>(resolve => { finish = resolve; }));
      render(<FindTextModal onClose={() => {}} onOpenRecord={() => {}} />);
      search('gadget');
      await waitFor(() => expect(backend.FindText).toHaveBeenCalled());
      const id = backend.FindText.mock.calls[0][1];

      fireEvent.click(screen.getByRole('button', { name: 'Stop' }));
      expect(backend.CancelFindText).toHaveBeenCalledWith(id);
      expect(papyrus.CancelFindText).toHaveBeenCalledWith(id);

      await act(async () => { finish(JSON.stringify({ Hits: [], Truncated: false, Cancelled: true, Scanned: 1 })); });
      await screen.findByText(/Stopped early/);
      expect(screen.getByRole('button', { name: 'Stop' }).hasAttribute('disabled')).toBe(true);
    });

    it('a newer search cancels the older one and drops its late answer', async () => {
      const resolvers: Array<(raw: string) => void> = [];
      backend.FindText = vi.fn(() => new Promise<string>(resolve => { resolvers.push(resolve); }));
      render(<FindTextModal onClose={() => {}} onOpenRecord={() => {}} />);
      search('first');
      await waitFor(() => expect(backend.FindText).toHaveBeenCalledTimes(1));
      const firstId = backend.FindText.mock.calls[0][1];
      search('second');
      await waitFor(() => expect(backend.FindText).toHaveBeenCalledTimes(2));
      const secondId = backend.FindText.mock.calls[1][1];

      expect(secondId).toBeGreaterThan(firstId);
      expect(backend.CancelFindText).toHaveBeenCalledWith(firstId);
      await act(async () => {
        resolvers[1](recordAnswer);
        resolvers[0](JSON.stringify({ Hits: [{ FormKey: '000999:Old.esp', EditorID: 'StaleHit', Type: 'MISC', Plugin: 'Old.esp', Field: 'EditorID', Excerpt: 'x' }] }));
      });
      await screen.findByText('TargetStatic');
      expect(screen.queryByText('StaleHit')).toBeNull();
    });

    it('closing the dialog cancels the running search', async () => {
      backend.FindText = vi.fn(() => new Promise<string>(() => {}));
      const { unmount } = render(<FindTextModal onClose={() => {}} onOpenRecord={() => {}} />);
      search('gadget');
      await waitFor(() => expect(backend.FindText).toHaveBeenCalled());
      const id = backend.FindText.mock.calls[0][1];
      unmount();
      expect(backend.CancelFindText).toHaveBeenCalledWith(id);
    });

    it('says why a side has no answer instead of showing an empty list', async () => {
      backend.FindText = vi.fn(async () => { throw new Error('No plugins loaded'); });
      render(<FindTextModal onClose={() => {}} onOpenRecord={() => {}} />);
      search('gadget');
      await screen.findByText(/No plugins loaded/);
      expect(screen.getByText('Alpha:12')).toBeTruthy();
    });
  });
});

describe('findText', () => {
  describe('findText', () => {
    it('parses a host answer and a host error', () => {
      expect(parseFindAnswer('{"Hits":[{"a":1}],"Truncated":true,"Cancelled":false}')).toEqual({ hits: [{ a: 1 }], truncated: true, cancelled: false });
      expect(parseFindAnswer('{"error":"bad"}').error).toBe('bad');
    });

    it('keeps the counts of files the host could not search', () => {
      expect(parseFindAnswer('{"Hits":[],"skippedOversized":1,"skippedUnreadable":2}'))
        .toMatchObject({ skippedOversized: 1, skippedUnreadable: 2 });
    });

    it('shows only the last segment of a schema path', () => {
      expect(fieldLabel('KYWD\\Notes')).toBe('Notes');
      expect(fieldLabel('EditorID')).toBe('EditorID');
    });
  });
});

describe('useFindTextShortcut', () => {
  afterEach(cleanup);

  function Probe({ open }: { open: () => void }) {
    useFindTextShortcut(open);
    return null;
  }

  describe('useFindTextShortcut', () => {
    it('opens on Ctrl+Shift+F only', () => {
      const open = vi.fn();
      render(<Probe open={open} />);
      fireEvent.keyDown(window, { key: 'f', ctrlKey: true });
      fireEvent.keyDown(window, { key: 'k', ctrlKey: true, shiftKey: true });
      expect(open).not.toHaveBeenCalled();
      fireEvent.keyDown(window, { key: 'F', ctrlKey: true, shiftKey: true });
      expect(open).toHaveBeenCalledTimes(1);
    });
  });
});

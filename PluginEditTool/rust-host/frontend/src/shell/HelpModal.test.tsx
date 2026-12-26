import { cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import HelpModal, { BUG_REPORT_URL } from './HelpModal';

afterEach(cleanup);

describe('HelpModal', () => {
  it('closes on Escape like the other dialogs', () => {
    const onClose = vi.fn();
    render(<HelpModal onClose={onClose} />);
    fireEvent.keyDown(window, { key: 'Escape' });
    expect(onClose).toHaveBeenCalledTimes(1);
  });

  it('shows the real log location, not the stale debug.log path (regression: wrong log path)', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    expect(container.textContent).toContain(String.raw`%APPDATA%\FO4RecordEditor\logs\FO4IDE.log`);
    expect(container.textContent).not.toContain('debug.log');
  });

  it('links the bug tracker and says to attach the log (regression: no way to report a bug)', () => {
    render(<HelpModal onClose={() => {}} />);
    expect(screen.getByRole('link', { name: BUG_REPORT_URL }).getAttribute('href')).toBe(BUG_REPORT_URL);
    expect(screen.getByText(/attach the log file/)).toBeTruthy();
  });

  it('explains the header and record flag editors', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    expect(container.textContent).toContain('Visible When Distant');
    expect(container.textContent).toContain('ESM, ESL and Localized');
  });

  it('documents the record filter switches', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    expect(container.textContent).toContain('--filter <spec>');
    expect(container.textContent).toContain('--list-records');
  });

  it('lists the keyboard shortcuts (regression: shortcuts undiscoverable)', () => {
    render(<HelpModal onClose={() => {}} />);
    for (const keys of ['Ctrl+K', 'Ctrl+Shift+F', 'Ctrl+Z', 'Esc', 'Alt+Left or mouse button 4', 'Alt+Right or mouse button 5', 'Ctrl+1 to Ctrl+5', 'Alt+1 to Alt+5', 'F2 or Enter', 'Insert', 'Ctrl+Up / Ctrl+Down', 'Ctrl+C', 'Ctrl+X / Ctrl+V', 'Ctrl+S (record)', 'Delete (Explorer)', 'Up / Down (Explorer)', 'Drag a record (Explorer)']) expect(screen.getByText(keys)).toBeTruthy();
  });

  it('lists the cell viewport hotkeys so the placement keys can be found', () => {
    render(<HelpModal onClose={() => {}} />);
    const table = screen.getByRole('table', { name: 'Cell viewport hotkeys' });
    for (const keys of ['Q', 'Ctrl+Q', 'F', 'C', 'B', 'Alt+Z']) expect(within(table).getByText(keys)).toBeTruthy();
  });

  it('names both Apply Script languages', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    expect(container.textContent).toContain('Lua or JavaScript script');
  });

  it('explains Check for errors and its record scope', () => {
    render(<HelpModal onClose={() => {}} />);
    expect(screen.getByText('Check for errors')).toBeTruthy();
    expect(screen.getByText(/every record of its type/)).toBeTruthy();
  });

  it('offers the Tutorial only when it can open it, and closes the help first', () => {
    const { rerender } = render(<HelpModal onClose={() => {}} />);
    expect(screen.queryByRole('button', { name: /Open the Tutorial/ })).toBeNull();
    const onClose = vi.fn();
    const onOpenTutorial = vi.fn();
    rerender(<HelpModal onClose={onClose} onOpenTutorial={onOpenTutorial} />);
    fireEvent.click(screen.getByRole('button', { name: /Open the Tutorial/ }));
    expect(onClose).toHaveBeenCalledTimes(1);
    expect(onOpenTutorial).toHaveBeenCalledTimes(1);
  });

  it('lists the Apply Script api calls so scripts can be written from the help', () => {
    const { container } = render(<HelpModal onClose={() => {}} />);
    for (const name of ['api.records()', 'api.find(editorId)', 'setFlags', 'copyAsNew', 'api.createRecord', 'api.exportCsv']) {
      expect(container.textContent).toContain(name);
    }
  });
});

import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import type { Creation, CreationsHost, DraftKindId, DraftTemplates } from '../../core/hosts/creations';
import CreationsPanel from './CreationsPanel';

const creation = (id: string, title: string): Creation => ({
  id, title, author: 'Builder', overview: '', description: '', price: '500 Credits',
  platforms: ['WINDOWS'], categories: ['Weapons'], published: '2025-06-15', updated: '', version: '1.0',
  url: `https://creations.bethesda.net/en/fallout4/details/${id}`, imageUrl: '',
});

const templates: DraftTemplates = {
  placeholders: ['title'],
  templates: [
    { kind: 'discord', label: 'Discord', text: '**{title}**', customized: false },
    { kind: 'reddit', label: 'Reddit', text: '## {title}', customized: false },
    { kind: 'wiki', label: 'Wiki', text: '== {title} ==', customized: false },
  ],
};

function installHost(overrides: Partial<CreationsHost> = {}) {
  const host: CreationsHost = {
    FetchListing: vi.fn(async (page: number) => ({
      page,
      cached: false,
      hasMore: page === 1,
      items: page === 1
        ? [creation('a', 'Lamp'), creation('b', 'Chair')]
        : [creation('b', 'Chair'), creation('c', 'Table')],
    })),
    GetTemplates: vi.fn(async () => templates),
    SetTemplate: vi.fn(async (kind: DraftKindId, text: string) => ({ kind, label: kind, text, customized: true })),
    RenderDrafts: vi.fn(async () => ({ text: '**Chair**!', count: 1, unknown: [] })),
    BrowseForSave: vi.fn(async () => 'C:\\Posts\\post.md'),
    SaveDraft: vi.fn(async (path: string) => ({ path })),
    GetCutoff: vi.fn(async () => ''),
    SetCutoff: vi.fn(async (date: string) => date),
    BrowseForImageFolder: vi.fn(async () => 'C:\\Posts\\images'),
    SaveImages: vi.fn(async (folder: string) => ({ folder, saved: 2, skipped: 0, failed: ['Lamp image 3: refused.'] })),
    ...overrides,
  };
  Object.assign(window, { chrome: { webview: { hostObjects: { creations: host } } } });
  return host;
}

afterEach(() => {
  cleanup();
  Reflect.deleteProperty(window, 'chrome');
  Reflect.deleteProperty(navigator, 'clipboard');
});

const press = (name: string) => fireEvent.click(screen.getByText(name));

describe('CreationsPanel', () => {
  it('requests the listing only on a press, then drafts, copies and saves the picked Creations', async () => {
    const writeText = vi.fn(async () => {});
    Object.defineProperty(navigator, 'clipboard', { configurable: true, value: { writeText } });
    const host = installHost();
    render(<CreationsPanel onClose={() => {}} />);
    await waitFor(() => expect((screen.getByLabelText('Template') as HTMLTextAreaElement).value).toBe('**{title}**'));
    expect(host.FetchListing).not.toHaveBeenCalled();

    press('Fetch listing');
    fireEvent.click(await screen.findByLabelText('Pick Chair'));
    fireEvent.change(screen.getByLabelText('Template'), { target: { value: '**{title}**!' } });
    press('Draft 1 picked');
    await waitFor(() => expect((screen.getByLabelText('Draft') as HTMLTextAreaElement).value).toBe('**Chair**!'));
    expect(host.RenderDrafts).toHaveBeenCalledWith('discord', '**{title}**!', [creation('b', 'Chair')]);

    press('Copy');
    await screen.findByText('Draft copied.');
    expect(writeText).toHaveBeenCalledWith('**Chair**!');

    press('Save to file…');
    await screen.findByText('Draft saved to C:\\Posts\\post.md');
    expect(host.SaveDraft).toHaveBeenCalledWith('C:\\Posts\\post.md', '**Chair**!');

    fireEvent.change(screen.getByLabelText('Draft kind'), { target: { value: 'wiki' } });
    expect((screen.getByLabelText('Draft') as HTMLTextAreaElement).value).toBe('');
  });

  it('appends further pages without repeating entries and keeps the picks', async () => {
    installHost();
    render(<CreationsPanel onClose={() => {}} />);
    press('Fetch listing');
    fireEvent.click(await screen.findByLabelText('Pick Lamp'));
    press('Load more');
    await screen.findByLabelText('Pick Table');
    expect(screen.getAllByLabelText(/^Pick /)).toHaveLength(3);
    expect((screen.getByLabelText('Pick Lamp') as HTMLInputElement).checked).toBe(true);
    expect(screen.queryByText('Load more')).toBeNull();
  });

  it('restores the released-since date, writes changes back and saves images of the picked ids', async () => {
    const host = installHost({ GetCutoff: vi.fn(async () => '2025-01-01') });
    render(<CreationsPanel onClose={() => {}} />);
    const since = screen.getByLabelText(/Released since/) as HTMLInputElement;
    await waitFor(() => expect(since.value).toBe('2025-01-01'));
    expect(host.SetCutoff).not.toHaveBeenCalled();
    fireEvent.change(since, { target: { value: '2025-06-01' } });
    await waitFor(() => expect(host.SetCutoff).toHaveBeenCalledWith('2025-06-01'));

    press('Fetch listing');
    fireEvent.click(await screen.findByLabelText('Pick Lamp'));
    expect(host.SaveImages).not.toHaveBeenCalled();
    press('Save images of 1 picked');
    await screen.findByText('2 images saved to C:\\Posts\\images, 0 already there. Lamp image 3: refused.');
    expect(host.SaveImages).toHaveBeenCalledWith('C:\\Posts\\images', ['a']);
  });

  it('shows why the listing could not be read', async () => {
    installHost({
      FetchListing: vi.fn(async () => {
        throw new Error('The Creations listing is not in the expected form: entry 1 has no title.');
      }),
    });
    render(<CreationsPanel onClose={() => {}} />);
    press('Fetch listing');
    await screen.findByText(/entry 1 has no title/);
    expect(screen.queryByLabelText(/^Pick /)).toBeNull();
  });
});

import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import PluginMergeDialog, { type MergeRequest } from './PluginMergeDialog';

afterEach(cleanup);

const OK = 'DRY RUN: would merge 2 plugin(s) into Merged.esp. 2 new record(s) copied, 1 renumbered.';

function setup(run: MergeRequest['run']) {
  const onClose = vi.fn();
  const req: MergeRequest = { loadPlugins: async () => ['A.esp', 'B.esp', 'Patch.esp'], run };
  render(<PluginMergeDialog req={req} onClose={onClose} />);
  return onClose;
}

const pick = async (...names: string[]) => {
  for (const name of names) fireEvent.click(await screen.findByLabelText(name));
};
const typeTarget = (value: string) =>
  fireEvent.change(screen.getByPlaceholderText('MergedPlugins.esp'), { target: { value } });
const button = (name: string) => screen.getByRole('button', { name }) as HTMLButtonElement;

describe('PluginMergeDialog', () => {
  it('previews first, then merges the picked sources into the target and closes with the result', async () => {
    const run = vi.fn(async (_s: string[], _t: string, apply: boolean) =>
      apply ? 'Merged plugins into Merged.esp: 2 new record(s) copied.' : OK);
    const onClose = setup(run);
    await pick('A.esp', 'B.esp');
    typeTarget('Merged.esp');

    expect(button('Merge').disabled).toBe(true);
    fireEvent.click(button('Preview'));
    expect(await screen.findByLabelText('Merge report')).toBeTruthy();
    expect(run).toHaveBeenCalledWith(['A.esp', 'B.esp'], 'Merged.esp', false);
    expect(screen.getByText(/1 renumbered/)).toBeTruthy();

    await waitFor(() => expect(button('Merge').disabled).toBe(false));
    fireEvent.click(button('Merge'));
    await waitFor(() => expect(onClose).toHaveBeenCalledWith('Merged plugins into Merged.esp: 2 new record(s) copied.'));
    expect(run).toHaveBeenLastCalledWith(['A.esp', 'B.esp'], 'Merged.esp', true);
  });

  it('uses a request-supplied title, preview marker and action label', async () => {
    const run = vi.fn(async (_s: string[], _t: string, apply: boolean) =>
      apply ? 'Merged patch Patch.esp: 3 record(s) merged' : 'DRY RUN: list merge of 2 plugin(s) into Patch.esp: 3 record(s) merged.');
    const onClose = vi.fn();
    const req: MergeRequest = {
      loadPlugins: async () => ['A.esp', 'B.esp'], run,
      title: 'Merged patch (list merge)', previewOk: 'DRY RUN:', actionLabel: 'Create patch',
    };
    render(<PluginMergeDialog req={req} onClose={onClose} />);
    expect(screen.getByRole('dialog', { name: 'Merged patch (list merge)' })).toBeTruthy();
    await pick('A.esp', 'B.esp');
    typeTarget('Patch.esp');
    fireEvent.click(button('Preview'));
    await waitFor(() => expect(button('Create patch').disabled).toBe(false));
    fireEvent.click(button('Create patch'));
    await waitFor(() => expect(onClose).toHaveBeenCalledWith('Merged patch Patch.esp: 3 record(s) merged'));
  });

  it('keeps Merge disabled when the preview is refused', async () => {
    setup(async () => 'DRY RUN: REFUSED. 1 record(s) cannot be merged; nothing was changed.\n  B.esp REFR 000800:B.esp: sits inside a child GRUP');
    await pick('A.esp', 'B.esp');
    typeTarget('Merged');
    fireEvent.click(button('Preview'));
    expect(await screen.findByText(/REFUSED/)).toBeTruthy();
    expect(button('Merge').disabled).toBe(true);
  });

  it('drops a finished preview when the source selection changes', async () => {
    setup(async () => OK);
    await pick('A.esp', 'B.esp');
    typeTarget('Merged.esp');
    fireEvent.click(button('Preview'));
    await waitFor(() => expect(button('Merge').disabled).toBe(false));

    fireEvent.click(screen.getByLabelText('Patch.esp'));
    expect(button('Merge').disabled).toBe(true);
    expect(screen.queryByLabelText('Merge report')).toBeNull();
  });

  it('refuses to preview when the target is also a source', async () => {
    const run = vi.fn(async () => OK);
    setup(run);
    await pick('A.esp');
    typeTarget('a');
    expect(screen.getByText('The target cannot also be a source.')).toBeTruthy();
    expect(button('Preview').disabled).toBe(true);
    expect(run).not.toHaveBeenCalled();
  });

  it('shows a failed merge and stays open', async () => {
    const run = vi.fn(async (_s: string[], _t: string, apply: boolean) => {
      if (apply) throw new Error('MergePluginsRefused: nope');
      return OK;
    });
    const onClose = setup(run);
    await pick('A.esp', 'B.esp');
    typeTarget('Merged.esp');
    fireEvent.click(button('Preview'));
    await waitFor(() => expect(button('Merge').disabled).toBe(false));
    fireEvent.click(button('Merge'));
    expect(await screen.findByText(/Merge failed: .*MergePluginsRefused: nope/)).toBeTruthy();
    expect(onClose).not.toHaveBeenCalled();
  });

  it('sends the sources in load order whatever order they were ticked in', async () => {
    const run = vi.fn(async () => OK);
    setup(run);
    await pick('Patch.esp', 'B.esp', 'A.esp');
    typeTarget('Merged.esp');
    fireEvent.click(button('Preview'));
    await waitFor(() => expect(run).toHaveBeenCalledWith(['A.esp', 'B.esp', 'Patch.esp'], 'Merged.esp', false));
  });

  it('cannot be closed by Cancel, the X, the overlay or Esc while a merge is running', async () => {
    let finish: (text: string) => void = () => {};
    const run = vi.fn(() => new Promise<string>(resolve => { finish = resolve; }));
    const onClose = setup(run);
    await pick('A.esp');
    typeTarget('Merged.esp');
    fireEvent.click(button('Preview'));
    await waitFor(() => expect(button('Cancel').disabled).toBe(true));
    const dialog = screen.getByRole('dialog');
    expect(button('Cancel (Esc)').disabled).toBe(true);
    fireEvent.keyDown(dialog, { key: 'Escape' });
    fireEvent.click(dialog.parentElement as HTMLElement);
    expect(onClose).not.toHaveBeenCalled();

    finish(OK);
    await waitFor(() => expect(button('Cancel').disabled).toBe(false));
    fireEvent.keyDown(dialog, { key: 'Escape' });
    expect(onClose).toHaveBeenCalledWith(null);
  });

  it('takes focus when it opens, so Escape closes it without a click first', async () => {
    const onClose = setup(async () => OK);
    expect(document.activeElement).toBe(screen.getByRole('dialog'));
    fireEvent.keyDown(document.activeElement as HTMLElement, { key: 'Escape' });
    expect(onClose).toHaveBeenCalledWith(null);
  });

  it('closes with null on cancel', async () => {
    const onClose = setup(async () => OK);
    fireEvent.click(button('Cancel'));
    expect(onClose).toHaveBeenCalledWith(null);
  });
});

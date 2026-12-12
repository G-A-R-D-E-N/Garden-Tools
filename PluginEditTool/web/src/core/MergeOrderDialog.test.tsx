import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import MergeOrderDialog from './MergeOrderDialog';

afterEach(cleanup);

async function open(names = ['A.esp', 'B.esp', 'C.esp'], exclude?: string) {
  const onResolve = vi.fn();
  render(<MergeOrderDialog req={{ title: 'Order', confirmLabel: 'Preview', exclude, loadPlugins: async () => names }} onResolve={onResolve} />);
  await screen.findByText('Merge order: load order (default)');
  return onResolve;
}
const expand = () => fireEvent.click(screen.getByRole('button', { name: 'Set merge order' }));
const names = () => Array.from(document.querySelectorAll('.mod-name')).map(n => n.textContent);
const confirm = () => screen.getByRole('button', { name: 'Preview' }) as HTMLButtonElement;

describe('merge order dialog', () => {
  // Constraint, detects a collapsed, untouched dialog returning an order, which would change the default load-order merge.
  it('is collapsed by default and resolves an empty order when untouched', async () => {
    const onResolve = await open();
    expect(screen.queryByRole('list', { name: 'Merge order' })).toBeNull();
    fireEvent.click(confirm());
    expect(onResolve).toHaveBeenCalledWith([]);
  });

  // Constraint, detects the up and down buttons not changing the order that is returned.
  it('moves a plugin with the buttons and returns the new order', async () => {
    const onResolve = await open();
    expand();
    fireEvent.click(screen.getByRole('button', { name: 'Move A.esp down' }));
    fireEvent.click(screen.getByRole('button', { name: 'Move A.esp down' }));
    expect(names()).toEqual(['B.esp', 'C.esp', 'A.esp']);
    fireEvent.click(confirm());
    expect(onResolve).toHaveBeenCalledWith(['B.esp', 'C.esp', 'A.esp']);
  });

  // Constraint, detects a dragged row not moving to its drop position.
  it('reorders by drag and drop', async () => {
    const onResolve = await open();
    expand();
    const rows = Array.from(document.querySelectorAll('.mod-row'));
    fireEvent.dragStart(rows[0]);
    fireEvent.drop(rows[2]);
    fireEvent.click(confirm());
    expect(onResolve).toHaveBeenCalledWith(['B.esp', 'C.esp', 'A.esp']);
  });

  // Constraint, detects an unticked plugin still being passed to the merge.
  it('leaves an unticked plugin out', async () => {
    const onResolve = await open();
    expand();
    fireEvent.click(screen.getByRole('checkbox', { name: 'B.esp' }));
    fireEvent.click(confirm());
    expect(onResolve).toHaveBeenCalledWith(['A.esp', 'C.esp']);
  });

  // Constraint, detects Reset leaving a custom order in place.
  it('Reset goes back to load order and the default empty result', async () => {
    const onResolve = await open();
    expand();
    fireEvent.click(screen.getByRole('button', { name: 'Move B.esp up' }));
    expect(screen.getByText('Custom order: 3 plugin(s)')).toBeTruthy();
    fireEvent.click(screen.getByRole('button', { name: 'Reset to load order' }));
    expect(names()).toEqual(['A.esp', 'B.esp', 'C.esp']);
    fireEvent.click(confirm());
    expect(onResolve).toHaveBeenCalledWith([]);
  });

  // Constraint, detects a custom order with fewer than two plugins being confirmable, which the backend refuses.
  it('disables confirm when a custom order keeps fewer than two plugins', async () => {
    await open();
    expand();
    fireEvent.click(screen.getByRole('checkbox', { name: 'A.esp' }));
    fireEvent.click(screen.getByRole('checkbox', { name: 'B.esp' }));
    expect(confirm().disabled).toBe(true);
  });

  // Constraint, detects the target patch appearing as its own merge source.
  it('does not list the excluded patch plugin', async () => {
    await open(['A.esp', 'patch.esp', 'B.esp'], 'Patch.esp');
    expand();
    expect(names()).toEqual(['A.esp', 'B.esp']);
  });

  // Constraint, detects Cancel resolving an order, which would run the build.
  it('Cancel resolves null', async () => {
    const onResolve = await open();
    fireEvent.click(screen.getByRole('button', { name: 'Cancel' }));
    await waitFor(() => expect(onResolve).toHaveBeenCalledWith(null));
  });
});

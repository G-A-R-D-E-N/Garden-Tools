import { describe, expect, it } from 'vitest';
import {
  filterToolItems, getCategoryMeta, getMenuItem, HOME_FEATURED_IDS, isWorkspaceId, toolsByCategory,
  visibleTopMenuItems, type TopMenuItemId,
} from '../shell/shellNav';

describe('shell tool and tab registry', () => {
  it('keeps the debug-checks tool hidden unless debug checks are on', () => {
    const off = visibleTopMenuItems(false).map(item => item.id);
    const on = visibleTopMenuItems(true).map(item => item.id);
    expect(off).not.toContain('debug-checks');
    expect(on).toContain('debug-checks');
    expect(on.length).toBe(off.length + 1);
    expect(HOME_FEATURED_IDS.every(id => off.includes(id))).toBe(true);
  });

  it('distinguishes workspaces from overlay tools and looks up menu metadata', () => {
    const workspaces: TopMenuItemId[] = ['home', 'records', 'save-cleaner', 'debug-tools'];
    expect(workspaces.every(isWorkspaceId)).toBe(true);
    expect(isWorkspaceId('cell')).toBe(false);
    expect(getMenuItem('cell')?.label).toBe('Cell Viewer');
    expect(getCategoryMeta('world-3d')?.accentVar).toBe('--cat-world');
    expect(getCategoryMeta('learn')?.id).toBe('learn');
  });

  it('ranks label matches before keyword matches and excludes home from tool search', () => {
    expect(filterToolItems('nif', false)[0]?.id).toBe('nif');
    expect(filterToolItems('', false).some(item => item.id === 'home')).toBe(false);
    expect(filterToolItems('not-a-tool-xyz', false)).toEqual([]);
    expect(toolsByCategory(false).map(group => group.category.id)).toEqual([
      'world-3d', 'records-data', 'scripts-ui', 'assets-audio', 'diagnostics', 'learn',
    ]);
  });
});

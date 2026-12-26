import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, expect, it, vi, describe } from 'vitest';
import { type BaseObjectItem } from '../placement/baseObjects';
import { buildCategoryTree, type CategoryInput, type CategorySelection } from './categoryTree';
import CategoryTree from './CategoryTreeView';
import { meshAssetPath, parseAssetSources, recordSources } from '../sources/assetSources';
import SourcesSection from './SourcesSection';

describe('CategoryTreeView', () => {
  afterEach(() => { cleanup(); });

  function item(n: number, modelPath: string, winningPlugin = 'Fallout4.esm'): BaseObjectItem {
    return {
      formKey: `F${n}`,
      hexId: `0000000${n}`,
      editorId: `Obj00${n}`,
      name: '',
      signature: 'STAT',
      typeName: 'Static',
      modelPath,
      winningPlugin,
      deleted: false,
      hasModel: modelPath !== '',
    };
  }

  function input(patch: Partial<CategoryInput> = {}): CategoryInput {
    const scanItems = [
      item(1, 'Meshes/Architecture/Walls/a.nif'),
      item(2, 'Meshes/Architecture/Gates/b.nif'),
      item(3, 'Meshes/Clutter/c.nif', 'MyMod.esp'),
    ];
    return {
      total: 3,
      typeCounts: { STAT: 3, DOOR: 1 },
      scanItems,
      activeType: 'STAT',
      favourites: 0,
      recent: 0,
      ...patch,
    };
  }

  function renderTree(selection: CategorySelection | null, onSelect = vi.fn(), patch: Partial<CategoryInput> = {}) {
    const nodes = buildCategoryTree(input(patch));
    render(<CategoryTree nodes={nodes} selection={selection} onSelect={onSelect} />);
    return { onSelect };
  }

  it('lists the library, record types and plugin sections as headers', () => {
    renderTree({ kind: 'all' });
    expect(screen.getByRole('tree', { name: 'Categories' })).toBeTruthy();
    expect(screen.getByText('Library')).toBeTruthy();
    expect(screen.getByText('Record types')).toBeTruthy();
    expect(screen.getByText('Plugins')).toBeTruthy();
  });

  it('nests record types under their CK category with a summed count', () => {
    renderTree({ kind: 'all' });
    expect(screen.getByText('World Objects').closest('.ab-tree-head')?.textContent).toContain('4');
    const doors = screen.getByRole('button', { name: /^Doors/ }).closest('[role="treeitem"]');
    expect(doors?.getAttribute('aria-level')).toBe('3');
    fireEvent.click(screen.getByRole('button', { name: 'Collapse World Objects' }));
    expect(screen.queryByRole('button', { name: /^Doors/ })).toBeNull();
  });

  it('shows the library entries with their counts and the active one pressed', () => {
    renderTree({ kind: 'favourites' }, vi.fn(), { favourites: 2 });
    expect(screen.getByRole('button', { name: /^All/ }).getAttribute('aria-pressed')).toBe('false');
    const favourites = screen.getByRole('button', { name: /^Favourites/ });
    expect(favourites.getAttribute('aria-pressed')).toBe('true');
    expect(favourites.textContent).toContain('2');
  });

  it('selects a record type with its signature', () => {
    const { onSelect } = renderTree({ kind: 'all' });
    fireEvent.click(screen.getByRole('button', { name: /^Doors/ }));
    expect(onSelect).toHaveBeenCalledWith({ kind: 'type', signature: 'DOOR' });
  });

  it('selects a model folder under the active record type', () => {
    const { onSelect } = renderTree({ kind: 'type', signature: 'STAT' });
    fireEvent.click(screen.getByRole('button', { name: /^Architecture/ }));
    expect(onSelect).toHaveBeenCalledWith({ kind: 'folder', signature: 'STAT', folder: ['Architecture'] });
  });

  it('lists the nested folders expanded at shallow depth', () => {
    renderTree({ kind: 'type', signature: 'STAT' });
    expect(screen.getByRole('button', { name: /^Walls/ })).toBeTruthy();
    expect(screen.getByRole('button', { name: /^Gates/ })).toBeTruthy();
  });

  it('collapses and expands a section from its twist button', () => {
    renderTree({ kind: 'all' });
    expect(screen.getByRole('button', { name: /^All/ })).toBeTruthy();

    fireEvent.click(screen.getByRole('button', { name: 'Collapse Library' }));
    expect(screen.queryByRole('button', { name: /^All/ })).toBeNull();

    fireEvent.click(screen.getByRole('button', { name: 'Expand Library' }));
    expect(screen.getByRole('button', { name: /^All/ })).toBeTruthy();
  });

  it('selects a plugin from the plugins section', () => {
    const { onSelect } = renderTree({ kind: 'all' });
    fireEvent.click(screen.getByRole('button', { name: /^MyMod\.esp/ }));
    expect(onSelect).toHaveBeenCalledWith({ kind: 'plugin', signature: 'STAT', plugin: 'MyMod.esp' });
  });

  it('exposes the tree structure to assistive technology', () => {
    renderTree({ kind: 'all' });
    const items = screen.getAllByRole('treeitem');
    expect(items[0].getAttribute('aria-level')).toBe('1');
    const all = screen.getByRole('button', { name: /^All/ }).closest('[role="treeitem"]');
    expect(all?.getAttribute('aria-level')).toBe('2');
    expect(all?.getAttribute('aria-selected')).toBe('true');
  });
});

describe('assetSources', () => {
  describe('meshAssetPath', () => {
    it('adds the Meshes prefix and normalises slashes', () => {
      expect(meshAssetPath('Clutter/Crate01.nif')).toBe('Meshes\\Clutter\\Crate01.nif');
      expect(meshAssetPath('Meshes\\Clutter\\Crate01.nif')).toBe('Meshes\\Clutter\\Crate01.nif');
      expect(meshAssetPath('meshes/a.nif')).toBe('meshes\\a.nif');
      expect(meshAssetPath('  ')).toBe('');
    });
  });

  describe('recordSources', () => {
    it('lists the highest load order first and the rest as overridden', () => {
      const list = recordSources([
        { Plugin: 'Fallout4.esm', LoadOrder: 0, Action: 'Origin', ChangedFields: 0, LastModified: '' },
        { Plugin: 'Patch.esp', LoadOrder: 5, Action: 'Winning override', ChangedFields: 2, LastModified: '' },
        { Plugin: 'Mid.esp', LoadOrder: 3, Action: 'Override', ChangedFields: 1, LastModified: '' },
      ]);
      expect(list.winner).toEqual({ label: 'Patch.esp', detail: 'Winning override' });
      expect(list.overridden.map(row => row.label)).toEqual(['Mid.esp', 'Fallout4.esm']);
    });

    it('has no winner for an empty chain', () => {
      expect(recordSources([])).toEqual({ winner: null, overridden: [] });
    });
  });

  describe('parseAssetSources', () => {
    it('names a loose winner by its root and BA2 providers by archive file', () => {
      const list = parseAssetSources(JSON.stringify({
        Found: true,
        Winner: { Kind: 'loose', Provider: 'My Mod', Container: 'C:\\mods\\My Mod\\Meshes\\a.nif' },
        Others: [
          { Kind: 'ba2', Provider: 'Data', Container: 'C:\\Data\\Mod - Main.ba2', Inner: 'meshes\\a.nif' },
          { Kind: 'ba2', Provider: 'Data', Container: 'C:\\Data\\Fallout4 - Meshes.ba2', Inner: 'meshes\\a.nif' },
        ],
      }));
      expect(list?.winner).toEqual({ label: 'My Mod', detail: 'loose file' });
      expect(list?.overridden).toEqual([
        { label: 'Mod - Main.ba2', detail: 'BA2 archive' },
        { label: 'Fallout4 - Meshes.ba2', detail: 'BA2 archive' },
      ]);
    });

    it('reports not found as an empty list and bad JSON as null', () => {
      expect(parseAssetSources(JSON.stringify({ Found: false, Providers: 0 }))).toEqual({ winner: null, overridden: [] });
      expect(parseAssetSources('nope')).toBeNull();
    });
  });
});

describe('SourcesSection', () => {
  afterEach(() => {
    cleanup();
    Reflect.deleteProperty(window, 'chrome');
  });

  const item: BaseObjectItem = {
    formKey: '000ABC:Fallout4.esm', hexId: '000ABC', editorId: 'Crate01', name: '', signature: 'STAT', typeName: 'Static',
    modelPath: 'Clutter/Crate01.nif', winningPlugin: 'Patch.esp', deleted: false, hasModel: true,
  };

  function install(nif: Record<string, unknown>, backend: Record<string, unknown>) {
    Object.assign(window, { chrome: { webview: { hostObjects: { nif, backend } } } });
  }

  it('shows the winning plugin, the winning archive and what each overrides', async () => {
    const ResolveAsset = vi.fn(async () => JSON.stringify({
      Found: true,
      Winner: { Kind: 'loose', Provider: 'Tweak Mod', Container: 'C:\\m\\Tweak Mod\\Meshes\\Clutter\\Crate01.nif' },
      Others: [{ Kind: 'ba2', Provider: 'Data', Container: 'C:\\Data\\Fallout4 - Meshes.ba2' }],
    }));
    install({ ResolveAsset }, {
      GetHistory: vi.fn(async () => JSON.stringify([
        { Plugin: 'Fallout4.esm', LoadOrder: 0, Action: 'Origin', ChangedFields: 0, LastModified: '' },
        { Plugin: 'Patch.esp', LoadOrder: 4, Action: 'Winning override', ChangedFields: 1, LastModified: '' },
      ])),
    });
    render(<SourcesSection item={item} />);

    await screen.findByText('Patch.esp');
    await screen.findByText('Tweak Mod');
    expect(screen.getByText('Fallout4.esm')).toBeTruthy();
    expect(screen.getByText('Fallout4 - Meshes.ba2')).toBeTruthy();
    expect(ResolveAsset).toHaveBeenCalledWith('Meshes\\Clutter\\Crate01.nif', false, 25);
  });

  it('says so when the model is in no loose folder or archive', async () => {
    install({ ResolveAsset: vi.fn(async () => JSON.stringify({ Found: false })) }, {
      GetHistory: vi.fn(async () => '[]'),
    });
    render(<SourcesSection item={item} />);
    await screen.findByText('Not found in loose files or archives.');
  });

  it('reports a failed lookup instead of an empty list', async () => {
    install({ ResolveAsset: vi.fn(async () => { throw new Error('NoDataRoots'); }) }, {
      GetHistory: vi.fn(async () => '[]'),
    });
    render(<SourcesSection item={item} />);
    await waitFor(() => expect(screen.getByRole('alert').textContent).toContain('NoDataRoots'));
  });
});

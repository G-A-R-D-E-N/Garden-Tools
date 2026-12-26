import { cleanup, fireEvent, render, screen, waitFor } from '@testing-library/react';
import { afterEach, describe, expect, it, vi } from 'vitest';
import StoryManagerEditor from './StoryManagerEditor';
import { matrixJson, stubRecordBackend } from './record/recordTestHarness';
import { buildTree, lastChild, orderSiblings, parseGrid, vanillaWarning, type StoryNode } from './storymanager/storyModel';
import { type ConflictMatrix } from '../core/backend';
import { colourGroups, fromHex, listOf, oneOf, placeFields, prettyLabel, snapshotOf, startsWith, toHex, visibleBases } from './record/recordModel';

describe('StoryManagerEditor', () => {
  const OWN = '000801:Patch.esp';
  const VANILLA = '0A1B2C:Fallout4.esm';
  const QUEST = '000900:Patch.esp';
  const QUEST2 = '000901:Patch.esp';

  const grids: Record<string, string> = {
    'Patch.esp|SMQN': JSON.stringify({ columns: ['EDID', 'SMQN\\ParentNode', 'SMQN\\PreviousNode'], total: 1, offset: 0,
      rows: [{ formKey: OWN, editorId: 'MyQuestNode', cells: ['MyQuestNode', VANILLA, ''], editable: [true, true, true] }] }),
    'Fallout4.esm|SMBN': JSON.stringify({ columns: ['EDID', 'SMBN\\ParentNode', 'SMBN\\PreviousNode'], total: 1, offset: 0,
      rows: [{ formKey: VANILLA, editorId: 'VanillaBranch', cells: ['VanillaBranch', 'NULL', ''], editable: [false, false, false] }] }),
  };
  const winners: Record<string, { FormKey: string; EditorID: string; Plugin: string }[]> = {
    SMQN: [{ FormKey: OWN, EditorID: 'MyQuestNode', Plugin: 'Patch.esp' }],
    SMBN: [{ FormKey: VANILLA, EditorID: 'VanillaBranch', Plugin: 'Fallout4.esm' }],
    SMEN: [],
  };


  function install(overrides: Record<string, unknown> = {}) {
    const quests = [QUEST];
    return stubRecordBackend({
      GetRecordsOfType: async (type: string) => JSON.stringify(winners[type]),
      GetRecordsGrid: async (plugin: string, type: string) => grids[`${plugin}|${type}`] ?? '{"columns":[],"rows":[]}',
      GetConflictMatrix: async (formKey: string) => {
        if (formKey === OWN) {
          const matrix = JSON.parse(matrixJson('SMQN', OWN, 'Patch.esp', 'MyQuestNode', {
            MaxConcurrentQuests: '1', ParentNode: { value: VANILLA, ref: true }, PreviousNode: { value: '', ref: true },
            ...Object.fromEntries(quests.map((value, i) => [`Quests[${i}]`, { value, ref: true }])),
          }));
          matrix.Rows.push({ Field: 'SMQN\\Quests\\Count', Values: [String(quests.length)], Editable: [false], EditKind: 'Text', Group: 'Semantic' });
          return JSON.stringify(matrix);
        }
        return matrixJson('SMBN', VANILLA, 'Fallout4.esm', 'VanillaBranch', { MaxConcurrentQuests: '1' });
      },
      InsertFormLinkListElement: vi.fn(async (_plugin: string, _node: string, _path: string, index: number, value: string) => {
        quests.splice(index, 0, value);
        return 'ok';
      }),
      RemoveFormLinkListElement: vi.fn(async (_plugin: string, _node: string, _path: string, index: number) => {
        quests.splice(index, 1);
        return 'ok';
      }),
      CreateRecord: vi.fn(async () => JSON.stringify({ formKey: '000A00:Patch.esp' })),
      SearchRecords: async () => JSON.stringify([{ FormKey: QUEST2, EditorID: 'SecondQuest', Type: 'QUST', Plugin: 'Patch.esp' }]),
      ...overrides,
    });
  }

  afterEach(cleanup);

  async function openOwn() {
    render(<StoryManagerEditor onBack={() => undefined} />);
    fireEvent.click(await screen.findByText('MyQuestNode'));
    await screen.findByText(/Editing MyQuestNode/);
  }

  describe('StoryManagerEditor', () => {
    it('shows the nodes as a tree under their parent', async () => {
      install();
      render(<StoryManagerEditor onBack={() => undefined} />);
      const tree = await screen.findByText('VanillaBranch');
      const child = await screen.findByText('MyQuestNode');
      expect(tree.closest('li')?.contains(child)).toBe(true);
    });

    it('warns before a game node is edited in place', async () => {
      install();
      render(<StoryManagerEditor onBack={() => undefined} />);
      fireEvent.click(await screen.findByText('VanillaBranch'));
      expect(await screen.findByText(/belongs to Fallout4\.esm/)).toBeTruthy();
    });

    it('shows no warning for a node in the user plugin', async () => {
      install();
      await openOwn();
      expect(screen.queryByText(/belongs to/)).toBeNull();
    });

    it('adds a quest to the node quest list at the end', async () => {
      const backend = install();
      await openOwn();
      fireEvent.click(screen.getByRole('tab', { name: 'Quests' }));
      fireEvent.click(screen.getByRole('button', { name: 'Add to Quest list' }));
      fireEvent.click(await screen.findByText(QUEST2));
      await waitFor(() => expect(backend.InsertFormLinkListElement).toHaveBeenCalledWith('Patch.esp', OWN, 'SMQN\\Quests', 1, QUEST2));
      expect(await screen.findByRole('button', { name: 'Remove Quest list 2' })).toBeTruthy();
    });

    it('removes a quest from the node quest list', async () => {
      const backend = install();
      await openOwn();
      fireEvent.click(screen.getByRole('tab', { name: 'Quests' }));
      fireEvent.click(screen.getByRole('button', { name: 'Remove Quest list 1' }));
      await waitFor(() => expect(backend.RemoveFormLinkListElement).toHaveBeenCalledWith('Patch.esp', OWN, 'SMQN\\Quests', 0));
      await waitFor(() => expect(screen.queryByRole('button', { name: 'Remove Quest list 1' })).toBeNull());
    });

    it('writes an edited field with SetField', async () => {
      const backend = install();
      await openOwn();
      const input = screen.getByLabelText('Max concurrent quests');
      fireEvent.change(input, { target: { value: '3' } });
      fireEvent.blur(input);
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', OWN, 'SMQN\\MaxConcurrentQuests', '3'));
    });

    it('adds a child node under the selected node, after its last child', async () => {
      const backend = install();
      await openOwn();
      fireEvent.change(screen.getByLabelText('New node editor ID'), { target: { value: 'ChildNode' } });
      await waitFor(() => expect((screen.getByLabelText('Create in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
      fireEvent.click(screen.getByRole('button', { name: 'Add node' }));
      await waitFor(() => expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'SMQN', { schema: true, editorId: 'ChildNode' }));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalledWith('Patch.esp', '000A00:Patch.esp', 'SMQN\\ParentNode', OWN));
    });

    it('selects the new node and does not make it twice when its links cannot be written', async () => {
      const backend = install({ SetField: vi.fn(async () => { throw new Error('link refused'); }) });
      const matrix = vi.spyOn(backend, 'GetConflictMatrix');
      await openOwn();
      const name = screen.getByLabelText('New node editor ID') as HTMLInputElement;
      fireEvent.change(name, { target: { value: 'ChildNode' } });
      await waitFor(() => expect((screen.getByLabelText('Create in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
      const add = screen.getByRole('button', { name: 'Add node' }) as HTMLButtonElement;
      fireEvent.click(add);
      await screen.findByText(/The node was made, but its parent or order could not be set/);
      await waitFor(() => expect(matrix).toHaveBeenCalledWith('000A00:Patch.esp'));
      expect(name.value).toBe('');
      expect(add.disabled).toBe(true);
      expect(backend.CreateRecord).toHaveBeenCalledTimes(1);
    });

    it('adds a node without setting its order when the host grid carries no links', async () => {
      const backend = install({
        GetRecordsGrid: async () => JSON.stringify({ columns: ['FormKey', 'Signature', 'Name', 'Flags', 'Deleted'],
          rows: [{ formKey: OWN, editorId: 'MyQuestNode', cells: [OWN, 'SMQN', '', '0', 'No'] }] }),
      });
      render(<StoryManagerEditor onBack={() => undefined} />);
      await screen.findByText('MyQuestNode');
      expect(screen.getByText(/the order of a new node is not set/)).toBeTruthy();
      const name = screen.getByLabelText('New node editor ID') as HTMLInputElement;
      fireEvent.change(name, { target: { value: 'ChildNode' } });
      await waitFor(() => expect((screen.getByLabelText('Create in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
      fireEvent.click(screen.getByRole('button', { name: 'Add node' }));
      await waitFor(() => expect(name.value).toBe(''));
      expect(backend.CreateRecord).toHaveBeenCalledWith('Patch.esp', 'SMQN', { schema: true, editorId: 'ChildNode' });
      expect(backend.SetField).not.toHaveBeenCalled();
    });

    it('adds one node when Add node is clicked twice', async () => {
      const backend = install();
      await openOwn();
      fireEvent.change(screen.getByLabelText('New node editor ID'), { target: { value: 'ChildNode' } });
      await waitFor(() => expect((screen.getByRole('button', { name: 'Add node' }) as HTMLButtonElement).disabled).toBe(false));
      fireEvent.click(screen.getByRole('button', { name: 'Add node' }));
      fireEvent.click(screen.getByRole('button', { name: 'Add node' }));
      await waitFor(() => expect(backend.SetField).toHaveBeenCalled());
      expect(backend.CreateRecord).toHaveBeenCalledTimes(1);
    });

    it('keeps the node list usable when the backend fails to load it', async () => {
      install({ GetRecordsOfType: async () => { throw new Error('boom'); } });
      render(<StoryManagerEditor onBack={() => undefined} />);
      expect(await screen.findByRole('alert')).toBeTruthy();
      fireEvent.change(screen.getByLabelText('New node editor ID'), { target: { value: 'ChildNode' } });
      await waitFor(() => expect((screen.getByLabelText('Create in plugin') as HTMLSelectElement).value).toBe('Patch.esp'));
      expect((screen.getByRole('button', { name: 'Add node' }) as HTMLButtonElement).disabled).toBe(true);
    });
  });
});

describe('storyModel', () => {
  const node = (formKey: string, parent = '', previous = '', type: StoryNode['type'] = 'SMQN'): StoryNode =>
    ({ formKey, plugin: 'Patch.esp', type, editorId: formKey, parent, previous });

  describe('storyModel', () => {
    it('reads parent and previous columns and treats null links as empty', () => {
      const raw = JSON.stringify({
        columns: ['EDID', 'SMBN\\ParentNode', 'SMBN\\PreviousNode'],
        rows: [{ formKey: '000800:A.esp', editorId: 'Root', cells: ['Root', 'NULL', ''] },
          { formKey: '000801:A.esp', editorId: 'Kid', cells: ['Kid', '000800:A.esp', '000802:A.esp'] }],
      });
      const nodes = parseGrid(raw, 'SMBN', 'A.esp');
      expect(nodes.map(n => [n.formKey, n.parent, n.previous])).toEqual([
        ['000800:A.esp', '', ''], ['000801:A.esp', '000800:A.esp', '000802:A.esp']]);
    });

    it('orders siblings by the previous-node chain', () => {
      const ordered = orderSiblings([node('c', '', 'b'), node('a'), node('b', '', 'a')]);
      expect(ordered.map(n => n.formKey)).toEqual(['a', 'b', 'c']);
    });

    it('keeps nodes with a broken chain instead of dropping them', () => {
      const ordered = orderSiblings([node('a'), node('x', '', 'missing')]);
      expect(ordered.map(n => n.formKey).sort()).toEqual(['a', 'x']);
    });

    it('nests children under their parent and puts unknown parents at the root', () => {
      const tree = buildTree([node('root', '', '', 'SMBN'), node('k2', 'root', 'k1'), node('k1', 'root'), node('orphan', 'gone')]);
      expect(tree.map(n => n.formKey)).toEqual(['root', 'orphan']);
      expect(tree[0].children.map(n => n.formKey)).toEqual(['k1', 'k2']);
    });

    it('survives a parent cycle without looping', () => {
      const tree = buildTree([node('a', 'b'), node('b', 'a')]);
      const keys = (list: typeof tree): string[] => list.flatMap(n => [n.formKey, ...keys(n.children)]);
      expect(keys(tree).sort()).toEqual(['a', 'b']);
      expect(tree.length).toBeGreaterThan(0);
      expect(JSON.stringify(tree).length).toBeLessThan(2000);
    });

    it('finds the last child of a parent', () => {
      expect(lastChild([node('a', 'p'), node('b', 'p', 'a'), node('c', 'q')], 'p')?.formKey).toBe('b');
      expect(lastChild([], 'p')).toBeUndefined();
    });

    it('warns for game-file nodes only', () => {
      expect(vanillaWarning('0A1B2C:Fallout4.esm')).toMatch(/Fallout4\.esm/);
      expect(vanillaWarning('001234:DLCCoast.esm')).not.toBeNull();
      expect(vanillaWarning('000800:DLCUltraHighResolution.esm')).not.toBeNull();
      expect(vanillaWarning('000800:Patch.esp')).toBeNull();
    });
  });
});

describe('recordModel', () => {
  const matrix = (rows: Parameters<typeof matrixJson>[4]): ConflictMatrix =>
    JSON.parse(matrixJson('SMQN', '000800:Patch.esp', 'Patch.esp', 'Node', rows));

  describe('recordModel', () => {
    it('turns semantic rows into fields, counts and lists for one plugin column', () => {
      const snap = snapshotOf(matrix({
        MaxConcurrentQuests: '2', ParentNode: { value: '000900:A.esp', ref: true },
        'Quests[1]': { value: 'B', ref: true }, 'Quests[0]': { value: 'A', ref: true }, 'Quests\\Count': '2',
      }), 'Patch.esp')!;
      expect(snap.type).toBe('SMQN');
      expect(snap.counts.get('Quests')).toBe(2);
      expect(listOf(snap, 'Quests').map(f => f.value)).toEqual(['A', 'B']);
      expect(snap.fields.find(f => f.base === 'ParentNode')?.isRef).toBe(true);
      expect(snap.fields.find(f => f.base === 'MaxConcurrentQuests')?.editable).toBe(true);
    });

    it('returns null when the plugin has no version of the record', () => {
      expect(snapshotOf(matrix({}), 'Other.esp')).toBeNull();
    });

    it('ignores raw rows and the unavailable marker', () => {
      const m = matrix({ Flags: '1' });
      m.Rows.push({ ...m.Rows[0], Field: 'Raw\\DNAM', Group: 'Raw' }, { ...m.Rows[0], Field: 'SemanticUnavailable' });
      expect(visibleBases(snapshotOf(m, 'Patch.esp')!)).toEqual(['EDID', 'Flags']);
    });

    it('hides authoring bookkeeping rows', () => {
      const snap = snapshotOf(matrix({ Flags: '1', 'Authoring\\XNAM\\Count': '1' }), 'Patch.esp')!;
      expect(visibleBases(snap)).not.toContain('Authoring\\XNAM');
    });

    it('puts every field in exactly one section and the rest under other', () => {
      const placed = placeFields(['A1', 'B1', 'Zed'], [
        { id: 'a', title: 'A', match: startsWith('A') }, { id: 'b', title: 'B', match: oneOf('B1') }]);
      expect(placed.get('a')).toEqual(['A1']);
      expect(placed.get('b')).toEqual(['B1']);
      expect(placed.get('other')).toEqual(['Zed']);
    });

    it('finds complete colour triples only', () => {
      const groups = colourGroups(['DeepColorRed', 'DeepColorGreen', 'DeepColorBlue', 'LoneRed', 'LoneGreen']);
      expect([...groups.keys()]).toEqual(['DeepColorRed']);
      expect(groups.get('DeepColorRed')?.prefix).toBe('DeepColor');
    });

    it('converts colours for byte and float channels', () => {
      expect(toHex('255', '0', '128', 255)).toBe('#ff0080');
      expect(fromHex('#ff0080', 255)).toEqual(['255', '0', '128']);
      expect(toHex('1', '0.5', '0', 1)).toBe('#ff8000');
      expect(fromHex('#ff0000', 1)).toEqual(['1', '0', '0']);
    });

    it('makes readable labels', () => {
      expect(prettyLabel('HDREyeAdaptSpeed')).toBe('HDR Eye Adapt Speed');
      expect(prettyLabel('MaxConcurrentQuests')).toBe('Max Concurrent Quests');
    });
  });
});

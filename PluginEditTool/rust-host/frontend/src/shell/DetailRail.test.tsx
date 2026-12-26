import { cleanup, fireEvent, render, screen, within } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix } from '../core/backend';
import DetailRail from './DetailRail';

const jumps: string[] = [];
const onJump = (e: Event) => jumps.push((e as CustomEvent<string>).detail);

const matrix: ConflictMatrix = {
  FormKey: '000800:W0.esp', EditorID: 'TestRace', Type: 'RACE', Winner: 'W0.esp',
  Plugins: ['W0.esp'], Level: 'onlyone', Rows: [],
};

const row = (Field: string, Values: string[], Kind: ConflictFieldRow['Kind'] = 'Value'): ConflictFieldRow => ({
  Field, Group: 'Semantic', DisplayLabel: Field, GroupLabel: '', Level: 0, Values,
  Differs: Values.some(v => v !== Values[0]), Statuses: [], Severity: 'conflict', Kind,
  IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
});

const npc: ConflictMatrix = {
  FormKey: '000900:Master.esm', EditorID: 'TestRaider', Type: 'NPC_', Winner: 'Patch.esp',
  Plugins: ['Master.esm', 'Patch.esp'], Level: 'conflict', Rows: [
    row('NPC_\\Full', ['Raider', 'Raider Boss']),
    row('NPC_\\CalcMinLevel', ['1', '5']),
    row('NPC_\\Race', ['000001:Master.esm', '000002:Master.esm'], 'FormID'),
    row('NPC_\\ShortName', ['Bandit', '']),
    row('NPC_\\AttackDamage', ['0', '0']),
  ],
};

const stubBackend = (details: () => Promise<string>) => vi.stubGlobal('chrome', { webview: { hostObjects: { backend: {
  GetRecordDetails: vi.fn(details),
  GetRecordPluginMatrix: vi.fn(async () => '[]'),
  GetContainmentPath: vi.fn(async () => '[]'),
} } } });

beforeEach(() => { jumps.length = 0; window.addEventListener('pet:record-jump', onJump); });
afterEach(() => { window.removeEventListener('pet:record-jump', onJump); cleanup(); vi.unstubAllGlobals(); });

it('shows a failed details read instead of an empty rail', async () => {
  stubBackend(async () => { throw new Error('details offline'); });
  render(<DetailRail matrix={matrix} />);
  expect(await screen.findByText('Could not load record details: details offline')).toBeTruthy();
});

it('keeps the containment path when the details read fails', async () => {
  vi.stubGlobal('chrome', { webview: { hostObjects: { backend: {
    GetRecordDetails: vi.fn(async () => { throw new Error('details offline'); }),
    GetRecordPluginMatrix: vi.fn(async () => '[]'),
    GetContainmentPath: vi.fn(async () => JSON.stringify([
      { Kind: 'CELL', Label: 'Vault111', FormKey: '000001:Master.esm' },
      { Kind: 'REFR', Label: 'Door', FormKey: '000002:Master.esm' },
    ])),
  } } } });
  render(<DetailRail matrix={matrix} />);
  expect(await screen.findByRole('button', { name: 'Vault111' })).toBeTruthy();
});

it('summarises conflicts with the same count as the record tab and opens the Conflicts tab', async () => {
  stubBackend(async () => '{}');
  const onOpenConflictsTab = vi.fn();
  render(<DetailRail matrix={npc} onOpenConflictsTab={onOpenConflictsTab} />);
  const head = await screen.findByRole('button', { name: /3 Conflicts/ });
  expect(head.textContent).toBe('3 Conflicts: 2 Values · 1 FormIDs');
  fireEvent.click(head);
  expect(onOpenConflictsTab).toHaveBeenCalledOnce();
});

it('links blank overrides and sections to the record grid', async () => {
  stubBackend(async () => '{}');
  render(<DetailRail matrix={npc} />);
  const banner = await screen.findByRole('alert');
  expect(banner.textContent).toContain('1 Blank Override:');
  fireEvent.click(within(banner).getByRole('button', { name: 'Short Name' }));
  fireEvent.click(screen.getByRole('button', { name: /Attacks/ }));
  expect(jumps).toEqual(['field:NPC_\\ShortName','section:attacks']);
  expect(screen.getByRole('button', { name: /Attacks/ }).textContent).toContain('1 · all 0');
});

it('lists the load order with a winner badge and keeps at least one column visible', async () => {
  stubBackend(async () => '{}');
  const view = render(<DetailRail matrix={npc} />);
  const items = view.container.querySelectorAll('.rail-stack li');
  expect([...items].map(li => li.querySelector('.rail-stack-idx')?.textContent)).toEqual(['01', '02']);
  expect(items[1].textContent).toContain('WINNER');
  fireEvent.click(await screen.findByRole('button', { name: 'Hide Master.esm column' }));
  expect((screen.getByRole('button', { name: 'Hide Patch.esp column' }) as HTMLButtonElement).disabled).toBe(true);
  fireEvent.click(screen.getByRole('button', { name: 'Show Master.esm column' }));
  expect((screen.getByRole('button', { name: 'Hide Patch.esp column' }) as HTMLButtonElement).disabled).toBe(false);
});

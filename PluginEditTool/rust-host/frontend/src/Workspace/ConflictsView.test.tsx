import { cleanup, render, screen } from '@testing-library/react';
import { afterEach, expect, it } from 'vitest';
import type { ConflictFieldRow, ConflictMatrix, ScalarPresentation } from '../core/backend';
import ConflictsView from './ConflictsView';

const crimeArrest: ScalarPresentation = {
  kind: 'enum', names: [{ value: 0, name: 'False' }, { value: 1, name: 'True' }],
};

afterEach(() => cleanup());

it('shows base and winner enum values by name with the raw number in the tooltip', () => {
  const row: ConflictFieldRow = {
    Field: 'FACT\\CrimeArrest', Group: 'Semantic', DisplayLabel: 'Arrest', GroupLabel: 'Semantic fields', Level: 0,
    Values: ['0', '1'], Differs: true, Statuses: ['only'], Severity: 'none', Kind: 'Value',
    IsSummary: false, HasChildren: false, EditKind: 'Enum', EnumOptions: null, RefType: null, RefTypes: null,
    Presentation: crimeArrest,
  };
  const matrix: ConflictMatrix = {
    FormKey: '000800:A.esp', EditorID: 'TestFaction', Type: 'FACT', Winner: 'B.esp',
    Plugins: ['A.esp', 'B.esp'], Level: 'conflict', Rows: [row],
  };
  render(
    <ConflictsView matrix={matrix} rows={[row]} layout="cards" onLayoutChange={() => {}} matrixView={null} anchors={null} />,
  );
  expect(screen.getByText('False').getAttribute('title')).toBe('0');
  expect(screen.getByText('True').getAttribute('title')).toBe('1');
});

it('hides card filters and collapse controls in matrix view', () => {
  const matrix: ConflictMatrix = {
    FormKey: '000800:A.esp', EditorID: 'Test', Type: 'FACT', Winner: 'B.esp',
    Plugins: ['A.esp', 'B.esp'], Level: 'conflict', Rows: [],
  };
  render(<ConflictsView matrix={matrix} rows={[]} layout="matrix" onLayoutChange={() => {}} matrixView={<div>Matrix content</div>} anchors={null} />);
  expect(screen.getByText('Matrix content')).toBeTruthy();
  expect(screen.queryByText('Collapse All')).toBeNull();
  expect(screen.queryByText('All Conflicts')).toBeNull();
  expect(screen.queryByText('Values')).toBeNull();
  expect(screen.queryByText('Flags')).toBeNull();
  expect(screen.queryByText('FormIDs')).toBeNull();
});

it('leaves a plugin hidden by a ModGroup out of the overridden-by list', () => {
  const row: ConflictFieldRow = {
    Field: 'FULL', Group: '', DisplayLabel: 'Name', GroupLabel: '', Level: 0,
    Values: ['Base', 'Mid', 'Last'], Differs: true, Statuses: [], Severity: 'conflict', Kind: 'Value',
    IsSummary: false, HasChildren: false, EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
  };
  const matrix: ConflictMatrix = {
    FormKey: '000800:A.esp', EditorID: 'Test', Type: 'WEAP', Winner: 'C.esp',
    Plugins: ['A.esp', 'B.esp', 'C.esp'], Level: 'conflict', Rows: [row], HiddenByModGroup: [false, true, false],
  };
  render(<ConflictsView matrix={matrix} rows={[row]} layout="cards" onLayoutChange={() => {}} matrixView={null} anchors={null} />);
  expect(screen.queryByText(/Overridden By/)).toBeNull();
});

import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import type { BulkTarget, ConflictFieldRow, ConflictMatrix, ElementActions } from '../../core/backend';
import type { useRecordActions } from './recordActions';
import RecordContextMenu from './RecordContextMenu';

afterEach(() => cleanup());

const row: ConflictFieldRow = {
  Field: 'Name', DisplayLabel: 'Name', Level: 0, Values: ['x'], Differs: false, Statuses: [],
  Severity: '', Kind: 'Value', Group: '', GroupLabel: '', IsSummary: false, HasChildren: false,
  EditKind: 'Text', EnumOptions: null, RefType: null, RefTypes: null,
};

const bulkStub = { bulkTargetsFor: (): BulkTarget[] => [], selectedCount: 0, copyElementToSelected: () => {}, removeElementFromSelected: () => {} };

function renderMenuFor(type: string, actions: Partial<typeof bulkStub> = {}, menuRow: ConflictFieldRow = row, elementActions: ElementActions | null = null) {
  const matrix: ConflictMatrix = {
    FormKey: '000800:Patch.esp', EditorID: 'Test', Type: type, Winner: 'Patch.esp',
    Plugins: ['Patch.esp'], Rows: [menuRow], Level: '',
  };
  return render(<RecordContextMenu
    menu={{ x: 0, y: 0, row: menuRow, col: 0 }} matrix={matrix} elementActions={elementActions}
    actions={{ ...bulkStub, ...actions } as unknown as ReturnType<typeof useRecordActions>} onEdit={() => {}}
    onEditConditions={() => {}} onShowTab={() => {}} />);
}

const subrecordRow: ConflictFieldRow = { ...row, Field: 'Authoring\\ICON[0]', DisplayLabel: 'Icon' };
const oneOtherTarget = [{ plugin: 'Other.esp', formKey: '000801:Other.esp' }];

it('offers Copy as disabled override only for an Initially Disabled capable type', () => {
  const { unmount } = renderMenuFor('REFR');
  expect(screen.getByText('Copy as disabled override into...')).toBeTruthy();
  unmount();
  renderMenuFor('WEAP');
  expect(screen.queryByText('Copy as disabled override into...')).toBeNull();
  expect(screen.getByText('Copy as override into...')).toBeTruthy();
});

it('offers the text export and rebuild actions and calls them', () => {
  const exportText = vi.fn();
  const importText = vi.fn();
  renderMenuFor('WEAP', { exportText, importText } as unknown as Partial<typeof bulkStub>);
  fireEvent.click(screen.getByText('Export to text folder...'));
  expect(exportText).toHaveBeenCalledWith(0);
  fireEvent.click(screen.getByText('Rebuild from text folder...'));
  expect(importText).toHaveBeenCalled();
});

it('offers Copy as wrapper only for a leveled list type', () => {
  const { unmount } = renderMenuFor('LVLI');
  expect(screen.getByText('Copy as wrapper into...')).toBeTruthy();
  unmount();
  renderMenuFor('NPC_');
  expect(screen.queryByText('Copy as wrapper into...')).toBeNull();
});

it('enables copy and remove to selected only for a subrecord element with another record picked', () => {
  const { unmount } = renderMenuFor('ARMO', { bulkTargetsFor: () => oneOtherTarget, selectedCount: 2 }, subrecordRow);
  expect((screen.getByText('Copy to selected records') as HTMLButtonElement).closest('button')!.disabled).toBe(false);
  expect((screen.getByText('Remove from selected records') as HTMLButtonElement).closest('button')!.disabled).toBe(false);
  unmount();
  renderMenuFor('ARMO', { bulkTargetsFor: () => oneOtherTarget, selectedCount: 1 }, subrecordRow);
  expect((screen.getByText('Copy to selected records') as HTMLButtonElement).closest('button')!.disabled).toBe(true);
});

it('keeps copy and remove to selected disabled for a non-subrecord element', () => {
  renderMenuFor('ARMO', { bulkTargetsFor: () => oneOtherTarget, selectedCount: 2 }, row);
  expect((screen.getByText('Copy to selected records') as HTMLButtonElement).closest('button')!.disabled).toBe(true);
});

it('passes the element row to copyElementToSelected with the column when enabled', () => {
  const copy = vi.fn();
  renderMenuFor('ARMO', { bulkTargetsFor: () => oneOtherTarget, selectedCount: 2, copyElementToSelected: copy }, subrecordRow);
  fireEvent.click(screen.getByText('Copy to selected records'));
  expect(copy).toHaveBeenCalledWith(0, subrecordRow);
});

it('offers both merged-patch modes next to Merge plugins and runs the matching action', () => {
  const mergedPatchListMerge = vi.fn();
  const mergedPatchWinnersForward = vi.fn();
  renderMenuFor('ARMO', { mergedPatchListMerge, mergedPatchWinnersForward } as unknown as Partial<typeof bulkStub>);
  fireEvent.click(screen.getByText('Merged patch (list merge)...'));
  expect(mergedPatchListMerge).toHaveBeenCalledTimes(1);
  expect(mergedPatchWinnersForward).not.toHaveBeenCalled();
  fireEvent.click(screen.getByText('Merged patch (winners forward)...'));
  expect(mergedPatchWinnersForward).toHaveBeenCalledTimes(1);
});

it('offers Merge plugins in the plugin section and runs the merge action', () => {
  const mergePlugins = vi.fn();
  renderMenuFor('ARMO', { mergePlugins } as unknown as Partial<typeof bulkStub>);
  fireEvent.click(screen.getByText('Merge plugins...'));
  expect(mergePlugins).toHaveBeenCalledTimes(1);
});

it('offers the FaceGen actions only on an NPC and runs them for the right scope', () => {
  const exportFaceGen = vi.fn();
  const faceGenStatus = vi.fn();
  const { unmount } = renderMenuFor('WEAP', { exportFaceGen, faceGenStatus } as never);
  expect(screen.queryByText(/Export FaceGen/)).toBeNull();
  expect(screen.queryByText(/Check FaceGen status/)).toBeNull();
  unmount();

  renderMenuFor('NPC_', { exportFaceGen, faceGenStatus, selectedCount: 3 } as never);
  fireEvent.click(screen.getByText('Export FaceGen (3 selected)'));
  fireEvent.click(screen.getByText('Export FaceGen for all NPCs in plugin'));
  fireEvent.click(screen.getByText('Check FaceGen status (3 selected)'));
  fireEvent.click(screen.getByText('Check FaceGen status for all NPCs in plugin'));
  expect(exportFaceGen).toHaveBeenNthCalledWith(1, 0, 'selected');
  expect(exportFaceGen).toHaveBeenNthCalledWith(2, 0, 'plugin');
  expect(faceGenStatus).toHaveBeenNthCalledWith(1, 0, 'selected');
  expect(faceGenStatus).toHaveBeenNthCalledWith(2, 0, 'plugin');
});

const structActions: ElementActions = {
  canAdd: false, templates: [], elementType: 'Subrecord', canRemove: false, canMoveUp: false, canMoveDown: false, canClear: false, count: 1,
};

it('offers Reset structure only when the element can be reset and runs it for the row', () => {
  const elementAction = vi.fn();
  const { unmount } = renderMenuFor('COBJ', { elementAction } as unknown as Partial<typeof bulkStub>, subrecordRow, structActions);
  expect(screen.queryByText('Reset structure')).toBeNull();
  unmount();
  renderMenuFor('COBJ', { elementAction } as unknown as Partial<typeof bulkStub>, subrecordRow, { ...structActions, canReset: true });
  fireEvent.click(screen.getByText('Reset structure'));
  expect(elementAction).toHaveBeenCalledWith('reset', subrecordRow, 0);
  expect(screen.queryByText('Next member')).toBeNull();
});

it('offers Next and Previous member only for a switchable union', () => {
  const elementAction = vi.fn();
  renderMenuFor('QUST', { elementAction } as unknown as Partial<typeof bulkStub>, subrecordRow, { ...structActions, canChangeMember: true });
  fireEvent.click(screen.getByText('Next member'));
  expect(elementAction).toHaveBeenLastCalledWith('nextMember', subrecordRow, 0);
  fireEvent.click(screen.getByText('Previous member'));
  expect(elementAction).toHaveBeenLastCalledWith('previousMember', subrecordRow, 0);
  expect(screen.queryByText('Reset structure')).toBeNull();
});

it('offers Mark Persistent and Mark Temporary when every selected record is a placed reference', () => {
  const markPlacedPersistent = vi.fn();
  const placed = { selectedAllPlaced: true, canMarkPlaced: () => true, markPlacedPersistent } as unknown as Partial<typeof bulkStub>;
  renderMenuFor('REFR', placed);
  fireEvent.click(screen.getByText('Mark Persistent'));
  fireEvent.click(screen.getByText('Mark Temporary'));
  expect(markPlacedPersistent).toHaveBeenNthCalledWith(1, 0, true);
  expect(markPlacedPersistent).toHaveBeenNthCalledWith(2, 0, false);
});

it('hides Mark Persistent when the selection holds a record that is not a placed reference', () => {
  renderMenuFor('REFR', { selectedAllPlaced: false, canMarkPlaced: () => true } as unknown as Partial<typeof bulkStub>);
  expect(screen.queryByText('Mark Persistent')).toBeNull();
  expect(screen.queryByText('Mark Temporary')).toBeNull();
});

it('disables Mark Persistent when the column plugin is not editable', () => {
  renderMenuFor('REFR', { selectedAllPlaced: true, canMarkPlaced: () => false } as unknown as Partial<typeof bulkStub>);
  expect(screen.getByText('Mark Persistent').closest('button')!.disabled).toBe(true);
});

it('enables Copy multiple to selected records with two records picked, for any row, and passes the column', () => {
  const copyAll = vi.fn();
  const { unmount } = renderMenuFor('ARMO', { bulkTargetsFor: () => oneOtherTarget, selectedCount: 2, copyAllToSelected: copyAll } as never, row);
  const button = screen.getByText('Copy multiple to selected records').closest('button')!;
  expect(button.disabled).toBe(false);
  fireEvent.click(button);
  expect(copyAll).toHaveBeenCalledWith(0);
  unmount();
  renderMenuFor('ARMO', { bulkTargetsFor: () => [], selectedCount: 1 }, row);
  expect((screen.getByText('Copy multiple to selected records').closest('button') as HTMLButtonElement).disabled).toBe(true);
});

it('offers both with-overwriting copy items and passes overwrite=true', () => {
  const copyAsOverrideInto = vi.fn();
  const deepCopyAsOverride = vi.fn();
  renderMenuFor('WEAP', { copyAsOverrideInto, deepCopyAsOverride } as never);

  fireEvent.click(screen.getByText('Copy as override (with overwriting) into...'));
  expect(copyAsOverrideInto).toHaveBeenCalledWith(0, true);
  fireEvent.click(screen.getByText('Deep copy as override (with overwriting) into...'));
  expect(deepCopyAsOverride).toHaveBeenCalledWith(0, true);
});

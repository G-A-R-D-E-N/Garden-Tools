import { cleanup, fireEvent, render, screen } from '@testing-library/react';
import { afterEach, beforeEach, expect, it, vi } from 'vitest';
import { DialogProvider } from '../core/dialogs';
import { showMeStep } from '../tutorial/showMe';
import OnboardingTour from './OnboardingTour';
import { conflictsOnlyFilter } from './recordFilter';
import RecordsWorkspace, { type RecordsWorkspaceProps } from './RecordsWorkspace';

vi.mock('./ExplorerTree', () => ({ default: () => <div data-testid="tree" /> }));
vi.mock('./ConflictsPanel', () => ({ default: () => <div /> }));
vi.mock('../panels/plugin/MastersPanel', () => ({ default: () => <div /> }));

beforeEach(() => {
  vi.spyOn(Element.prototype, 'getBoundingClientRect').mockReturnValue({ top: 10, left: 10, width: 100, height: 20 } as DOMRect);
});

afterEach(() => {
  cleanup();
  vi.restoreAllMocks();
});

it('swaps the plugin tree for the record filter and back with Remove Filter', () => {
  render(
    <DialogProvider><RecordsWorkspace {...{ treeMode: 'files', plugins: [{ Key: 'A.esp' }], favourites: [], recSel: {},
      recPicked: [], conflictSel: {}, mcpFeed: [], recordTab: 'grid', openRecords: [], activeKey: '', openRecord: null,
      recordLoading: false, search: '', onReloadMatrix: async () => {},
    } as unknown as RecordsWorkspaceProps} /></DialogProvider>,
  );
  expect(screen.getByTestId('tree')).toBeTruthy();
  fireEvent.click(screen.getByRole('button', { name: 'Record filter' }));
  expect(screen.queryByTestId('tree')).toBeNull();
  expect(screen.getByRole('button', { name: 'Show conflicts only' })).toBeTruthy();
  expect(screen.getByRole('option', { name: 'A.esp' })).toBeTruthy();
  fireEvent.click(screen.getByRole('button', { name: /Remove Filter/ }));
  expect(screen.getByTestId('tree')).toBeTruthy();
});

it('opens on the filter panel with the launch filter applied', () => {
  render(
    <DialogProvider><RecordsWorkspace {...{ treeMode: 'files', plugins: [{ Key: 'A.esp' }], favourites: [], recSel: {},
      recPicked: [], conflictSel: {}, mcpFeed: [], recordTab: 'grid', openRecords: [], activeKey: '', openRecord: null,
      recordLoading: false, search: '', onReloadMatrix: async () => {},
      startupFilter: { ...conflictsOnlyFilter(), signatures: 'NPC_', plugin: 'A.esp' },
    } as unknown as RecordsWorkspaceProps} /></DialogProvider>,
  );
  expect(screen.queryByTestId('tree')).toBeNull();
  expect((screen.getByLabelText('Signatures') as HTMLInputElement).value).toBe('NPC_');
  expect((screen.getByLabelText('Plugin') as HTMLSelectElement).value).toBe('A.esp');
  expect((screen.getByLabelText('Conflict loses') as HTMLInputElement).checked).toBe(true);
});

it('does not bring the launch filter back after Remove Filter or when the tree mode changes', () => {
  const props = { treeMode: 'files', plugins: [{ Key: 'A.esp' }], favourites: [], recSel: {},
    recPicked: [], conflictSel: {}, mcpFeed: [], recordTab: 'grid', openRecords: [], activeKey: '', openRecord: null,
    recordLoading: false, search: '', onReloadMatrix: async () => {}, conflicts: [],
    startupFilter: { ...conflictsOnlyFilter(), signatures: 'NPC_' },
  };
  const tree = (extra: object = {}) => (
    <DialogProvider><RecordsWorkspace {...{ ...props, ...extra } as unknown as RecordsWorkspaceProps} /></DialogProvider>
  );
  render(tree());
  expect((screen.getByLabelText('Signatures') as HTMLInputElement).value).toBe('NPC_');
  fireEvent.click(screen.getByRole('button', { name: /Remove Filter/ }));
  fireEvent.click(screen.getByRole('button', { name: 'Record filter' }));
  expect((screen.getByLabelText('Signatures') as HTMLInputElement).value).toBe('');

  cleanup();
  const second = render(tree());
  expect((screen.getByLabelText('Signatures') as HTMLInputElement).value).toBe('NPC_');
  second.rerender(tree({ treeMode: 'conflicts' }));
  second.rerender(tree());
  expect((screen.getByLabelText('Signatures') as HTMLInputElement).value).toBe('');
});

const showMeWorkspace = (treeMode: 'files' | 'conflicts', tour = true) => (
  <DialogProvider>
    {tour && <OnboardingTour steps={[showMeStep('records-search')!]} stepIndex={0} onNext={() => {}} onBack={() => {}} onSkip={() => {}} hideLanguage />}
    <RecordsWorkspace {...{ treeMode, plugins: [], favourites: [], recSel: {}, recPicked: [],
    conflictSel: {}, mcpFeed: [], recordTab: 'grid', openRecords: [], activeKey: '', openRecord: null,
    recordLoading: false, search: '', onReloadMatrix: async () => {},
  } as unknown as RecordsWorkspaceProps} />
  </DialogProvider>
);

const ring = () => document.querySelector('.tour-spotlight-ring');

it('anchors the records-search Show me step on the search box in Files mode', () => {
  render(showMeWorkspace('files'));
  expect(ring()).not.toBeNull();
});

it('falls back to the Files/Conflicts toggle in Conflicts mode (regression: no highlight)', () => {
  render(showMeWorkspace('conflicts'));
  expect(document.querySelector('[data-tour="records-search"]')).toBeNull();
  expect(ring()).not.toBeNull();
});

it('falls back to the toggle when the browser pane is hidden', () => {
  const { rerender } = render(showMeWorkspace('files', false));
  fireEvent.click(screen.getByRole('button', { name: 'Collapse record browser' }));
  rerender(showMeWorkspace('files'));
  expect(ring()).not.toBeNull();
});

import type { KeyboardEvent } from 'react';
import type { BulkTarget, ConflictMatrix } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import type { RecordActionContext } from './recordActionContext';
import { createRecordExtraActions } from './recordExtraActions';
import { createDeepCopyActions, createOverrideCopyActions, createVariantCopyActions } from './recordCopyActions';
import { createBulkActions, createCopyAllActions, createElementActions, createPlacedActions } from './recordElementActions';
import { createInjectActions } from './recordInjectActions';
import { createInspectActions, createRecordAuthoringActions } from './recordInspectActions';
import { createPluginCleanActions, createPluginFileActions, createPluginRewriteActions, createQuickCleanActions } from './recordPluginActions';

export const placedReferenceTypes = new Set(['REFR', 'ACHR', 'PGRE', 'PHZD', 'PMIS', 'PARW', 'PBAR', 'PBEA', 'PCON', 'PFLA']);

export const back = () => window.chrome?.webview?.hostObjects?.backend;

export const f2Edit = (edit: () => void) => ({
  tabIndex: -1,
  onKeyDown: (e: KeyboardEvent<HTMLElement>) => {
    if ((e.key === 'F2' || e.key === 'Enter') && !e.altKey && !e.ctrlKey && !e.metaKey && !e.shiftKey && e.target === e.currentTarget) { e.preventDefault(); edit(); }
  },
});

export type RecordHotkey = 'remove' | 'add' | 'up' | 'down' | 'copy' | 'cut' | 'paste' | 'save';

type HotkeyKeys = Pick<KeyboardEvent, 'key' | 'ctrlKey' | 'metaKey' | 'altKey' | 'shiftKey'>;

export function recordHotkey(e: HotkeyKeys): RecordHotkey | null {
  if (e.altKey || e.shiftKey) return null;
  const mod = e.ctrlKey || e.metaKey;
  if (!mod) return e.key === 'Delete' ? 'remove' : e.key === 'Insert' ? 'add' : null;
  if (e.key === 'Insert') return 'add';
  if (e.key === 'ArrowUp') return 'up';
  if (e.key === 'ArrowDown') return 'down';
  const k = e.key.toLowerCase();
  return k === 'c' ? 'copy' : k === 'x' ? 'cut' : k === 'v' ? 'paste' : k === 's' ? 'save' : null;
}

export function useRecordActions({ matrix, editablePlugins, closeMenu, setStatus, onReload, onPluginsChanged, selected = [], selectedTypes = [], setErrorStr, onStructureChanged, onOpenRecord }: {
  matrix: ConflictMatrix;
  editablePlugins: string[];
  closeMenu: () => void;
  setStatus: (status: string) => void;
  onReload: () => Promise<void>;
  onPluginsChanged?: () => void;
  selected?: BulkTarget[];
  selectedTypes?: string[];
  setErrorStr?: (message: string) => void;
  onStructureChanged?: (formKey: string) => void;
  onOpenRecord?: (formKey: string, plugin: string) => void;
}) {
  const { confirm: askConfirm, prompt: askPrompt, pickPlugin: askForTarget, compare: showCompare, mergePlugins: showMerge, checkErrors: showCheckErrors } = useDialogs();

  const ctx: RecordActionContext = {
    matrix, editablePlugins, selected, closeMenu, setStatus, setErrorStr, onReload, onPluginsChanged, onStructureChanged, onOpenRecord, back,
    askConfirm, askPrompt, askForTarget, showCompare, showMerge, showCheckErrors,
  };
  const selectedAllPlaced = placedReferenceTypes.has(matrix.Type) && selectedTypes.every(t => placedReferenceTypes.has(t));
  const canMarkPlaced = (col: number) => editablePlugins.includes(matrix.Plugins[col]);

  return {
    ...createRecordExtraActions(ctx),
    ...createOverrideCopyActions(ctx), ...createVariantCopyActions(ctx), ...createDeepCopyActions(ctx),
    ...createPluginFileActions(ctx), ...createPluginCleanActions(ctx), ...createQuickCleanActions(ctx),
    ...createPluginRewriteActions(ctx), ...createInjectActions(ctx),
    ...createInspectActions(ctx), ...createRecordAuthoringActions(ctx),
    ...createElementActions(ctx), ...createPlacedActions(ctx), ...createBulkActions(ctx), ...createCopyAllActions(ctx),
    selectedCount: selected.length, selectedAllPlaced, canMarkPlaced,
  };
}

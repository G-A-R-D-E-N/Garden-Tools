import type { Backend, CellHost, CellListItem } from '../../../core/backend';
import type { DialogApi } from '../../../core/useDialogs';
import { errorText } from '../../../core/errors';
import { preparePatchPlugin } from './cellPatchTarget';

class CancelledAction extends Error {}

export type CellListBackend = Pick<
  Backend,
  'GetActivePlugins' | 'CreatePlugin' | 'SavePlugin' | 'CreateInteriorCell' | 'DuplicateInteriorCell' | 'CreateWorldspace' | 'DeleteCell'
>;

export interface CellListActionDeps {
  backend: CellListBackend | undefined;
  cell: Pick<CellHost, 'SetCellProperties'> | null | undefined;
  dialogs: Pick<DialogApi, 'prompt' | 'pickPlugin' | 'confirm'>;
  defaultTarget: string;
  report: (status: string, logLine: string) => void;
  onChanged: (formKey: string, target: string) => void | Promise<void>;
  onDeleted: (formKey: string, target: string) => void | Promise<void>;
  onWorldspaceCreated: (worldspace: string, editorId: string, target: string) => void | Promise<void>;
}

export interface CellListActions {
  canCreate: boolean;
  canDuplicate: boolean;
  canRename: boolean;
  canDelete: boolean;
  canCreateWorldspace: boolean;
  newInteriorCell: () => Promise<void>;
  newWorldspace: () => Promise<void>;
  deleteCell: (item: CellListItem) => Promise<void>;
  duplicateCell: (item: CellListItem) => Promise<void>;
  renameCell: (item: CellListItem) => Promise<void>;
}

export function editorIdProblem(value: string): string | null {
  if (!value.trim()) return 'Enter an editor ID.';
  if (/\s/.test(value)) return 'Editor IDs cannot contain spaces.';
  if (!/^[\x21-\x7e]+$/.test(value)) return 'Use plain letters, digits and punctuation.';
  return null;
}

function parseReply(raw: unknown): Record<string, unknown> {
  const reply = typeof raw === 'string' ? JSON.parse(raw) as unknown : raw;
  if (!reply || typeof reply !== 'object') throw new Error(String(raw));
  const object = reply as Record<string, unknown>;
  if (typeof object.error === 'string') throw new Error(object.error);
  return object;
}

export function cellOwner(formKey: string): string {
  const colon = formKey.indexOf(':');
  return colon < 0 ? '' : formKey.slice(colon + 1).trim();
}

function plural(count: number, word: string, many = word + 's'): string {
  return `${count} ${count === 1 ? word : many}`;
}

export function createCellListActions(deps: CellListActionDeps): CellListActions {
  const { backend, cell, dialogs, defaultTarget, report, onChanged, onDeleted, onWorldspaceCreated } = deps;

  const askEditorId = (title: string, defaultValue: string, description: string, placeholder = 'MyNewInterior') => dialogs.prompt({
    title,
    label: 'Editor ID',
    defaultValue,
    placeholder,
    description,
    confirmLabel: 'Next',
    validate: editorIdProblem,
  });

  const askTarget = (title: string, description: string, confirmLabel: string) => dialogs.pickPlugin({
    title, description, confirmLabel, defaultTarget,
  });

  const save = async (target: string): Promise<string | null> => {
    const reply = await backend!.SavePlugin(target, '');
    return /error|fail/i.test(reply) ? reply : null;
  };

  const run = async (
    label: string,
    work: () => Promise<{ formKey: string; target: string; done: string; after?: () => void | Promise<void> }>,
  ) => {
    try {
      const { formKey, target, done, after } = await work();
      const saveProblem = await save(target);
      if (saveProblem) report(`${done}, but saving ${target} reported: ${saveProblem}`, `• ${done} in memory; save: ${saveProblem}`);
      else report(done, `• ${done}`);
      await (after ? after() : onChanged(formKey, target));
    } catch (e) {
      if (e instanceof CancelledAction) return;
      const message = errorText(e);
      report(`${label} failed: ${message}`, `✗ ${label}: ${message}`);
    }
  };

  const prepare = async (target: string) => {
    const failure = await preparePatchPlugin(backend, target);
    if (failure) throw new Error(failure);
  };

  return {
    canCreate: typeof backend?.CreateInteriorCell === 'function',
    canDuplicate: typeof backend?.DuplicateInteriorCell === 'function',
    canRename: !!backend && typeof cell?.SetCellProperties === 'function',
    canDelete: typeof backend?.DeleteCell === 'function',
    canCreateWorldspace: typeof backend?.CreateWorldspace === 'function',

    newInteriorCell: () => run('New interior cell', async () => {
      const editorId = await askEditorId('New interior cell', '', 'The new cell starts empty, with default lighting.');
      if (editorId === null) throw new CancelledAction();
      const picked = await askTarget('Create the interior cell in', `New interior cell ${editorId}.`, 'Create');
      if (!picked) throw new CancelledAction();
      await prepare(picked.target);
      const reply = parseReply(await backend!.CreateInteriorCell!(picked.target, editorId.trim()));
      const formKey = String(reply.formKey ?? '');
      if (!formKey) throw new Error('The backend did not return the new cell.');
      return { formKey, target: picked.target, done: `Created interior cell ${editorId.trim()} (${formKey}) in ${picked.target}` };
    }),

    newWorldspace: () => run('New worldspace', async () => {
      const editorId = await askEditorId(
        'New worldspace',
        '',
        'The worldspace starts with no exterior cells. Add them with Create exterior CELL in grid mode.',
        'MyNewWorld',
      );
      if (editorId === null) throw new CancelledAction();
      const name = editorId.trim();
      const picked = await askTarget('Create the worldspace in', `New worldspace ${name}.`, 'Create');
      if (!picked) throw new CancelledAction();
      await prepare(picked.target);
      const reply = parseReply(await backend!.CreateWorldspace!(picked.target, name));
      const worldspace = String(reply.worldspace ?? '');
      if (!worldspace) throw new Error('The backend did not return the new worldspace.');
      return {
        formKey: worldspace,
        target: picked.target,
        done: `Created worldspace ${name} (${worldspace}) in ${picked.target}`,
        after: () => onWorldspaceCreated(worldspace, name, picked.target),
      };
    }),

    deleteCell: item => run('Delete cell', async () => {
      const name = item.editorId || item.formKey;
      const owner = cellOwner(item.formKey);
      if (!owner) throw new Error(`${item.formKey} has no plugin name.`);
      const confirmed = await dialogs.confirm({
        title: `Delete ${name}?`,
        message: `This removes ${name} and every reference, navmesh and landscape record in it from ${owner}. `
          + 'It is refused while anything outside the cell still points at it.',
        confirmLabel: 'Delete',
        danger: true,
      });
      if (!confirmed) throw new CancelledAction();
      const reply = parseReply(await backend!.DeleteCell!(owner, item.formKey));
      const references = Number(reply.references ?? 0);
      const navmeshes = Number(reply.navmeshes ?? 0);
      const navmeshNote = navmeshes > 0 ? ` and ${plural(navmeshes, 'navmesh', 'navmeshes')}` : '';
      return {
        formKey: item.formKey,
        target: owner,
        done: `Deleted ${name} with ${plural(references, 'reference')}${navmeshNote} from ${owner}`,
        after: () => onDeleted(item.formKey, owner),
      };
    }),

    duplicateCell: item => run('Duplicate cell', async () => {
      if (!item.interior) throw new Error('Only interior cells can be duplicated.');
      const source = item.editorId || item.formKey;
      const editorId = await askEditorId(
        `Duplicate ${source}`,
        item.editorId ? item.editorId + 'Copy' : '',
        'The copy gets new FormIDs for the cell and every reference in it. Navmeshes are not copied.',
      );
      if (editorId === null) throw new CancelledAction();
      const picked = await askTarget('Put the copy in', `Copy of ${source} as ${editorId}.`, 'Duplicate');
      if (!picked) throw new CancelledAction();
      await prepare(picked.target);
      const reply = parseReply(await backend!.DuplicateInteriorCell!(picked.target, item.formKey, editorId.trim()));
      const formKey = String(reply.formKey ?? '');
      if (!formKey) throw new Error('The backend did not return the copied cell.');
      const references = Number(reply.references ?? 0);
      const skipped = Number(reply.navmeshesSkipped ?? 0);
      const navmeshNote = skipped > 0 ? `; ${plural(skipped, 'navmesh', 'navmeshes')} not copied` : '';
      return {
        formKey,
        target: picked.target,
        done: `Duplicated ${source} as ${editorId.trim()} (${formKey}) with ${plural(references, 'reference')}${navmeshNote}`,
      };
    }),

    renameCell: item => run('Rename cell', async () => {
      const current = item.editorId || item.formKey;
      const editorId = await askEditorId(`Rename ${current}`, item.editorId, 'Only the editor ID changes; the FormID stays the same.');
      if (editorId === null) throw new CancelledAction();
      const picked = await askTarget(
        'Save the new name in',
        'A cell from another plugin is copied into this plugin as an override first.',
        'Rename',
      );
      if (!picked) throw new CancelledAction();
      await prepare(picked.target);
      await cell!.SetCellProperties(item.formKey, picked.target, { EditorId: editorId.trim() });
      return { formKey: item.formKey, target: picked.target, done: `Renamed ${current} to ${editorId.trim()} in ${picked.target}` };
    }),
  };
}

export function useCellListActions(deps: CellListActionDeps): CellListActions {
  return createCellListActions(deps);
}

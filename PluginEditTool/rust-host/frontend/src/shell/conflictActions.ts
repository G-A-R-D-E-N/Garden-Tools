import type { ActivePlugin } from '../core/backend';
import { isOfficialMaster } from '../Editors/record/recordModel';
import type { ConfirmRequest, DialogApi } from '../core/useDialogs';

export interface CopyPick { formKey: string; source: string; editorId?: string }

export type PatchKind = 'merged' | 'lists';

export const hostBackend = () => window.chrome?.webview?.hostObjects?.backend;

export const PATCH_KINDS: Record<PatchKind, {
  label: string;
  description: string;
  defaultTarget: string;
  ordered?: boolean;
  run: (b: NonNullable<ReturnType<typeof hostBackend>>, patch: string, apply: boolean, order: string) => Promise<string>;
}> = {
  merged: {
    label: 'merged patch',
    description: 'The winning version of every record that two or more loaded plugins change is copied into this plugin.',
    defaultTarget: 'MergedPatch.esp',
    run: (b, patch, apply) => b.CreateMergedPatch('', patch, apply),
  },
  lists: {
    label: 'leveled-list merge',
    description: 'Leveled lists and form lists that several plugins change are merged into this plugin, keeping the entries each plugin added or removed.',
    defaultTarget: 'LeveledListMerge.esp',
    ordered: true,
    run: (b, patch, apply, order) => b.CreateListMergePatch('', patch, apply, order),
  },
};

type HostBackend = NonNullable<ReturnType<typeof hostBackend>>;

interface ActionUi {
  askConfirm: DialogApi['confirm'];
  setStatus: (message: string) => void;
  setErrorStr: (message: string) => void;
}

function sampleLines<T>(list: T[], line: (item: T) => string) {
  const more = list.length > 5 ? `\n...and ${list.length - 5} more.` : '';
  return list.slice(0, 5).map(line).join('\n') + more;
}

function overwriteRequest(res: { existing?: unknown; total: number }, patch: string): ConfirmRequest {
  const existing: { formKey: string; editorId?: string }[] = Array.isArray(res.existing) ? res.existing : [];
  return {
    title: 'Overwrite existing overrides?',
    message: `${existing.length} of the ${res.total} selected records already exist in ${patch}. ` +
      `Nothing has been copied yet.\n\n${sampleLines(existing, x => `${x.editorId || x.formKey} (${x.formKey})`)}`,
    confirmLabel: 'Overwrite and copy',
    danger: true,
  };
}

function losingRequest(res: { losing?: unknown; total: number }, patch: string): ConfirmRequest {
  const losing: { formKey: string; loadsAfter?: string[] }[] = Array.isArray(res.losing) ? res.losing : [];
  const sample = sampleLines(losing, x => `${x.formKey} (loses to ${(x.loadsAfter ?? []).join(', ')})`);
  return {
    title: 'Overrides will not win',
    message: `${patch} loads before other plugins that override ${losing.length} of the ` +
      `${res.total} selected records, so those copies will lose until ${patch} loads after them. ` +
      `Nothing has been copied yet.\n\n${sample}`,
    confirmLabel: 'Copy anyway',
  };
}

function reportCopy(
  res: { failures?: unknown; failed?: number; ok?: number; total?: number },
  picked: CopyPick[],
  patch: string,
  { setStatus, setErrorStr }: ActionUi,
) {
  const failures: { formKey?: string; reason?: string }[] = Array.isArray(res.failures) ? res.failures : [];
  const failureNote = res.failed ? ` ${res.failed} failed -- see the error list.` : '';
  if (res.failed) {
    const named = (formKey?: string) => {
      const editorId = picked.find(c => c.formKey === formKey)?.editorId;
      return editorId ? `${formKey} (${editorId})` : formKey || 'unknown record';
    };
    const lines = failures.map(f => `${named(f.formKey)}: ${f.reason || 'no reason given'}`);
    if (lines.length === 0) lines.push('(no details returned)');
    setErrorStr([`${res.failed} of ${res.total} records could not be copied into ${patch}:`, ...lines].join('\n'));
  }
  setStatus(`Copied ${res.ok}/${res.total} into ${patch}.${failureNote} Save ${patch} from a record's context menu, then enable it last.`);
}

export async function copyAsOverrides(b: HostBackend, picked: CopyPick[], patch: string, ui: ActionUi): Promise<boolean> {
  const items = JSON.stringify(picked.map(c => ({ formKey: c.formKey, source: c.source })));
  let overwrite = false;
  let allowLosing = false;
  const copy = async () => JSON.parse(await b.CopyAsOverrideMany(items, patch, overwrite, allowLosing));
  const cancelled = () => {
    ui.setStatus(`Batch copy cancelled -- ${patch} was left unchanged.`);
    return false;
  };
  let res = await copy();
  if (res.requiresOverwrite) {
    if (!(await ui.askConfirm(overwriteRequest(res, patch)))) return cancelled();
    overwrite = true;
    res = await copy();
  }
  if (res.requiresLoadOrderConfirmation) {
    if (!(await ui.askConfirm(losingRequest(res, patch)))) return cancelled();
    allowLosing = true;
    res = await copy();
  }
  reportCopy(res, picked, patch, ui);
  return !res.failed;
}

export function mergeOrderRequest(b: HostBackend, patch: string) {
  return {
    title: `Merge order for ${patch}`,
    description: 'By default the plugins merge in load order, so the last one wins. Open Set merge order to choose which plugin overwrites which.',
    confirmLabel: 'Preview',
    exclude: patch,
    loadPlugins: async () => (JSON.parse(await b.GetActivePlugins()) as ActivePlugin[])
      .filter(p => p.Editable && !isOfficialMaster(p.Name))
      .sort((x, y) => x.LoadOrder - y.LoadOrder).map(p => p.Name),
  };
}

export async function previewAndBuild(
  b: HostBackend,
  kind: PatchKind,
  patch: string,
  order: string,
  { askConfirm, setStatus }: ActionUi,
): Promise<boolean> {
  const spec = PATCH_KINDS[kind];
  const preview = await spec.run(b, patch, false, order);
  if (!preview.startsWith('DRY RUN')) { setStatus(preview); return false; }
  const proceed = await askConfirm({
    title: `Build ${spec.label}`,
    message: `${preview}\n\nWrite these into ${patch}?`,
    confirmLabel: 'Build',
  });
  if (!proceed) {
    setStatus(`Build ${spec.label} cancelled -- ${patch} was left unchanged.`);
    return false;
  }
  const done = await spec.run(b, patch, true, order);
  const summary = done.replace(/ Ensure .*? SavePlugin to persist\./, '');
  if (!(Number(/forwarded (\d+) of/.exec(done)?.[1]) > 0)) { setStatus(summary); return false; }
  setStatus(`${summary} Save ${patch} from a record's context menu, then load it last.`);
  return true;
}

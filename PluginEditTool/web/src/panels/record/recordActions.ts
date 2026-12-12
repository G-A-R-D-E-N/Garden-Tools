import type { KeyboardEvent } from 'react';
import { getCell, getMasters, type ActivePlugin, type BulkTarget, type ConflictFieldRow, type ConflictMatrix, type MastersListResult } from '../../core/backend';
import { useDialogs } from '../../core/useDialogs';
import type { CompareRow } from '../../core/PluginCompareDialog';
import { errorText, saveReplyText } from '../../core/errors';
import { objectBoundsPreview, recalculateObjectBounds } from './objectBounds';

export const placedReferenceTypes = new Set(['REFR', 'ACHR', 'PGRE', 'PHZD', 'PMIS', 'PARW', 'PBAR', 'PBEA', 'PCON', 'PFLA']);

export const back = () => window.chrome?.webview?.hostObjects?.backend;

const QUICK_CLEAN_PASSES = 3;
const reportedCount = (text: string, pattern: RegExp) => Number(pattern.exec(text)?.[1] ?? 0);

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

  const copyAsOverrideInto = async (col: number, overwrite = false) => {
    closeMenu();
    const picked = await askForTarget({
      title: overwrite ? 'Copy as override (with overwriting) into' : 'Copy as override into',
      description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[col]} into the plugin you choose, as an override.${overwrite ? ' An override already in that plugin is replaced without asking.' : ''}`,
      confirmLabel: 'Copy', defaultTarget: editablePlugins[0] ?? '',
    });
    if (picked) await copyInto(col, picked.target, overwrite);
  };

  const copyAsDisabledOverrideInto = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const picked = await askForTarget({
      title: 'Copy as disabled override into',
      description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[col]} as an override and marks the copy Initially Disabled.`,
      confirmLabel: 'Copy', defaultTarget: editablePlugins[0] ?? '',
    });
    if (!picked) return;
    setStatus('Copying…');
    try {
      const msg = await b.CopyAsDisabledOverride(matrix.Plugins[col], matrix.FormKey, picked.target, false);
      setStatus(msg.startsWith('LOSES:') || msg.startsWith('EXISTS:')
        ? `Not copied -- ${msg.slice(msg.indexOf(':') + 1).trim()}` : msg);
      await onReload();
    } catch (e) { setStatus('Copy failed: ' + errorText(e)); }
  };

  const copyAsWrapperInto = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const picked = await askForTarget({
      title: 'Copy as wrapper into',
      description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[col]} into the plugin you choose as a new record, then overrides ${matrix.FormKey} there as a leveled list whose single entry is that copy.`,
      confirmLabel: 'Create', defaultTarget: editablePlugins[0] ?? '',
    });
    if (!picked) return;
    const sourceEditorId = matrix.EditorID.toLowerCase();
    const editorId = await askPrompt({
      title: 'Copy as wrapper',
      label: 'EditorID for the wrapped copy',
      placeholder: 'Leave empty for no EditorID',
      confirmLabel: 'Create',
      validate: v => v.trim().toLowerCase() === sourceEditorId && sourceEditorId !== ''
        ? `The wrapped copy needs an EditorID different from ${matrix.EditorID}.` : null,
    });
    if (editorId === null) return;
    setStatus('Creating wrapper…');
    try {
      const msg = await b.CopyAsWrapper(matrix.Plugins[col], matrix.FormKey, picked.target, editorId.trim() || null);
      setStatus(msg.startsWith('LOSES:') ? `Not copied -- ${msg.slice(6).trim()}` : msg);
      await onReload();
      onPluginsChanged?.();
    } catch (e) { setStatus('Copy failed: ' + errorText(e)); }
  };

  const copyInto = async (col: number, target: string, overwrite = false) => {
    closeMenu();
    const b = back();
    if (!b) return;
    setStatus('Copying…');
    try {
      let allowLosing = false;
      let msg = await b.CopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, overwrite);

      if (msg.startsWith('LOSES:')) {
        const proceed = await askConfirm({
          title: 'Override will not win',
          message: msg.slice('LOSES:'.length).trim(),
          confirmLabel: 'Copy anyway',
        });
        if (!proceed) { setStatus(`Copy cancelled -- ${target} was left unchanged.`); return; }
        allowLosing = true;
        msg = await b.CopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, overwrite, true);
      }

      if (msg.startsWith('EXISTS:')) {
        const proceed = await askConfirm({
          title: 'Record already exists in target plugin',
          message: msg.slice('EXISTS:'.length).trim(),
          confirmLabel: 'Overwrite',
          danger: true,
        });
        if (!proceed) { setStatus('Copy cancelled -- the existing override was left alone.'); return; }
        msg = await b.CopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, allowLosing);
      }
      setStatus(msg);


      await onReload();
      onPluginsChanged?.();
    }
    catch (e) { setStatus('Copy failed: ' + errorText(e)); }
  };

  const savePlugin = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    setStatus('Saving plugin…');
    try { setStatus(saveReplyText(await b.SavePlugin(matrix.Plugins[col], ''))); onPluginsChanged?.(); }
    catch (e) { setStatus('Save failed: ' + errorText(e)); }
  };

  const deleteRecord = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    if (!await askConfirm({ title: 'Remove record', danger: true, confirmLabel: 'Remove',
      message: `Remove ${matrix.EditorID || matrix.FormKey} from ${plug}?` })) return;
    setStatus('Deleting…');
    try { setStatus(await b.DeleteRecord(plug, matrix.FormKey)); await onReload(); }
    catch (e) { setStatus('Delete failed: ' + errorText(e)); }
  };

  const renumberFormId = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const cur = matrix.FormKey.split(':')[0];
    const next = await askPrompt({
      title: 'Change FormID',
      description: `Renumbers ${matrix.EditorID || matrix.FormKey} in ${plug}.`,
      label: 'New FormID (6-digit hex)', defaultValue: cur, placeholder: '001000',
      validate: v => /^[0-9a-fA-F]{1,6}$/.test(v.trim()) ? null : 'Six hex digits or fewer, e.g. 001000.',
    });
    if (!next) return;
    setStatus('Renumbering…');
    try { setStatus(await b.RenumberFormId(plug, matrix.FormKey, next)); await onReload(); }
    catch (e) { setStatus('Renumber failed: ' + errorText(e)); }
  };

  const compactEsl = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    if (!await askConfirm({ title: 'Compact to ESL', danger: true, confirmLabel: 'Compact',
      message: `Compact ${matrix.Plugins[col]} to ESL?\n\nThis renumbers every record's FormID into the 0x800-0xFFF range and can break references from other plugins.` })) return;
    setStatus('Compacting…');
    try { setStatus(await b.CompactToEsl(matrix.Plugins[col])); await onReload(); }
    catch (e) { setStatus('Compact failed: ' + errorText(e)); }
  };

  const mergePlugins = async () => {
    closeMenu();
    const b = back();
    if (!b) return;
    const result = await showMerge({
      loadPlugins: async () => (JSON.parse(await b.GetActivePlugins()) as ActivePlugin[])
        .sort((x, y) => x.LoadOrder - y.LoadOrder).map(p => p.Name),
      run: (sources, target, apply) => b.MergePlugins(sources.join(','), target, apply),
    });
    if (!result) return;
    setStatus(result);
    await onReload();
  };

  const mergedPatch = async (listMerge: boolean) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const result = await showMerge({
      loadPlugins: async () => (JSON.parse(await b.GetActivePlugins()) as ActivePlugin[])
        .sort((x, y) => x.LoadOrder - y.LoadOrder).map(p => p.Name),
      run: (sources, target, apply) => listMerge
        ? b.CreateFullMergedPatch(sources.join(','), target, apply)
        : b.CreateMergedPatch(sources.join(','), target, apply),
      title: listMerge ? 'Merged patch (list merge)' : 'Merged patch (winners forward)',
      description: listMerge
        ? 'For records the checked plugins override, merges leveled-list entries, container items, faction relations, NPC factions, perks, '
          + 'actor effects, keywords and form lists (lists named ...OrderedList keep their order) into the patch, so the additions and removals of every plugin survive. '
          + 'Other records are left to the load-order winner. The checked plugins are never changed.'
        : 'Copies the winning version of every record that two or more checked plugins change into the patch. '
          + 'Nothing inside a record is merged. The checked plugins are never changed.',
      previewOk: 'DRY RUN:',
      actionLabel: 'Create patch',
    });
    if (!result) return;
    setStatus(result);
    await onReload();
  };
  const mergedPatchListMerge = () => mergedPatch(true);
  const mergedPatchWinnersForward = () => mergedPatch(false);

  const cleanMasters = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    try {
      const preview = await b.CleanUnusedMasters(plug, false);
      if (!preview.startsWith('DRY RUN:')) { setStatus(preview); return; }
      if (!await askConfirm({ title: 'Clean Masters', confirmLabel: 'Remove unused',
        message: preview.replace('DRY RUN: would remove', 'Remove') + '\n\nSave Plugin afterwards to write the change.' })) return;
      setStatus('Cleaning masters…');
      setStatus(await b.CleanUnusedMasters(plug, true));
      await onReload();
    } catch (e) { setStatus('Clean masters failed: ' + errorText(e)); }
  };

  const cleanPlugin = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    if (!await askConfirm({ title: 'Clean (UDR)', confirmLabel: 'Clean',
      message: `Clean (UDR) ${matrix.Plugins[col]}?\n\nThis undeletes and disables every deleted placed reference in the plugin. Other deleted records are left alone.` })) return;
    setStatus('Cleaning…');
    try { setStatus(await b.CleanPlugin(matrix.Plugins[col])); await onReload(); }
    catch (e) { setStatus('Clean failed: ' + errorText(e)); }
  };


  const copyAsNewRecord = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const picked = await askForTarget({
      title: 'Copy as new record',
      description: `Duplicates ${matrix.EditorID || matrix.FormKey} under a fresh FormID in the plugin you choose.`,
      confirmLabel: 'Duplicate',
      defaultTarget: editablePlugins[0] ?? '',
      extraField: {
        label: 'EditorID for the new record',
        defaultValue: (matrix.EditorID || 'NewRecord') + 'DUP',
        placeholder: 'MyNewRecord',
      },
    });
    if (!picked) return;
    const { target, extra: edid } = picked;
    setStatus('Duplicating…');
    try { setStatus(await b.CopyAsNewRecord(matrix.Plugins[col], matrix.FormKey, target, edid)); await onReload(); }
    catch (e) { setStatus('Copy as new record failed: ' + errorText(e)); }
  };

  const deepCopyAsOverride = async (col: number, overwrite = false) => {
    closeMenu();
    const b = back();
    if (!b) return;
    if (matrix.Type === 'Cell' || matrix.Type === 'Worldspace') {
      setStatus(`${matrix.Type} does not support deep copy here -- copy it with Copy as Override and its placed objects individually.`);
      return;
    }
    const picked = await askForTarget({
      title: overwrite ? 'Deep copy as override (with overwriting)' : 'Deep copy as override',
      description: `Copies the record and the content it references into the plugin you choose. You get a dry run to confirm first.${overwrite ? ' Overrides already in that plugin are replaced without asking.' : ''}`,
      confirmLabel: 'Dry run',
      defaultTarget: editablePlugins[0] ?? 'ConflictPatch.esp',
    });
    if (!picked) return;
    const target = picked.target;
    setStatus('Scanning references…');
    try {
      const preview = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, false, false);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      if (!await askConfirm({ title: 'Confirm', message: preview, confirmLabel: 'Proceed' })) return;
      let allowLosing = false;
      let result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, overwrite);
      if (result.startsWith('LOSES:')) {
        const proceed = await askConfirm({
          title: 'Overrides will not win',
          message: result.slice('LOSES:'.length).trim(),
          confirmLabel: 'Copy anyway',
        });
        if (!proceed) { setStatus('Deep copy cancelled -- the target plugin was left unchanged.'); return; }
        allowLosing = true;
        result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, overwrite, 200, true);
      }
      if (result.startsWith('EXISTS:')) {
        const proceed = await askConfirm({
          title: 'Deep copy would replace existing overrides',
          message: result.slice('EXISTS:'.length).trim(),
          confirmLabel: 'Overwrite all and copy',
          danger: true,
        });
        if (!proceed) {
          setStatus('Deep copy cancelled -- the target plugin was left unchanged.');
          return;
        }
        result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, true, 200, allowLosing);
      }
      setStatus(result);
      await onReload();
    } catch (e) { setStatus('Deep copy failed: ' + errorText(e)); }
  };

  const changeReferencingRecords = async () => {
    closeMenu();
    const b = back();
    if (!b) return;
    const to = await askPrompt({
      title: 'Change referencing records',
      description: `Every record that references ${matrix.EditorID || matrix.FormKey} will point at this instead.`,
      label: 'Replacement record (FormKey or EditorID)', placeholder: '000800:MyPlugin.esp',
      validate: v => v.trim().length > 0 ? null : 'Enter a FormKey or EditorID.',
    });
    if (!to) return;
    const targetPick = await askForTarget({
      title: 'Write repointed records into',
      description: 'The rewritten records are written here as overrides.',
      confirmLabel: 'Dry run', defaultTarget: editablePlugins[0] ?? 'ConflictPatch.esp',
    });
    const target = targetPick?.target ?? '';
    if (!target) return;
    setStatus('Finding referencing records…');
    try {
      const preview = await b.ChangeReferencingRecords(matrix.FormKey, to, target, false);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      if (!await askConfirm({ title: 'Confirm', message: preview, confirmLabel: 'Proceed' })) return;
      setStatus(await b.ChangeReferencingRecords(matrix.FormKey, to, target, true));
      await onReload();
    } catch (e) { setStatus('Change referencing records failed: ' + errorText(e)); }
  };



  const removeItm = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    setStatus('Scanning for identical-to-master records…');
    try {
      const preview = await b.RemoveIdenticalToMaster(plug, false);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      if (!await askConfirm({ title: 'Remove from selected records', danger: true, confirmLabel: 'Remove',
        message: `${preview}\n\nRemove them from ${plug}?` })) return;
      setStatus(await b.RemoveIdenticalToMaster(plug, true));
      await onReload();
    } catch (e) { setStatus('Remove ITM failed: ' + errorText(e)); }
  };

  const quickAutoClean = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    setStatus('Scanning for identical-to-master records…');
    let itmPreview: string;
    try {
      itmPreview = await b.RemoveIdenticalToMaster(plug, false);
    } catch (e) { setStatus('Quick Auto Clean failed: ' + errorText(e)); return; }
    if (!await askConfirm({ title: 'Quick Auto Clean (UDR + ITM)', danger: true, confirmLabel: 'Clean',
      message: `${plug}

UDR: undeletes and disables every deleted placed reference in the plugin.

ITM: ${itmPreview}

Runs UDR, then ITM removal, and repeats while a pass changes something (up to ${QUICK_CLEAN_PASSES} passes).

Run it?` })) { setStatus(itmPreview); return; }
    const passes: string[] = [];
    let partial = '';
    try {
      for (let pass = 1; pass <= QUICK_CLEAN_PASSES; pass++) {
        setStatus(`Pass ${pass}: fixing UDR…`);
        const udr = await b.CleanPlugin(plug);
        partial = `UDR: ${udr}`;
        setStatus(`Pass ${pass}: removing ITM records…`);
        const itm = await b.RemoveIdenticalToMaster(plug, true);
        partial = '';
        passes.push(`UDR: ${udr} | ITM: ${itm}`);
        if (reportedCount(udr, /disabled (\d+) record/) === 0 && reportedCount(itm, /Removed (\d+) identical/) === 0) break;
      }
      setStatus(passes.length === 1 ? passes[0] : passes.map((line, i) => `Pass ${i + 1}: ${line}`).join('\n'));
      await onReload();
    } catch (e) {
      const done = partial ? [...passes, `${partial} | ITM: not run`] : passes;
      const lines = done.map((line, i) => `Pass ${i + 1}: ${line}`).join('\n');
      setStatus('Quick Auto Clean failed: ' + errorText(e) + (lines ? `\nCompleted before the failure:\n${lines}` : ''));
      await onReload();
    }
  };

  const addMasters = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const list = await askPrompt({
      title: 'Add masters',
      description: `Declares master files on ${plug}.`,
      label: 'Plugin filenames, comma separated', placeholder: 'Fallout4.esm, MyMod.esp',
      validate: v => v.trim().length > 0 ? null : 'Enter at least one plugin filename.',
    });
    if (!list) return;
    try { setStatus(await b.AddMasters(plug, list)); await onReload(); }
    catch (e) { setStatus('Add masters failed: ' + errorText(e)); }
  };



  const renumberPlugin = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const start = await askPrompt({
      title: 'Renumber FormIDs',
      description: `Renumbers every record in ${plug}. You get a dry run to confirm first.`,
      label: 'Starting object id (hex)', defaultValue: '001000',
      validate: v => /^[0-9a-fA-F]{1,6}$/.test(v.trim()) ? null : 'Six hex digits or fewer, e.g. 001000.',
    });
    if (!start) return;
    try {
      const preview = await b.RenumberPluginFormIds(plug, start, false);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      if (!await askConfirm({ title: 'Confirm', message: preview, confirmLabel: 'Proceed' })) return;
      setStatus(await b.RenumberPluginFormIds(plug, start, true));
      await onReload();
    } catch (e) { setStatus('Renumber failed: ' + errorText(e)); }
  };

  const injectIntoMaster = async (col: number) => {
    closeMenu();
    const b = back();
    const masters = getMasters();
    if (!b || !masters) return;
    const plug = matrix.Plugins[col];
    let names: string[];
    try {
      const parsed = JSON.parse(await masters.List(plug)) as MastersListResult;
      if (parsed.error) throw new Error(parsed.error);
      names = (parsed.masters ?? []).map(m => m.name);
    } catch (e) { setStatus('Inject failed: ' + errorText(e)); return; }
    if (names.length === 0) { setStatus(`${plug} has no masters to inject into.`); return; }
    const master = await askPrompt({
      title: 'Inject Forms into master',
      description: `Moves the records ${plug} owns into the master you name. Masters of ${plug}: ${names.join(', ')}.`,
      label: 'Master plugin', defaultValue: names[0],
      validate: v => names.includes(v.trim()) ? null : 'Enter one of the masters listed above.',
    });
    if (!master) return;
    const start = await askPrompt({
      title: 'Inject Forms into master',
      description: 'Starting object id in the master. The records take consecutive ids from here. You get a dry run to confirm first.',
      label: 'Starting object id (hex)', defaultValue: '000800',
      validate: v => /^[0-9a-fA-F]{1,6}$/.test(v.trim()) ? null : 'Six hex digits or fewer, e.g. 000800.',
    });
    if (!start) return;
    try {
      const preview = await b.InjectFormsIntoMaster(plug, master.trim(), start.trim(), false);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      if (!await askConfirm({ title: 'Confirm', message: preview, confirmLabel: 'Proceed' })) return;
      setStatus(await b.InjectFormsIntoMaster(plug, master.trim(), start.trim(), true));
      await onReload();
    } catch (e) { setStatus('Inject failed: ' + errorText(e)); }
  };

  const createSeq = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try { setStatus(await b.CreateSeqFile(matrix.Plugins[col], '')); }
    catch (e) { setStatus('Create SEQ failed: ' + errorText(e)); }
  };

  const faceGenTargets = (col: number, scope: 'selected' | 'plugin'): { plugin: string; keys: string[] }[] => {
    const plugin = matrix.Plugins[col];
    if (scope === 'plugin') return [{ plugin, keys: [] }];
    const picked = [{ plugin, formKey: matrix.FormKey }, ...selected];
    const byPlugin = new Map<string, Set<string>>();
    for (const t of picked) byPlugin.set(t.plugin, (byPlugin.get(t.plugin) ?? new Set()).add(t.formKey));
    return [...byPlugin].map(([p, keys]) => ({ plugin: p, keys: [...keys] }));
  };

  const faceGenReport = (verb: string, raws: string[], callFailures: string[] = []) => {
    const npcs: { formKey: string; editorId?: string; state: string; error?: string }[] = [];
    let files = 0;
    for (const raw of raws) {
      const res = JSON.parse(raw);
      files += res.filesWritten ?? 0;
      npcs.push(...res.npcs);
    }
    const failed = npcs.filter(n => n.state === 'error');
    if ((failed.length || callFailures.length) && setErrorStr) {
      setErrorStr([
        ...(failed.length ? [`${failed.length} of ${npcs.length} NPCs could not be checked or exported:`, ...failed.map(n => `${n.formKey}: ${n.error}`)] : []),
        ...(callFailures.length ? ['These plugins failed entirely:', ...callFailures] : []),
      ].join('\n'));
    }
    const count = (state: string) => npcs.filter(n => n.state === state).length;
    setStatus(`FaceGen ${verb}: ${npcs.length} NPC(s), ${count('missing')} missing, ${count('stale')} stale, ${count('current')} current`
      + (files ? `, ${files} file(s) written` : '') + (failed.length ? `, ${failed.length} failed -- see the error list` : '')
      + (callFailures.length ? `, ${callFailures.length} plugin(s) failed -- see the error list` : '') + '.');
  };

  const faceGenRun = async (verb: string, col: number, scope: 'selected' | 'plugin', call: (t: { plugin: string; keys: string[] }) => Promise<string>) => {
    const raws: string[] = [];
    const callFailures: string[] = [];
    for (const t of faceGenTargets(col, scope)) {
      try { raws.push(await call(t)); } catch (e) { callFailures.push(`${t.plugin}: ${errorText(e)}`); }
    }
    faceGenReport(verb, raws, callFailures);
  };

  const exportFaceGen = async (col: number, scope: 'selected' | 'plugin') => {
    closeMenu();
    const b = back();
    if (!b) return;
    try {
      await faceGenRun('exported', col, scope, t => b.ExportFaceGen(t.plugin, t.keys.length ? JSON.stringify(t.keys) : '', ''));
    } catch (e) { setStatus('FaceGen export failed: ' + errorText(e)); }
  };

  const faceGenStatus = async (col: number, scope: 'selected' | 'plugin') => {
    closeMenu();
    const b = back();
    if (!b) return;
    try {
      await faceGenRun('checked', col, scope, t => b.FaceGenStatus(t.plugin, t.keys.length ? JSON.stringify(t.keys) : ''));
    } catch (e) { setStatus('FaceGen check failed: ' + errorText(e)); }
  };

  const exportText = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const folder = await askPrompt({
      title: 'Export to text folder...',
      description: `Writes ${plug} as one text file per record, grouped by record type, in a ${plug}.fo4txt folder inside the folder you name. Use it to diff and review a plugin in git. The plugin is not changed.`,
      label: 'Output folder', placeholder: 'C:\\Work\\PluginText',
      validate: v => v.trim().length > 0 ? null : 'Enter a folder path.',
    });
    if (!folder) return;
    setStatus(`Exporting ${plug} to text...`);
    try { setStatus(await b.ExportPluginText(plug, folder.trim(), false)); }
    catch (e) { setStatus('Text export failed: ' + errorText(e)); }
  };

  const importText = async () => {
    closeMenu();
    const b = back();
    if (!b) return;
    const folder = await askPrompt({
      title: 'Rebuild from text folder...',
      description: 'Rebuilds a plugin from a .fo4txt folder made by Export to text folder.',
      label: 'The .fo4txt folder', placeholder: 'C:\\Work\\PluginText\\MyMod.esp.fo4txt',
      validate: v => v.trim().length > 0 ? null : 'Enter a folder path.',
    });
    if (!folder) return;
    const output = await askPrompt({
      title: 'Rebuild from text folder...',
      description: 'Writes a new plugin file. An existing file, an official plugin name and the game Data folder are refused.',
      label: 'New plugin file', placeholder: 'C:\\Mods\\MyMod\\MyMod.esp',
      validate: v => /\.(esp|esm|esl)$/i.test(v.trim()) ? null : 'Enter a path ending in .esp, .esm or .esl.',
    });
    if (!output) return;
    setStatus('Rebuilding the plugin from text...');
    try { setStatus(await b.ImportPluginText(folder.trim(), output.trim(), false)); }
    catch (e) { setStatus('Rebuild from text failed: ' + errorText(e)); }
  };

  const compareTo = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const path = await askPrompt({
      title: 'Compare to...',
      description: `Diffs ${plug} against another copy of it. The other file is only read.`,
      label: 'Path to the other .esp/.esm/.esl', placeholder: 'C:\\Backups\\MyMod.esp',
      validate: v => v.trim().length > 0 ? null : 'Enter a file path.',
    });
    if (!path) return;
    const otherPath = path.trim();
    try {
      const rows: CompareRow[] = JSON.parse(await b.ComparePluginTo(plug, otherPath));
      const count = (c: string) => rows.filter(r => r.Change === c).length;
      setStatus(rows.length === 0 ? `${plug} matches ${otherPath}.`
        : `${count('changed')} changed, ${count('added')} added, ${count('removed')} removed vs ${otherPath}.`);
      await showCompare({
        plugin: plug, otherPath, rows,
        loadRecord: async formKey => JSON.parse(await b.ComparePluginTo(plug, otherPath, formKey)),
      });
    } catch (e) { setStatus('Compare failed: ' + errorText(e)); }
  };

  const checkForErrors = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const cell = getCell();
    await showCheckErrors({
      plugin: plug,
      record: matrix.FormKey ? { formKey: matrix.FormKey, type: matrix.Type } : undefined,
      onOpenRecord,
      run: async scope => JSON.parse(await b.CheckForErrors(plug, 500, scope.formKey ?? '', scope.signature ?? '')),
      makePersistent: cell && editablePlugins.includes(plug) ? async targets => {
        const r = JSON.parse(await cell.SetPlacedReferencesPersistent(targets, plug, true)) as { changed: number; unchanged: number };
        onPluginsChanged?.();
        targets.forEach(k => onStructureChanged?.(k));
        await onReload();
        return `${r.changed} reference(s) marked Persistent in ${plug}${r.unchanged ? `, ${r.unchanged} already were` : ''}.`;
      } : undefined,
    });
  };

  const findUnreachable = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    setStatus(`Building reachable info for ${plug}…`);
    try {
      const report: { Total: number; BySignature: Record<string, number>; Records: { FormKey: string; Signature: string }[] } =
        JSON.parse(await b.FindUnreachable(plug, 20));
      setStatus(report.Total === 0 ? `Every record in ${plug} is reachable.`
        : `${report.Total} unreachable record(s) in ${plug}: `
          + Object.entries(report.BySignature).sort((a, c) => c[1] - a[1]).map(([s, n]) => `${s} ${n}`).join(', ')
          + '\n' + report.Records.map(r => `${r.Signature} ${r.FormKey}`).join('\n')
          + (report.Total > report.Records.length ? `\n…and ${report.Total - report.Records.length} more` : ''));
    } catch (e) { setStatus('Reachable info failed: ' + errorText(e)); }
  };

  const updateOnam = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try { setStatus(await b.UpdateOnam(matrix.Plugins[col])); await onReload(); }
    catch (e) { setStatus('ONAM update failed: ' + errorText(e)); }
  };

  const lootReport = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try { setStatus(await b.LootCleaningReport(matrix.Plugins[col])); }
    catch (e) { setStatus('LOOT report failed: ' + errorText(e)); }
  };

  const recalculateBounds = async (col: number, wholePlugin = false) => {
    closeMenu();
    const plugin = matrix.Plugins[col];
    try {
      const wrote = await recalculateObjectBounds({
        plugin, formKeys: wholePlugin ? null : [matrix.FormKey], setStatus,
        confirm: report => askConfirm({ title: 'Recalculate object bounds', confirmLabel: 'Write bounds', message: objectBoundsPreview(report) }),
      });
      if (wrote) await onReload();
    } catch (e) { setStatus('Bounds recalculation failed: ' + errorText(e)); }
  };

  const checkCircularLeveled = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    setStatus('Checking leveled lists…');
    try { setStatus(await b.CheckCircularLeveledLists(matrix.Plugins[col])); }
    catch (e) { setStatus('Check failed: ' + errorText(e)); }
  };

  const copyText = (what: string, text: string) => {
    closeMenu();
    void navigator.clipboard?.writeText(text);
    setStatus(`Copied ${what}: ${text}`);
  };

  const elementAction = async (
    kind: 'add' | 'remove' | 'up' | 'down' | 'clear' | 'reset' | 'nextMember' | 'previousMember',
    r: ConflictFieldRow, col: number, template = '',
  ) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    try {
      let msg: string;
      switch (kind) {
        case 'add':    msg = await b.AddElement(plug, matrix.FormKey, r.Field, template); break;
        case 'remove': msg = await b.RemoveElement(plug, matrix.FormKey, r.Field); break;
        case 'up':     msg = await b.MoveElement(plug, matrix.FormKey, r.Field, -1); break;
        case 'down':   msg = await b.MoveElement(plug, matrix.FormKey, r.Field, 1); break;
        case 'clear':
          if (!await askConfirm({ title: 'Clear list', danger: true, confirmLabel: 'Clear',
            message: `Clear every entry from ${r.DisplayLabel || r.Field} in ${plug}?` })) return;
          msg = await b.ClearElement(plug, matrix.FormKey, r.Field); break;
        case 'reset':
          if (!await askConfirm({ title: 'Reset structure', danger: true, confirmLabel: 'Reset',
            message: `Reset ${r.DisplayLabel || r.Field} in ${plug} to its default values?` })) return;
          msg = await b.ResetElement(plug, matrix.FormKey, r.Field); break;
        case 'nextMember':
        case 'previousMember':
          if (!await askConfirm({ title: 'Change member', danger: true, confirmLabel: 'Change',
            message: `Switch ${r.DisplayLabel || r.Field} in ${plug} to its ${kind === 'nextMember' ? 'next' : 'previous'} member? The current member's data is discarded.` })) return;
          msg = await b.ChangeElementMember(plug, matrix.FormKey, r.Field, kind === 'nextMember' ? 1 : -1); break;
      }
      setStatus(msg);
      onStructureChanged?.(matrix.FormKey);
      await onReload();
    } catch (e) { setStatus('Failed: ' + errorText(e)); }
  };

  const selectedAllPlaced = placedReferenceTypes.has(matrix.Type) && selectedTypes.every(t => placedReferenceTypes.has(t));
  const canMarkPlaced = (col: number) => editablePlugins.includes(matrix.Plugins[col]);

  const markPlacedPersistent = async (col: number, persistent: boolean) => {
    closeMenu();
    const c = getCell();
    if (!c) return;
    const word = persistent ? 'Persistent' : 'Temporary';
    const keys = [...new Set([matrix.FormKey, ...selected.map(s => s.formKey)])];
    setStatus(`Marking ${keys.length} reference(s) ${word}…`);
    try {
      const r = JSON.parse(await c.SetPlacedReferencesPersistent(keys, matrix.Plugins[col], persistent)) as { changed: number; unchanged: number };
      setStatus(`${r.changed} reference(s) marked ${word}${r.unchanged ? `, ${r.unchanged} already were` : ''}.`);
      onPluginsChanged?.();
      keys.forEach(k => onStructureChanged?.(k));
      await onReload();
    } catch (e) { setStatus(`Mark ${word} failed: ${errorText(e)}`); }
  };

  const bulkTargetsFor = (col: number): BulkTarget[] =>
    selected.filter(s => !(s.plugin === matrix.Plugins[col] && s.formKey === matrix.FormKey));

  const reportBulk = (verb: string, ...raws: string[]) => {
    const parsed: { applied: number; failures: { plugin: string; formKey: string; reason: string }[] }[] = raws.map(r => JSON.parse(r));
    const applied = parsed.reduce((n, p) => n + p.applied, 0);
    const lines = [...new Set(parsed.flatMap(p => p.failures.map(f => `${f.plugin} ${f.formKey}: ${f.reason}`)))];
    if (lines.length && setErrorStr) {
      setErrorStr([`${lines.length} of ${applied + lines.length} records could not be ${verb}:`, ...lines].join('\n'));
    }
    setStatus(`${applied} record(s) ${verb}.${lines.length ? ` ${lines.length} failed -- see the error list.` : ''}`);
  };

  const copyElementToSelected = async (col: number, r: ConflictFieldRow) => {
    closeMenu();
    const b = back();
    const targets = bulkTargetsFor(col);
    if (!b || targets.length === 0) return;
    try {
      reportBulk('copied', await b.CopyElementToSelected(matrix.Plugins[col], matrix.FormKey, r.Field, JSON.stringify(targets)));
      targets.forEach(t => onStructureChanged?.(t.formKey));
      await onReload();
    } catch (e) { setStatus('Copy to selected failed: ' + errorText(e)); }
  };

  const copyElementToPlugin = async (from: number, to: number, r: ConflictFieldRow) => {
    const b = back();
    if (!b) return;
    try {
      const target = [{ plugin: matrix.Plugins[to], formKey: matrix.FormKey }];
      reportBulk('copied', await b.CopyElementToSelected(matrix.Plugins[from], matrix.FormKey, r.Field, JSON.stringify(target)));
      onStructureChanged?.(matrix.FormKey);
      await onReload();
    } catch (e) { setStatus('Copy failed: ' + errorText(e)); }
  };

  const copyAllToSelected = async (col: number) => {
    closeMenu();
    const b = back();
    const targets = bulkTargetsFor(col);
    const rows = matrix.Rows.filter(r => /^Authoring\\(?!EDID)[^\\[\]]{4}(\[\d+\])?$/.test(r.Field) && (r.Values[col] ?? '') !== '');
    if (!b || targets.length === 0) return;
    if (rows.length === 0) { setStatus('Nothing to copy: this record has no subrecords in this plugin.'); return; }
    if (!await askConfirm({ title: 'Copy multiple to selected records', confirmLabel: 'Copy',
      message: `Copy ${rows.length} subrecord(s) of ${matrix.EditorID || matrix.FormKey} to ${targets.length} selected record(s)?` })) return;
    let copies = 0;
    const lines: string[] = [];
    for (const r of rows) {
      const name = r.DisplayLabel || r.Field;
      try {
        const res: { applied: number; failures: { plugin: string; formKey: string; reason: string }[] } =
          JSON.parse(await b.CopyElementToSelected(matrix.Plugins[col], matrix.FormKey, r.Field, JSON.stringify(targets)));
        copies += res.applied;
        lines.push(...res.failures.map(f => `${name} -> ${f.plugin} ${f.formKey}: ${f.reason}`));
      } catch (e) { lines.push(`${name}: ${errorText(e)}`); }
    }
    const subrecords = (n: number) => `${n} subrecord cop${n === 1 ? 'y' : 'ies'}`;
    if (lines.length && setErrorStr) {
      setErrorStr([`${subrecords(lines.length)} could not be made:`, ...lines].join('\n'));
    }
    setStatus(`${subrecords(copies)} written across ${targets.length} selected record(s).`
      + (lines.length ? ` ${lines.length} failed -- see the error list.` : ''));
    if (copies > 0) {
      targets.forEach(t => onStructureChanged?.(t.formKey));
      await onReload();
    }
  };

  const removeElementFromSelected = async (col: number, r: ConflictFieldRow) => {
    closeMenu();
    const b = back();
    const targets = bulkTargetsFor(col);
    if (!b || targets.length === 0) return;
    if (!await askConfirm({ title: 'Remove from selected records', danger: true, confirmLabel: 'Remove',
      message: `Remove ${r.DisplayLabel || r.Field} from ${targets.length} selected record(s)?` })) return;
    try {
      reportBulk('removed', await b.RemoveElementFromSelected(r.Field, JSON.stringify(targets)));
      targets.forEach(t => onStructureChanged?.(t.formKey));
      await onReload();
    } catch (e) { setStatus('Remove from selected failed: ' + errorText(e)); }
  };

  const createSchemaRecord = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const editorId = await askPrompt({
      title: `Create ${matrix.Type} record`, label: 'Editor ID', confirmLabel: 'Create',
      description: 'Create a record using the schema’s proven required defaults.',
      validate: value => value.includes('\0') ? 'Editor ID cannot contain a null character.' : null,
    });
    if (editorId === null) return;
    try {
      const created = JSON.parse(await b.CreateRecord(matrix.Plugins[col], matrix.Type, { schema: true, editorId }));
      setStatus(`Created ${created.formKey} in ${matrix.Plugins[col]}.`);
      await onReload();
      onPluginsChanged?.();
    } catch (e) { setStatus('Creation failed: ' + errorText(e)); }
  };

  const askImpact = () => {
    closeMenu();
    const id = matrix.EditorID || matrix.FormKey;
    const prompt =
      `What breaks if I change or renumber the record ${id} [${matrix.FormKey}] (${matrix.Type})? ` +
      `Use get_referenced_by on ${matrix.FormKey} to list every record and plugin that references it, ` +
      `then tell me which would break and how to patch them.`;
    window.dispatchEvent(new CustomEvent('fo4:ask-ai', { detail: prompt }));
    setStatus('Asked Claude about impact. See the chat panel.');
  };

  return {
    copyAsOverrideInto,
    copyInto,
    savePlugin,
    deleteRecord,
    renumberFormId,
    compactEsl,
    mergePlugins,
    mergedPatchListMerge,
    mergedPatchWinnersForward,
    cleanMasters,
    cleanPlugin,
    copyAsNewRecord,
    deepCopyAsOverride,
    changeReferencingRecords,
    removeItm,
    quickAutoClean,
    addMasters,
    renumberPlugin,
    injectIntoMaster,
    createSeq,
    exportFaceGen,
    faceGenStatus,
    checkCircularLeveled,
    exportText,
    importText,
    compareTo,
    checkForErrors,
    findUnreachable,
    lootReport,
    updateOnam,
    recalculateBounds,
    copyAsDisabledOverrideInto,
    copyAsWrapperInto,
    copyText,
    elementAction,
    copyElementToSelected,
    copyElementToPlugin,
    copyAllToSelected,
    removeElementFromSelected,
    bulkTargetsFor,
    selectedCount: selected.length,
    selectedAllPlaced,
    canMarkPlaced,
    markPlacedPersistent,
    createSchemaRecord,
    askImpact,
  };
}

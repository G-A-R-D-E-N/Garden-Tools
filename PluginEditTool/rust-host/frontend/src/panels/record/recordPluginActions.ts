import type { ActivePlugin } from '../../core/backend';
import { errorText, saveReplyText } from '../../core/errors';
import type { RecordActionContext } from './recordActionContext';

const QUICK_CLEAN_PASSES = 3;
const reportedCount = (text: string, pattern: RegExp) => Number(pattern.exec(text)?.[1] ?? 0);

export function createPluginFileActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, onPluginsChanged, back, askConfirm, askPrompt } = ctx;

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

  const createSeq = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try { setStatus(await b.CreateSeqFile(matrix.Plugins[col], '')); }
    catch (e) { setStatus('Create SEQ failed: ' + errorText(e)); }
  };

  return { savePlugin, deleteRecord, renumberFormId, compactEsl, createSeq };
}

export function createPluginCleanActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, back, askConfirm, askPrompt } = ctx;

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

  return { cleanMasters, cleanPlugin, removeItm, addMasters };
}

export function createQuickCleanActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, back, askConfirm } = ctx;

  const quickAutoClean = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const plug = matrix.Plugins[col];
    const itmPass = async (apply: boolean) => {
      try { return await b.RemoveIdenticalToMaster(plug, apply); }
      catch (e) {
        if (!errorText(e).includes('localized plugin is not cleaned of identical records')) throw e;
        return 'ITM skipped: the plugin is localized.';
      }
    };
    setStatus('Scanning for identical-to-master records…');
    let itmPreview: string;
    try {
      itmPreview = await itmPass(false);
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
        const itm = await itmPass(true);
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

  return { quickAutoClean };
}

export function createPluginRewriteActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, back, askConfirm, askPrompt, showMerge } = ctx;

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

  return { mergePlugins, mergedPatchListMerge, mergedPatchWinnersForward, renumberPlugin };
}

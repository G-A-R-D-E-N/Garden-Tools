import { getCell } from '../../core/backend';
import type { CompareRow } from '../../core/PluginCompareDialog';
import { errorText } from '../../core/errors';
import { callCellMethod, ensureEditSession } from '../cell/patch/cellPatchTarget';
import type { RecordActionContext } from './recordActionContext';

export function createInspectActions(ctx: RecordActionContext) {
  const { matrix, editablePlugins, closeMenu, setStatus, onReload, onPluginsChanged, onStructureChanged, onOpenRecord, back, askPrompt, showCompare, showCheckErrors } = ctx;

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
        const session = await ensureEditSession(b, plug);
        if (session.error) throw new Error(session.error);
        const r = JSON.parse(await callCellMethod(cell, 'SetPlacedReferencesPersistent', [targets, plug, true], session.sessionId)) as { requested: number; changed: number };
        const already = r.requested - r.changed;
        onPluginsChanged?.();
        targets.forEach(k => onStructureChanged?.(k));
        await onReload();
        return `${r.changed} reference(s) marked Persistent in ${plug}${already ? `, ${already} already were` : ''}.`;
      } : undefined,
    });
  };

  const copyText = (what: string, text: string) => {
    closeMenu();
    void navigator.clipboard?.writeText(text);
    setStatus(`Copied ${what}: ${text}`);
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

  return { compareTo, checkForErrors, copyText, askImpact };
}

export function createRecordAuthoringActions(ctx: RecordActionContext) {
  const { matrix, editablePlugins, closeMenu, setStatus, onReload, onPluginsChanged, back, askConfirm, askPrompt, askForTarget } = ctx;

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
      defaultNewName: 'ConflictPatch',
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

  return { changeReferencingRecords, createSchemaRecord };
}

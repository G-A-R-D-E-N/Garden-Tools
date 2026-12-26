import { errorText } from '../../core/errors';
import type { RecordActionContext } from './recordActionContext';

export function createOverrideCopyActions(ctx: RecordActionContext) {
  const { matrix, editablePlugins, closeMenu, setStatus, onReload, onPluginsChanged, back, askConfirm, askForTarget } = ctx;

  const copyAsOverrideInto = async (col: number, overwrite = false) => {
    closeMenu();
    const picked = await askForTarget({
      title: overwrite ? 'Copy as override (with overwriting) into' : 'Copy as override into',
      defaultNewName: 'ConflictPatch',
      description: `Copies ${matrix.EditorID || matrix.FormKey} from ${matrix.Plugins[col]} into the plugin you choose, as an override.${overwrite ? ' An override already in that plugin is replaced without asking.' : ''}`,
      confirmLabel: 'Copy', defaultTarget: editablePlugins[0] ?? '',
    });
    if (picked) await copyInto(col, picked.target, overwrite);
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

  const copyAsNewRecord = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const picked = await askForTarget({
      title: 'Copy as new record',
      defaultNewName: 'ConflictPatch',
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

  return { copyAsOverrideInto, copyInto, copyAsNewRecord };
}

export function createVariantCopyActions(ctx: RecordActionContext) {
  const { matrix, editablePlugins, closeMenu, setStatus, onReload, onPluginsChanged, back, askPrompt, askForTarget } = ctx;

  const copyAsDisabledOverrideInto = async (col: number) => {
    closeMenu();
    const b = back();
    if (!b) return;
    const picked = await askForTarget({
      title: 'Copy as disabled override into',
      defaultNewName: 'ConflictPatch',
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
      defaultNewName: 'ConflictPatch',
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

  return { copyAsDisabledOverrideInto, copyAsWrapperInto };
}

export function createDeepCopyActions(ctx: RecordActionContext) {
  const { matrix, editablePlugins, closeMenu, setStatus, onReload, back, askConfirm, askForTarget } = ctx;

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
      defaultNewName: 'ConflictPatch',
      description: `Copies the record, the records nested under it and the records of the same plugin it links to into the plugin you choose. You get a dry run to confirm first.${overwrite ? ' Overrides already in that plugin are replaced without asking.' : ''}`,
      confirmLabel: 'Dry run',
      defaultTarget: editablePlugins[0] ?? 'ConflictPatch.esp',
    });
    if (!picked) return;
    const target = picked.target;
    setStatus('Scanning references…');
    try {
      const preview = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, false, overwrite);
      setStatus(preview);
      if (!preview.startsWith('DRY RUN')) return;
      const needed = /Pass max_records=(\d+)/.exec(preview)?.[1];
      const limit: [number?] = needed ? [Number(needed)] : [];
      const [maxRecords] = limit;
      const confirmLabel = needed ? `Copy all ${needed} records` : 'Proceed';
      if (!await askConfirm({ title: 'Confirm', message: preview, confirmLabel })) return;
      let allowLosing = false;
      let result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, overwrite, ...limit);
      if (result.startsWith('LOSES:')) {
        const proceed = await askConfirm({
          title: 'Overrides will not win',
          message: result.slice('LOSES:'.length).trim(),
          confirmLabel: 'Copy anyway',
        });
        if (!proceed) { setStatus('Deep copy cancelled -- the target plugin was left unchanged.'); return; }
        allowLosing = true;
        result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, overwrite, maxRecords, true);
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
        result = await b.DeepCopyAsOverride(matrix.Plugins[col], matrix.FormKey, target, true, true, maxRecords, allowLosing);
      }
      setStatus(result);
      await onReload();
    } catch (e) { setStatus('Deep copy failed: ' + errorText(e)); }
  };

  return { deepCopyAsOverride };
}

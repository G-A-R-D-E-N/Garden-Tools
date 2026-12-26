import { getCell, type BulkTarget, type ConflictFieldRow } from '../../core/backend';
import { errorText } from '../../core/errors';
import { callCellMethod, ensureEditSession } from '../cell/patch/cellPatchTarget';
import type { RecordActionContext } from './recordActionContext';

export function createElementActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, onStructureChanged, back, askConfirm } = ctx;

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

  return { elementAction };
}

export function createPlacedActions(ctx: RecordActionContext) {
  const { matrix, selected, closeMenu, setStatus, onReload, onPluginsChanged, onStructureChanged, back } = ctx;

  const markPlacedPersistent = async (col: number, persistent: boolean) => {
    closeMenu();
    const c = getCell();
    if (!c) return;
    const word = persistent ? 'Persistent' : 'Temporary';
    const keys = [...new Set([matrix.FormKey, ...selected.map(s => s.formKey)])];
    setStatus(`Marking ${keys.length} reference(s) ${word}…`);
    try {
      const plug = matrix.Plugins[col];
      const session = await ensureEditSession(back(), plug);
      if (session.error) throw new Error(session.error);
      const r = JSON.parse(await callCellMethod(c, 'SetPlacedReferencesPersistent', [keys, plug, persistent], session.sessionId)) as { requested: number; changed: number };
      const already = r.requested - r.changed;
      setStatus(`${r.changed} reference(s) marked ${word}${already ? `, ${already} already were` : ''}.`);
      onPluginsChanged?.();
      keys.forEach(k => onStructureChanged?.(k));
      await onReload();
    } catch (e) { setStatus(`Mark ${word} failed: ${errorText(e)}`); }
  };

  return { markPlacedPersistent };
}

const otherSelected = ({ matrix, selected }: RecordActionContext, col: number): BulkTarget[] =>
  selected.filter(s => !(s.plugin === matrix.Plugins[col] && s.formKey === matrix.FormKey));

function reportBulk({ setStatus, setErrorStr }: RecordActionContext, verb: string, ...raws: string[]) {
  const parsed: { applied: number; failures: { plugin: string; formKey: string; reason: string }[] }[] = raws.map(r => JSON.parse(r));
  const applied = parsed.reduce((n, p) => n + p.applied, 0);
  const lines = [...new Set(parsed.flatMap(p => p.failures.map(f => `${f.plugin} ${f.formKey}: ${f.reason}`)))];
  if (lines.length && setErrorStr) {
    setErrorStr([`${lines.length} of ${applied + lines.length} records could not be ${verb}:`, ...lines].join('\n'));
  }
  setStatus(`${applied} record(s) ${verb}.${lines.length ? ` ${lines.length} failed -- see the error list.` : ''}`);
}

export function createBulkActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, onReload, onStructureChanged, back, askConfirm } = ctx;

  const bulkTargetsFor = (col: number) => otherSelected(ctx, col);

  const copyElementToSelected = async (col: number, r: ConflictFieldRow) => {
    closeMenu();
    const b = back();
    const targets = bulkTargetsFor(col);
    if (!b || targets.length === 0) return;
    try {
      reportBulk(ctx, 'copied', await b.CopyElementToSelected(matrix.Plugins[col], matrix.FormKey, r.Field, JSON.stringify(targets)));
      targets.forEach(t => onStructureChanged?.(t.formKey));
      await onReload();
    } catch (e) { setStatus('Copy to selected failed: ' + errorText(e)); }
  };

  const copyElementToPlugin = async (from: number, to: number, r: ConflictFieldRow) => {
    const b = back();
    if (!b) return;
    try {
      const target = [{ plugin: matrix.Plugins[to], formKey: matrix.FormKey }];
      reportBulk(ctx, 'copied', await b.CopyElementToSelected(matrix.Plugins[from], matrix.FormKey, r.Field, JSON.stringify(target)));
      onStructureChanged?.(matrix.FormKey);
      await onReload();
    } catch (e) { setStatus('Copy failed: ' + errorText(e)); }
  };

  const removeElementFromSelected = async (col: number, r: ConflictFieldRow) => {
    closeMenu();
    const b = back();
    const targets = bulkTargetsFor(col);
    if (!b || targets.length === 0) return;
    if (!await askConfirm({ title: 'Remove from selected records', danger: true, confirmLabel: 'Remove',
      message: `Remove ${r.DisplayLabel || r.Field} from ${targets.length} selected record(s)?` })) return;
    try {
      reportBulk(ctx, 'removed', await b.RemoveElementFromSelected(r.Field, JSON.stringify(targets)));
      targets.forEach(t => onStructureChanged?.(t.formKey));
      await onReload();
    } catch (e) { setStatus('Remove from selected failed: ' + errorText(e)); }
  };

  return { bulkTargetsFor, copyElementToSelected, copyElementToPlugin, removeElementFromSelected };
}

export function createCopyAllActions(ctx: RecordActionContext) {
  const { matrix, closeMenu, setStatus, setErrorStr, onReload, onStructureChanged, back, askConfirm } = ctx;

  const copyAllToSelected = async (col: number) => {
    closeMenu();
    const b = back();
    const targets = otherSelected(ctx, col);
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

  return { copyAllToSelected };
}

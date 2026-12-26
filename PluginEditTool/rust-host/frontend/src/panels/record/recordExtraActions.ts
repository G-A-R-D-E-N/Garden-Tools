import type { Backend, BulkTarget, ConflictMatrix } from '../../core/backend';
import { errorText } from '../../core/errors';
import { objectBoundsPreview, recalculateObjectBounds } from './objectBounds';

export interface RecordExtraContext {
  matrix: ConflictMatrix;
  selected: BulkTarget[];
  closeMenu: () => void;
  setStatus: (status: string) => void;
  setErrorStr?: (message: string) => void;
  onReload: () => Promise<void>;
  back: () => Backend | undefined;
  askConfirm: (opts: { title: string; confirmLabel: string; message: string; danger?: boolean }) => Promise<boolean>;
  askPrompt: (opts: { title: string; description: string; label: string; placeholder: string; validate: (v: string) => string | null }) => Promise<string | null>;
}

type FaceGenScope = 'selected' | 'plugin';
type FaceGenTarget = { plugin: string; keys: string[] };

function faceGenTargets({ matrix, selected }: RecordExtraContext, col: number, scope: FaceGenScope): FaceGenTarget[] {
  const plugin = matrix.Plugins[col];
  if (scope === 'plugin') return [{ plugin, keys: [] }];
  const picked = [{ plugin, formKey: matrix.FormKey }, ...selected];
  const byPlugin = new Map<string, Set<string>>();
  for (const t of picked) byPlugin.set(t.plugin, (byPlugin.get(t.plugin) ?? new Set()).add(t.formKey));
  return [...byPlugin].map(([p, keys]) => ({ plugin: p, keys: [...keys] }));
}

function faceGenReport({ setStatus, setErrorStr }: RecordExtraContext, verb: string, raws: string[], callFailures: string[]) {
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
}

function faceGenActions(ctx: RecordExtraContext) {
  const { closeMenu, setStatus, back } = ctx;

  const faceGenRun = async (verb: string, col: number, scope: FaceGenScope, call: (t: FaceGenTarget) => Promise<string>) => {
    const raws: string[] = [];
    const callFailures: string[] = [];
    for (const t of faceGenTargets(ctx, col, scope)) {
      try { raws.push(await call(t)); } catch (e) { callFailures.push(`${t.plugin}: ${errorText(e)}`); }
    }
    faceGenReport(ctx, verb, raws, callFailures);
  };

  const exportFaceGen = async (col: number, scope: FaceGenScope) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try {
      await faceGenRun('exported', col, scope, t => b.ExportFaceGen(t.plugin, t.keys.length ? JSON.stringify(t.keys) : '', ''));
    } catch (e) { setStatus('FaceGen export failed: ' + errorText(e)); }
  };

  const faceGenStatus = async (col: number, scope: FaceGenScope) => {
    closeMenu();
    const b = back();
    if (!b) return;
    try {
      await faceGenRun('checked', col, scope, t => b.FaceGenStatus(t.plugin, t.keys.length ? JSON.stringify(t.keys) : ''));
    } catch (e) { setStatus('FaceGen check failed: ' + errorText(e)); }
  };

  return { exportFaceGen, faceGenStatus };
}

function textActions({ matrix, closeMenu, setStatus, back, askPrompt }: RecordExtraContext) {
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

  return { exportText, importText };
}

function pluginActions({ matrix, closeMenu, setStatus, onReload, back, askConfirm, askPrompt }: RecordExtraContext) {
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

  const inspect = async (label: string, run: (b: Backend) => Promise<string>) => {
    closeMenu();
    const b = back();
    if (!b) return;
    setStatus(`${label}...`);
    try { setStatus(await run(b)); }
    catch (e) { setStatus(`${label} failed: ` + errorText(e)); }
  };
  const scanHazards = (col: number) => inspect('Runtime hazard scan', b => b.RuntimeHazards(matrix.Plugins[col]));
  const explainRecord = async (col: number) => {
    closeMenu();
    const depth = await askPrompt({
      title: 'Explain this record',
      description: 'Follows the record\u2019s links, scripts and assets. 1 lists only what the record itself names.',
      label: 'Reference levels (1 to 4)', placeholder: '1',
      validate: v => /^[1-4]$/.test(v.trim()) ? null : 'Enter a number from 1 to 4.',
    });
    if (!depth) return;
    await inspect('Explain record', b => b.ExplainRecord(matrix.Plugins[col], matrix.FormKey, Number(depth.trim())));
  };
  const questStatus = (col: number) => inspect('Quest status',
    b => b.QuestStatus(matrix.Plugins[col], matrix.Type === 'QUST' ? matrix.FormKey : null));

  return {
    findUnreachable, updateOnam, lootReport, recalculateBounds, checkCircularLeveled,
    scanHazards, explainRecord, questStatus,
  };
}

export function createRecordExtraActions(ctx: RecordExtraContext) {
  return { ...faceGenActions(ctx), ...textActions(ctx), ...pluginActions(ctx) };
}

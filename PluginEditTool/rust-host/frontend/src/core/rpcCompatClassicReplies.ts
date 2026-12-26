import { explainReport, hazardReport, questStatusReport, type ExplainReply, type HazardsReply, type QuestStatusReply } from './rpcCompatInspect';

/** Rust reply objects -> the sentence or JSON the classic caller reads. */
type EslReply = { plugin: string; eligible: boolean; nativeRecords: number; outOfRange: number; capacity: number };
type UnreachableReply = { records: { form_key: string; signature: string }[] };
type CyclesReply = { cycles: string[][] };
type MaterialSaveReply = { outputPath: string; applied: string[] };
type FlagReply = { plugin: string; light?: boolean; master?: boolean; localized?: boolean };
type RecordReply = { plugin: string; formKey?: string; deleted?: string };

function flagSentence(flag: string, on: boolean | undefined, plugin: string): string {
  return `${on ? 'Set' : 'Cleared'} the ${flag} flag on '${plugin}'. SavePlugin to persist it.`;
}

/** The extension alone makes the game treat the file this way, whatever the header bit says. */
function nameForced(flag: string, on: boolean | undefined, plugin: string, forced: RegExp, loadsAs: string): string {
  const sentence = flagSentence(flag, on, plugin);
  const extension = forced.exec(plugin)?.[0].toLowerCase();
  if (on || !extension) return sentence;
  return `${sentence} The file name ends in ${extension}, so the game still loads it as ${loadsAs}.`;
}

type CompactReply = { plugin: string; compactStatus: string; remapped: number; dirty?: boolean };

function compactSentence({ plugin, compactStatus, remapped, dirty }: CompactReply): string {
  if (compactStatus === 'compacted') {
    return `Compacted '${plugin}' to ESL (${remapped} FormID(s) renumbered). SavePlugin to persist it.`;
  }
  if (compactStatus === 'alreadyCompatible') {
    return `'${plugin}' is already ESL-compatible.${dirty ? ' SavePlugin to persist unsaved changes.' : ''}`;
  }
  return `'${plugin}' was not compacted: ${compactStatus}.`;
}

function recordSentence(done: string, plugin: string): string {
  return `${done} '${plugin}'. SavePlugin to persist it.`;
}

function eslVerdict({ plugin, eligible, nativeRecords, outOfRange, capacity }: EslReply): string {
  if (eligible) return `'${plugin}' is already ESL-compatible: all ${nativeRecords} native record(s) use object IDs that fit.`;
  return `'${plugin}' is not ESL-compatible: ${nativeRecords} native record(s), ${outOfRange} outside the light `
    + `object ID range, capacity ${capacity}.`;
}

function unreachableReport({ records }: UnreachableReply, limit: unknown): string {
  const bySignature: Record<string, number> = {};
  for (const { signature } of records) bySignature[signature] = (bySignature[signature] ?? 0) + 1;
  const shown = typeof limit === 'number' && limit > 0 ? records.slice(0, limit) : records;
  return JSON.stringify({
    Total: records.length,
    BySignature: bySignature,
    Records: shown.map(r => ({ FormKey: r.form_key, Signature: r.signature })),
  });
}

function cycleReport({ cycles }: CyclesReply): string {
  if (cycles.length === 0) return 'No circular leveled lists in the load order.';
  return `${cycles.length} circular leveled list(s) in the load order:\n${cycles.map(c => c.join(' -> ')).join('\n')}`;
}

export function adaptClassicReply(call: string, value: unknown, args?: unknown[]): string | undefined {
  switch (call) {
    case 'masters.SetLight': {
      const { light, plugin } = value as FlagReply;
      return nameForced('ESL', light, plugin, /\.esl$/i, 'a light plugin');
    }
    case 'masters.SetMaster': {
      const { master, plugin } = value as FlagReply;
      return nameForced('ESM', master, plugin, /\.es[ml]$/i, 'a master');
    }
    case 'backend.DeleteRecord': {
      const { deleted, plugin } = value as RecordReply;
      return recordSentence(`Deleted ${deleted} from`, plugin);
    }
    case 'backend.RenumberFormId': {
      const { formKey, plugin } = value as RecordReply;
      return recordSentence(`Renumbered to ${formKey} in`, plugin);
    }
    case 'backend.CopyAsNewRecord': {
      const { formKey, plugin } = value as RecordReply;
      return recordSentence(`Copied as new record ${formKey} into`, plugin);
    }
    case 'backend.OpenPlugin':
      return JSON.stringify({ ...(value as object), plugin: (value as { name: string }).name });
    case 'backend.CompactToEsl':
      return compactSentence(value as CompactReply);
    case 'backend.SetLocalizedFlag': {
      const { localized, plugin } = value as FlagReply;
      return flagSentence('Localized', localized, plugin);
    }
    case 'masters.Reorder':
      return `Reordered masters in '${(value as FlagReply).plugin}'. SavePlugin to persist.`;
    case 'diagnostics.CheckEslEligibility':
      return eslVerdict(value as EslReply);
    case 'diagnostics.FindUnreachable':
      return unreachableReport(value as UnreachableReply, args?.[1]);
    case 'backend.RuntimeHazards':
      return hazardReport(value as HazardsReply);
    case 'backend.ExplainRecord':
      return explainReport(value as ExplainReply);
    case 'backend.QuestStatus':
      return questStatusReport(value as QuestStatusReply);
    case 'diagnostics.CheckCircularLeveledLists':
      return cycleReport(value as CyclesReply);
    case 'material.SetFields': {
      const { applied, outputPath } = value as MaterialSaveReply;
      return `Set ${applied.length} field(s) in ${outputPath}`;
    }
    default:
      return undefined;
  }
}

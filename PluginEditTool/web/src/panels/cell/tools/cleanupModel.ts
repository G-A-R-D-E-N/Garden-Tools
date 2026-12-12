import type { CellCleanupResult, PrevisImpactResult } from '../../../core/backend';

const SHOWN = 3;

function names(cells: string[]): string {
  const shown = cells.slice(0, SHOWN).join(', ');
  return cells.length > SHOWN ? `${shown} and ${cells.length - SHOWN} more` : shown;
}

export function previsWarning(impact: PrevisImpactResult | null): string | null {
  if (!impact || impact.cells.length === 0) return null;
  const loses = impact.cells.filter(c => c.certainty === 'loses').map(c => c.cell);
  const may = impact.cells.filter(c => c.certainty === 'may').map(c => c.cell);
  const parts: string[] = [];
  if (loses.length > 0) parts.push(`loses previs in ${names(loses)}`);
  if (may.length > 0) parts.push(`may lose previs in ${names(may)}`);
  return `Previs: this plugin ${parts.join('; ')}.${impact.truncated ? ' (list cut short)' : ''}`;
}

export function cleanupTotal(report: CellCleanupResult | null): number {
  return report ? report.counts.duplicates + report.counts.identicalOverrides : 0;
}

export function cleanupSummary(report: CellCleanupResult): string {
  const { duplicates, identicalOverrides, deletedReferences } = report.counts;
  const found = `${duplicates} duplicate reference${duplicates === 1 ? '' : 's'}, ${identicalOverrides} override${identicalOverrides === 1 ? '' : 's'} identical to the master`;
  return deletedReferences > 0 ? `${found}; ${deletedReferences} deleted-looking reference${deletedReferences === 1 ? '' : 's'} (report only).` : `${found}.`;
}

export interface ExcessPlan {
  cell: string;
  entries: { formKey: string; reason: string }[];
  counts: { total: number; excess: number };
  removed?: number;
}

export function parseExcessPlan(text: string): ExcessPlan {
  const parsed = JSON.parse(text) as Partial<ExcessPlan>;
  const entries = (parsed.entries ?? []).filter(e => e.reason === 'excess');
  return { cell: parsed.cell ?? '', entries, counts: { total: parsed.counts?.total ?? entries.length, excess: entries.length }, removed: parsed.removed };
}

export function excessSummary(plan: ExcessPlan, keep: number): string {
  const n = plan.counts.excess;
  if (n === 0) return `No references past the first ${keep}.`;
  return `${n} reference${n === 1 ? '' : 's'} past the first ${keep} would be removed.`;
}

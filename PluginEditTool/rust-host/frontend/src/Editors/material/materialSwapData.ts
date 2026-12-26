import type { HelpTopic } from '../help/helpTopic';

export interface SwapEntry { original: string; replacement: string | null; folder: string | null; colorRemappingIndex: number | null }
export interface MaterialSwap { treeFolder: string | null; substitutions: SwapEntry[] }
export interface SwapRow { original: string; replacement: string; folder: string; remap: string; replacementSet: boolean; folderSet: boolean }
export interface SwapDraft { treeFolder: string; rows: SwapRow[] }

export const MAX_SUBSTITUTIONS = 4096;

const text = (value: unknown): string | null => (typeof value === 'string' ? value : null);

export function parseMaterialSwap(raw: unknown): MaterialSwap {
  const parsed = (typeof raw === 'string' ? JSON.parse(raw) : raw) as { treeFolder?: unknown; substitutions?: unknown } | null;
  if (!parsed || typeof parsed !== 'object') throw new Error('The material swap could not be read.');
  const list = Array.isArray(parsed.substitutions) ? parsed.substitutions : [];
  return {
    treeFolder: text(parsed.treeFolder),
    substitutions: list.map(item => {
      const entry = (item ?? {}) as Record<string, unknown>;
      const remap = entry.colorRemappingIndex;
      return {
        original: text(entry.original) ?? '',
        replacement: text(entry.replacement),
        folder: text(entry.folder),
        colorRemappingIndex: typeof remap === 'number' ? remap : null,
      };
    }),
  };
}

export const emptyRow = (): SwapRow => ({ original: '', replacement: '', folder: '', remap: '', replacementSet: false, folderSet: false });

export function draftOf(swap: MaterialSwap): SwapDraft {
  return {
    treeFolder: swap.treeFolder ?? '',
    rows: swap.substitutions.map(entry => ({
      original: entry.original,
      replacement: entry.replacement ?? '',
      folder: entry.folder ?? '',
      remap: entry.colorRemappingIndex === null ? '' : String(entry.colorRemappingIndex),
      replacementSet: entry.replacement !== null,
      folderSet: entry.folder !== null,
    })),
  };
}

const folded = (path: string) => path.trim().replace(/\//g, '\\').toLowerCase();

// Invariant: a blank text that was present when read stays present, so an untouched empty SNAM or FNAM is written back as it was.
const kept = (value: string, wasSet: boolean): string | null => (value !== '' || wasSet ? value : null);

export function rowProblems(draft: SwapDraft): string[] {
  const problems: string[] = [];
  const seen = new Map<string, number>();
  if (draft.rows.length > MAX_SUBSTITUTIONS) problems.push(`A material swap holds at most ${MAX_SUBSTITUTIONS} substitutions.`);
  draft.rows.forEach((row, index) => {
    const label = `Substitution ${index + 1}`;
    const original = row.original.trim();
    if (original === '') {
      problems.push(`${label} needs an original material.`);
    } else {
      const earlier = seen.get(folded(original));
      if (earlier !== undefined) problems.push(`${label} swaps the same material as substitution ${earlier + 1}.`);
      else seen.set(folded(original), index);
    }
    if (row.remap.trim() !== '' && !Number.isFinite(Number(row.remap))) {
      problems.push(`${label} has a colour remap index that is not a number.`);
    }
  });
  return problems;
}

export function swapOf(draft: SwapDraft): MaterialSwap {
  return {
    treeFolder: draft.treeFolder.trim() === '' ? null : draft.treeFolder.trim(),
    substitutions: draft.rows.map(row => ({
      original: row.original.trim(),
      replacement: kept(row.replacement.trim(), row.replacementSet),
      folder: kept(row.folder.trim(), row.folderSet),
      colorRemappingIndex: row.remap.trim() === '' ? null : Number(row.remap),
    })),
  };
}

export const sameDraft = (a: SwapDraft, b: SwapDraft) => JSON.stringify(swapOf(a)) === JSON.stringify(swapOf(b));

export const MATERIAL_HELP_TOPICS: readonly HelpTopic[] = [
  {
    id: 'material-swap',
    title: 'Material swaps',
    body: 'A material swap replaces materials on a model without making a copy of the model. Each substitution names a material the model uses (the original) and the material to show in its place. Objects use a swap through their model\'s material swap field, and a placed reference can use one of its own.',
    related: ['material-remap'],
  },
  {
    id: 'material-remap',
    title: 'Colour remap index',
    body: 'A colour remap index picks a row of the colour gradient that a material with grayscale-to-palette colour uses. Leave it blank to keep the colour the material file sets. Paths are relative to the Materials folder, for example Props\\Box.BGSM.',
    related: ['material-swap'],
  },
];

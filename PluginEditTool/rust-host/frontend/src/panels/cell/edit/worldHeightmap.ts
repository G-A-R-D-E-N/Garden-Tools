import type { WorldHeightmapOptions } from '../../../core/backend';

export type HeightmapFields = {
  minX: string;
  minY: string;
  maxX: string;
  maxY: string;
  offset: string;
  scale: string;
};

export const EMPTY_HEIGHTMAP_FIELDS: HeightmapFields = { minX: '', minY: '', maxX: '', maxY: '', offset: '', scale: '' };

export const HEIGHTMAP_FILTER = 'Heightmap image|*.png;*.raw;*.r16|PNG heightmap|*.png|Raw 16-bit heightmap|*.raw;*.r16';

export type HeightmapRange = { minX: number; minY: number; maxX: number; maxY: number };

export type HeightmapExportReport = {
  path: string;
  format: string;
  width: number;
  height: number;
  range: HeightmapRange;
  offset: number;
  scale: number;
  cellsWithLand: number;
  cellsWithoutLand: number;
  malformedCells: number;
  clippedSamples: number;
  lowest: number;
  highest: number;
};

export type HeightmapImportCell = { gridX: number; gridY: number; formKey: string; largestChange: number };

export type HeightmapImportReport = {
  plugin: string;
  path: string;
  usedSettingsFile: boolean;
  range: HeightmapRange;
  offset: number;
  scale: number;
  changedCells: number;
  unchangedCells: number;
  cellsWithoutLand: number;
  malformedCells: number;
  largestChange: number;
  cells: HeightmapImportCell[];
  applied: boolean;
  editedCells?: number;
  skipped?: (HeightmapImportCell & { error: string })[];
};

type Parsed = { options: WorldHeightmapOptions; error: null } | { options: null; error: string };

const whole = (text: string, label: string): number | string | undefined => {
  const trimmed = text.trim();
  if (trimmed === '') return undefined;
  const value = Number(trimmed);
  return Number.isInteger(value) ? value : `${label} must be a whole cell number.`;
};

const decimal = (text: string, label: string): number | string | undefined => {
  const trimmed = text.trim();
  if (trimmed === '') return undefined;
  const value = Number(trimmed);
  return Number.isFinite(value) ? value : `${label} must be a number.`;
};

export function heightmapOptions(fields: HeightmapFields, purpose: 'export' | 'import'): Parsed {
  const options: WorldHeightmapOptions = {};
  const corners = [['minX', 'Min X'], ['minY', 'Min Y'], ['maxX', 'Max X'], ['maxY', 'Max Y']] as const;
  for (const [key, label] of corners) {
    if (purpose === 'import' && (key === 'maxX' || key === 'maxY')) continue;
    const value = whole(fields[key], label);
    if (typeof value === 'string') return { options: null, error: value };
    if (value !== undefined) options[key] = value;
  }
  if (purpose === 'export') {
    const given = corners.filter(([key]) => options[key] !== undefined).length;
    if (given !== 0 && given !== 4) {
      return { options: null, error: 'Fill in all four cell corners, or leave them all empty to use the worldspace bounds.' };
    }
    const { minX, minY, maxX, maxY } = options;
    if (minX !== undefined && minY !== undefined && maxX !== undefined && maxY !== undefined &&
      (minX > maxX || minY > maxY)) {
      return { options: null, error: 'Min X and Min Y must not be larger than Max X and Max Y.' };
    }
  }
  return scaledOptions(fields, options);
}

function scaledOptions(fields: HeightmapFields, options: WorldHeightmapOptions): Parsed {
  const offset = decimal(fields.offset, 'Offset');
  if (typeof offset === 'string') return { options: null, error: offset };
  if (offset !== undefined) options.offset = offset;
  const scale = decimal(fields.scale, 'Step');
  if (typeof scale === 'string') return { options: null, error: scale };
  if (scale !== undefined) {
    if (scale <= 0) return { options: null, error: 'Step must be greater than 0.' };
    options.scale = scale;
  }
  return { options, error: null };
}

const cellCount = (range: HeightmapRange) => (range.maxX - range.minX + 1) * (range.maxY - range.minY + 1);
const plural = (count: number, word: string) => `${count} ${word}${count === 1 ? '' : 's'}`;
const units = (value: number) => Math.round(value * 10) / 10;
const were = (count: number) => (count === 1 ? 'was' : 'were');

export function exportSummary(report: HeightmapExportReport): string {
  const parts = [
    `Wrote a ${report.width} by ${report.height} heightmap of ${plural(cellCount(report.range), 'cell')} ` +
      `(${report.range.minX}, ${report.range.minY} to ${report.range.maxX}, ${report.range.maxY}) to ${report.path}.`,
    `Height = ${units(report.offset)} + value × ${units(report.scale)}, from ${units(report.lowest)} to ${units(report.highest)}.`,
  ];
  if (report.cellsWithoutLand > 0) parts.push(`${plural(report.cellsWithoutLand, 'cell')} with no land ${were(report.cellsWithoutLand)} filled flat.`);
  if (report.malformedCells > 0) parts.push(`${plural(report.malformedCells, 'cell')} had unreadable land and ${were(report.malformedCells)} filled flat.`);
  if (report.clippedSamples > 0) parts.push(`${plural(report.clippedSamples, 'sample')} fell outside the range and ${were(report.clippedSamples)} clipped.`);
  return parts.join(' ');
}

export function importPreviewMessage(report: HeightmapImportReport): string {
  const lines = [
    `${plural(report.changedCells, 'cell')} would change in ${report.plugin}, by up to ${units(report.largestChange)} units.`,
  ];
  const listed = report.cells.slice(0, 8).map(c => `${c.gridX}, ${c.gridY}`).join('; ');
  if (listed) lines.push(`Cells: ${listed}${report.changedCells > 8 ? ' and more' : ''}.`);
  if (report.cellsWithoutLand > 0) lines.push(`${plural(report.cellsWithoutLand, 'cell')} in the image ${report.cellsWithoutLand === 1 ? 'has' : 'have'} no land and ${report.cellsWithoutLand === 1 ? 'is' : 'are'} left alone.`);
  if (!report.usedSettingsFile) lines.push(`Reading the image with height = ${units(report.offset)} + value × ${units(report.scale)}.`);
  return lines.join('\n');
}

export function importResultMessage(report: HeightmapImportReport): string {
  const skipped = report.skipped ?? [];
  const failed = skipped.slice(0, 5).map(c => `${c.gridX}, ${c.gridY} (${c.error})`).join('; ');
  if (!report.applied) {
    if (report.changedCells === 0) return 'The heightmap matches the terrain, so nothing changed.';
    return `No cell could be written${failed ? `: ${failed}` : ''}.`;
  }
  const tail = skipped.length > 0 ? ` ${plural(skipped.length, 'cell')} could not be written: ${failed}.` : '';
  return `Set the terrain of ${plural(report.editedCells ?? 0, 'cell')} in ${report.plugin} from the heightmap.${tail}`;
}

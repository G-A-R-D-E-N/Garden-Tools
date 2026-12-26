import type { CrashAnalysis, CrashFinding, CrashFormId } from '../../core/backend';

export const STATUS_TEXT: Record<CrashFormId['status'], string> = {
  resolved: 'in the load order',
  slotNotInLog: 'plugin slot not in the log',
  pluginNotLoaded: 'plugin not loaded now',
  recordMissing: 'record missing now',
};

export function formIdText(raw: CrashFormId['raw']): string {
  return raw.toString(16).toUpperCase().padStart(8, '0');
}

function findingLines(title: string, list: CrashFinding[]): string[] {
  if (list.length === 0) return [`${title}: none`];
  return [`${title}:`, ...list.map(item => `  [${item.severity}] ${item.title}: ${item.subject}`)];
}

function headerLines(result: CrashAnalysis): string[] {
  const lines: string[] = [];
  lines.push(`Crash log: ${result.logger || 'unknown logger'} ${result.loggerVersion}`.trim() + (result.gameVersion ? ` (game ${result.gameVersion})` : ''));
  lines.push(`Exception: ${result.exception || 'none found'}${result.accessDetail ? ` (${result.accessDetail})` : ''}`);
  lines.push(`At: ${result.crashAddress || '?'} in ${result.crashModule || 'unknown module'}${result.crashOffset ? `+${result.crashOffset}` : ''}`);
  const system = result.system;
  if (system && (system.os || system.cpu || system.gpus.length > 0 || system.memory)) {
    lines.push(`System: ${[system.os, system.cpu, ...system.gpus, system.memory ? `memory ${system.memory}` : ''].filter(Boolean).join(' | ')}`);
  }
  for (const warning of result.warnings) lines.push(`Note: ${warning}`);
  return lines;
}

function dumpLines(result: CrashAnalysis): string[] {
  const lines: string[] = [];
  lines.push('Call stack:');
  if (result.callStack.length === 0) lines.push('  none');
  for (const frame of result.callStack) lines.push(`  [${frame.index}] ${frame.text}`);
  lines.push('Records:');
  if (result.formIds.length === 0) lines.push('  none');
  for (const id of result.formIds) {
    const key = id.formKey || formIdText(id.raw);
    lines.push(`  ${key} ${id.signature} ${id.editorId} - ${STATUS_TEXT[id.status]}`.replace(/ +/g, ' '));
  }
  lines.push('Meshes and textures:');
  if (result.assets.length === 0) lines.push('  none');
  for (const asset of result.assets) lines.push(`  ${asset.path} (${asset.status})`);
  return lines;
}

function loadOrderLines(result: CrashAnalysis): string[] {
  const lines: string[] = [];
  lines.push(`F4SE plugins (${result.f4sePlugins.length}): ${result.f4sePlugins.map(dll => `${dll.name} ${dll.version}`.trim()).join(', ') || 'none'}`);
  lines.push(`Plugins in the log (${result.logPlugins.length}): ${result.logPlugins.map(plugin => `[${plugin.slot}] ${plugin.name}`).join(', ') || 'none'}`);
  const diff = result.pluginDiff;
  if (diff.missingNow.length > 0) lines.push(`In the log, not loaded now: ${diff.missingNow.join(', ')}`);
  if (diff.addedSince.length > 0) lines.push(`Loaded now, not in the log: ${diff.addedSince.join(', ')}`);
  if (diff.reordered.length > 0) lines.push(`Moved: ${diff.reordered.join(', ')}`);
  return lines;
}

export function reportText(result: CrashAnalysis): string {
  if (result.reduced) return [...headerLines(result), '', ...findingLines('Suspects', result.findings)].join('\n');
  return [
    ...headerLines(result),
    '',
    ...findingLines('Known crash signatures (likely causes, not proof)', result.signatures ?? []),
    ...findingLines('Suspects', result.findings),
    '',
    ...dumpLines(result),
    ...loadOrderLines(result),
  ].join('\n');
}

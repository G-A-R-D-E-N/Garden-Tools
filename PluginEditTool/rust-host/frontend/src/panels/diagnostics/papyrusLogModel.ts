import type { PapyrusLogForm, PapyrusLogFormStatus, PapyrusLogScriptStatus, ScriptShadow } from '../../core/backend';

export function formatFormId(raw: number): string {
  return (raw >>> 0).toString(16).toUpperCase().padStart(8, '0');
}

export function formatBytes(bytes: number): string {
  if (bytes < 1024) return `${bytes} B`;
  if (bytes < 1024 * 1024) return `${(bytes / 1024).toFixed(1)} KiB`;
  return `${(bytes / (1024 * 1024)).toFixed(1)} MiB`;
}

export function formatUnix(seconds: number): string {
  if (!seconds) return 'unknown';
  return new Date(seconds * 1000).toISOString().slice(0, 16).replace('T', ' ') + ' UTC';
}

export const FORM_STATUS_TEXT: Record<PapyrusLogFormStatus, string> = {
  resolved: 'Resolved',
  created: 'Created in game (no plugin record)',
  outsideLoadOrder: 'Outside the loaded load order',
  recordMissing: 'Record not found',
};

export const SCRIPT_STATUS_TEXT: Record<PapyrusLogScriptStatus, string> = {
  loose: 'Loose .pex',
  archive: 'In a BA2',
  missing: 'No .pex found',
  invalid: 'Not a script name',
  unchecked: 'Not checked (no Data folder)',
};

export function describeForm(form: PapyrusLogForm): string {
  if (form.status !== 'resolved') return FORM_STATUS_TEXT[form.status];
  const name = form.editorId ? `${form.editorId} ` : '';
  const kind = form.signature ? ` ${form.signature}` : '';
  const state = form.deleted ? ' (deleted)' : '';
  return `${name}${form.formKey}${kind}${state}`;
}

export function shadowVerdict(shadow: ScriptShadow): string {
  if (shadow.identical === true) return 'Same bytes as the archive copy';
  if (shadow.identical === false) return 'Differs from the archive copy';
  return 'Not compared';
}

export function filterGroups<T extends { message: string; scripts: string[]; title: string }>(groups: T[], filter: string): T[] {
  const needle = filter.trim().toLowerCase();
  if (!needle) return groups;
  return groups.filter(group => group.message.toLowerCase().includes(needle)
    || group.title.toLowerCase().includes(needle)
    || group.scripts.some(script => script.toLowerCase().includes(needle)));
}

import type { Backend } from '../../../core/backend';
import { errorText } from '../../../core/errors';

export type PatchBackend = Pick<Backend, 'GetActivePlugins' | 'CreatePlugin'> & Partial<Pick<Backend, 'GetEditablePlugins' | 'OpenPlugin'>>;
export type EditSessionBackend = Partial<Pick<Backend, 'OpenPlugin'>>;

export const NEW_PATCH_NAME = 'ConflictPatch';

type LoadedPlugin = { Name: string; Editable: boolean; Master: boolean };

const sameName = (a: string, b: string): boolean => a.toLowerCase() === b.toLowerCase();

const GAME_PLUGINS = new Set([
  'fallout4.esm', 'dlcrobot.esm', 'dlccoast.esm', 'dlcworkshop01.esm', 'dlcworkshop02.esm',
  'dlcworkshop03.esm', 'dlcnukaworld.esm', 'dlcultrahighresolution.esm',
]);

const isGamePlugin = (name: string): boolean => {
  const lower = name.toLowerCase();
  return GAME_PLUGINS.has(lower)
    || (lower.startsWith('cc') && (lower.endsWith('.esm') || lower.endsWith('.esl') || lower.endsWith('.esp')));
};

function parseJsonList(raw: unknown): unknown[] | null {
  let parsed: unknown = raw;
  if (typeof raw === 'string') {
    try {
      parsed = JSON.parse(raw);
    } catch {
      return null;
    }
  }
  if (Array.isArray(parsed)) return parsed;
  if (parsed && typeof parsed === 'object') {
    const plugins = (parsed as { plugins?: unknown }).plugins;
    if (Array.isArray(plugins)) return plugins;
  }
  return null;
}

function nameOfEntry(entry: unknown): string | null {
  if (typeof entry === 'string') return entry.trim() || null;
  if (!entry || typeof entry !== 'object') return null;
  const row = entry as { Name?: unknown; name?: unknown; plugin?: unknown; Key?: unknown };
  for (const candidate of [row.Name, row.name, row.plugin, row.Key]) {
    if (typeof candidate === 'string' && candidate.trim() !== '') return candidate.trim();
  }
  return null;
}

function editableOfEntry(entry: unknown, name: string, editableNames: Set<string> | null): boolean {
  if (entry && typeof entry === 'object') {
    const row = entry as { Editable?: unknown; Writable?: unknown };
    if (typeof row.Editable === 'boolean') return row.Editable;
    if (typeof row.Writable === 'boolean') return row.Writable;
  }
  if (editableNames) return editableNames.has(name.toLowerCase());
  return !isGamePlugin(name);
}

const masterOfEntry = (entry: unknown): boolean =>
  !!entry && typeof entry === 'object' && (entry as { Kind?: unknown }).Kind === 'master';

async function editableNamesOf(backend: PatchBackend): Promise<Set<string> | null> {
  if (typeof backend.GetEditablePlugins !== 'function') return null;
  try {
    const list = parseJsonList(await backend.GetEditablePlugins());
    if (!list) return null;
    const names = list
      .map(nameOfEntry)
      .filter((name): name is string => name !== null)
      .map(name => name.toLowerCase());
    return new Set(names);
  } catch {
    return null;
  }
}

async function loadOrder(backend: PatchBackend): Promise<LoadedPlugin[]> {
  const entries = parseJsonList(await backend.GetActivePlugins());
  if (!entries) throw new Error('The load order response is not a list.');
  const editableNames = entries.some(entry => typeof entry === 'string') ? await editableNamesOf(backend) : null;
  return entries.flatMap(entry => {
    const name = nameOfEntry(entry);
    return name ? [{ Name: name, Editable: editableOfEntry(entry, name, editableNames), Master: masterOfEntry(entry) }] : [];
  });
}

export async function preferredPatchTarget(backend: PatchBackend | undefined, formKey: string): Promise<string | null> {
  if (!backend) return null;
  try {
    const owner = formKey.slice(formKey.indexOf(':') + 1);
    const writable = (p: LoadedPlugin) => p.Editable && !p.Master && /\.esp$/i.test(p.Name);
    return (await loadOrder(backend)).find(p => writable(p) && sameName(p.Name, owner))?.Name ?? null;
  } catch {
    return null;
  }
}

export async function preparePatchPlugin(backend: PatchBackend | undefined, name: string): Promise<string | null> {
  if (!backend) return 'Backend not available.';
  let plugins: LoadedPlugin[];
  try {
    plugins = await loadOrder(backend);
  } catch (e) {
    return 'Could not read the load order: ' + errorText(e);
  }
  const loaded = plugins.find(p => sameName(p.Name, name));
  if (loaded) return loaded.Editable ? null : `${loaded.Name} is a game plugin and cannot be written to.`;
  if (typeof backend.CreatePlugin !== 'function') {
    return `Could not create ${name}: this host does not support creating plugins yet.`;
  }
  try {
    const reply: unknown = await backend.CreatePlugin(name);
    return typeof reply === 'string' && reply.includes('(warning:') ? `Could not use ${name}: ${reply}` : null;
  } catch (e) {
    const message = errorText(e);
    if (/UnknownMethod|unknown method|not migrated/i.test(message)) {
      return `Could not create ${name}: this host does not support creating plugins yet (the CreatePlugin RPC is missing). Create it in the load order and reload.`;
    }
    return `Could not create ${name}: ${message}`;
  }
}

export async function isPatchLoaded(backend: PatchBackend | undefined, name: string): Promise<boolean | null> {
  if (!backend) return null;
  try {
    return (await loadOrder(backend)).some(p => sameName(p.Name, name));
  } catch {
    return null;
  }
}

export interface EditSession {
  sessionId: number | null;
  error: string | null;
}

export function callCellMethod<T = string>(
  cell: object, method: string, args: unknown[], sessionId?: number | null,
): Promise<T> {
  const call = (cell as unknown as Record<string, unknown>)[method] as (...values: unknown[]) => Promise<T>;
  if (typeof call !== 'function') return Promise.reject(new Error(`${method} is not available in this host yet.`));
  return call.apply(cell, sessionId === null || sessionId === undefined ? args : [...args, sessionId]);
}

function replyField(raw: unknown, key: string): unknown {
  let parsed: unknown = raw;
  if (typeof raw === 'string') {
    try {
      parsed = JSON.parse(raw);
    } catch {
      return undefined;
    }
  }
  return parsed && typeof parsed === 'object' ? (parsed as Record<string, unknown>)[key] : undefined;
}

const FAILURE_TEXT = /error|fail|invalid|could not|choose/i;

// A JSON reply carries paths and plugin names, so only its error fields count; the text test is for plain replies.
export function replyFailed(reply: string): boolean {
  let parsed: unknown;
  try {
    parsed = JSON.parse(reply);
  } catch {
    return FAILURE_TEXT.test(reply);
  }
  if (!parsed || typeof parsed !== 'object') return FAILURE_TEXT.test(reply);
  const { error, ok, status } = parsed as { error?: unknown; ok?: unknown; status?: unknown };
  return !!error || ok === false || status === 'error';
}

export function envRefreshWarning(reply: string): string | null {
  try {
    const warning = (JSON.parse(reply) as { envRefreshWarning?: unknown } | null)?.envRefreshWarning;
    return typeof warning === 'string' && warning ? warning : null;
  } catch {
    return null;
  }
}

export async function ensureEditSession(
  backend: EditSessionBackend | null | undefined,
  plugin: string,
  cache?: Map<string, number>,
): Promise<EditSession> {
  const name = plugin.trim();
  if (!name) return { sessionId: null, error: 'A patch plugin name is required to open an edit session.' };
  const key = name.toLowerCase();
  const cached = cache?.get(key);
  if (cached !== undefined) return { sessionId: cached, error: null };
  if (!backend || typeof backend.OpenPlugin !== 'function') return { sessionId: null, error: null };
  try {
    const reply = await backend.OpenPlugin(name);
    const error = replyField(reply, 'error');
    if (typeof error === 'string' && error.trim() !== '') return { sessionId: null, error };
    const sessionId = replyField(reply, 'sessionId');
    if (typeof sessionId === 'number' && Number.isSafeInteger(sessionId)) {
      cache?.set(key, sessionId);
      return { sessionId, error: null };
    }
    return { sessionId: null, error: null };
  } catch (e) {
    return { sessionId: null, error: `Could not open edit session for ${name}: ${errorText(e)}` };
  }
}

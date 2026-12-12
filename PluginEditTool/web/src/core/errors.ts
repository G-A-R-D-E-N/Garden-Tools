export function errorMessage(error: unknown): string | undefined {
  if (typeof error !== 'object' || error === null || !('message' in error)) return undefined;
  const { message } = error as { message: unknown };
  return message ? String(message) : undefined;
}

export const errorText = (error: unknown): string => errorMessage(error) ?? String(error);

const BRIDGE_PREFIX = /^[\w$-]+\.[\w$-]+: (?:[A-Za-z_]\w*: )?/;

export const stripBridgePrefix = (text: string): string => text.replace(BRIDGE_PREFIX, '');

export const bridgeErrorText = (error: unknown): string => stripBridgePrefix(errorText(error));

export function saveReplyText(reply: string): string {
  try {
    const r = JSON.parse(reply) as { ok?: boolean; plugin?: string; path?: string; pending?: boolean };
    if (r?.ok && r.pending === false) return `Nothing to save in ${r.plugin}.`;
    if (r?.ok) return r.path ? `Saved ${r.plugin} to ${r.path}.` : `Saved ${r.plugin}.`;
  } catch { /* plain-text reply */ }
  return reply;
}

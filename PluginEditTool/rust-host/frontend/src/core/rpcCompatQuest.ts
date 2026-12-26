import { list, num, str, type Row } from './rpcCompatPick';

type QuestMethod = 'GetQuestStages' | 'GetQuestObjectives' | 'GetQuestAliases';

const logEntry = (log: Row) => ({
  flags: num(log, 'flags') ?? 0,
  logText: str(log, 'text') ?? '',
  note: str(log, 'note') ?? '',
  logTextId: num(log, 'stringId'),
  conditionsUnreadable: true,
  native: str(log, 'native'),
});

const stage = (s: Row) => ({
  index: num(s, 'index') ?? 0,
  flags: num(s, 'flags') ?? 0,
  logEntries: list(s.logs).map(l => logEntry(l as Row)),
});

const target = (t: Row) => ({
  alias: num(t, 'alias') ?? 0,
  flags: num(t, 'flags') ?? 0,
  keyword: str(t, 'keyword') ?? null,
});

const objective = (o: Row) => ({
  index: num(o, 'index') ?? 0,
  flags: num(o, 'flags') ?? 0,
  displayText: str(o, 'text') ?? '',
  stringId: num(o, 'stringId'),
  targets: list(o.targets).map(t => target(t as Row)),
});

const alias = (a: Row) => ({ ...a, kind: (str(a, 'kind') ?? '').toLowerCase() });

const fragment = (f: Row) => ({
  stage: num(f, 'stage') ?? 0,
  function: str(f, 'function') ?? '',
  fragmentScript: str(f, 'script') ?? '',
});

export function adaptQuestFragments(raw: unknown): string | undefined {
  const rows = (raw as { fragments?: unknown } | null)?.fragments;
  return Array.isArray(rows) ? JSON.stringify(rows.map(f => fragment(f as Row))) : undefined;
}

export function adaptQuestStructureFallback(method: QuestMethod, raw: unknown): string | null {
  if (!raw || typeof raw !== 'object') return null;
  const parsed = raw as { stages?: unknown; objectives?: unknown; aliases?: unknown };
  if (method === 'GetQuestStages' && Array.isArray(parsed.stages)) {
    return JSON.stringify({ stages: parsed.stages.map(s => stage(s as Row)) });
  }
  if (method === 'GetQuestObjectives' && Array.isArray(parsed.objectives)) {
    return JSON.stringify({ objectives: parsed.objectives.map(o => objective(o as Row)) });
  }
  if (method === 'GetQuestAliases' && Array.isArray(parsed.aliases)) {
    return JSON.stringify({ aliases: parsed.aliases.map(a => alias(a as Row)) });
  }
  return null;
}

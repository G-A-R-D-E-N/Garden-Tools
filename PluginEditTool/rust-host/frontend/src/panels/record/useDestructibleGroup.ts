import { useEffect, useState } from 'react';

type MemberRow = { signature: string; size: number; hex: string };
export type StageValues = Record<string, string>;
type StageRow = { members: MemberRow[]; values?: StageValues };
export type ResistanceRow = { damageType: string; value: number };
export type GroupView = {
  status: string;
  error: string | null;
  header: { health: number; stageCount: number; flags: number } | null;
  resistances: ResistanceRow[] | null;
  stages: StageRow[] | null;
};
type Reply = {
  path?: string; plugin?: string; dirty?: boolean; saved?: string; reloaded?: boolean;
  formId?: string | null; error?: string | null; group?: GroupView | null;
};

export type DestructibleHost = {
  OpenGroupEditor(path: string): Promise<string>;
  ReadGroup(formId: string): Promise<string>;
  InsertGroupHeader(formId: string): Promise<string>;
  RemoveGroupHeader(formId: string): Promise<string>;
  InsertGroupStage(formId: string, index: number): Promise<string>;
  RemoveGroupStage(formId: string, index: number): Promise<string>;
  InsertGroupStageMember(formId: string, stageIndex: number, member: string): Promise<string>;
  RemoveGroupStageMember(formId: string, stageIndex: number, member: string): Promise<string>;
  SetGroupHeader(formId: string, health: number, flags: number): Promise<string>;
  SetGroupStageValue(formId: string, stageIndex: number, field: string, value: string): Promise<string>;
  SetGroupResistanceValue(formId: string, index: number, value: string): Promise<string>;
  SetGroupResistanceDamageType(formId: string, index: number, damageType: string): Promise<string>;
  CreateGroupRecord(signature: string, editorId: string): Promise<string>;
  SaveGroup(): Promise<string>;
};

export const STAGE_FIELDS = [
  { key: 'healthPercent', label: 'Health %' },
  { key: 'index', label: 'Index' },
  { key: 'modelDamageStage', label: 'Model stage' },
  { key: 'flags', label: 'Flags' },
  { key: 'selfDamage', label: 'Self dmg/s' },
  { key: 'debrisCount', label: 'Debris' },
] as const;

export const EMPTY_VALUES: StageValues = Object.fromEntries(STAGE_FIELDS.map(field => [field.key, '']));

function host(): DestructibleHost | null {
  const bridge = (globalThis as { chrome?: { webview?: { hostObjects?: Record<string, DestructibleHost> } } }).chrome;
  return bridge?.webview?.hostObjects?.destructible ?? null;
}

function parse(reply: string): Reply {
  try { return JSON.parse(reply) as Reply; } catch { return { error: reply }; }
}

function useGroupDraft() {
  const [health, setHealth] = useState('');
  const [flags, setFlags] = useState('');
  const [stageValues, setStageValues] = useState<Record<number, StageValues>>({});
  const [resistanceValues, setResistanceValues] = useState<string[]>([]);
  const [resistanceLinks, setResistanceLinks] = useState<string[]>([]);

  const reset = (next: GroupView | null) => {
    const nextPresent = next?.status === 'Present';
    const header = nextPresent && next.header ? next.header : null;
    setHealth(header ? String(header.health) : '');
    setFlags(header ? String(header.flags) : '');
    const values: Record<number, StageValues> = {};
    (nextPresent ? next.stages ?? [] : []).forEach((stage, index) => {
      values[index] = { ...EMPTY_VALUES, ...(stage.values ?? {}) };
    });
    setStageValues(values);
    setResistanceValues((nextPresent ? next.resistances ?? [] : []).map(entry => String(entry.value)));
    setResistanceLinks((nextPresent ? next.resistances ?? [] : []).map(entry => entry.damageType));
  };

  return {
    health, setHealth, flags, setFlags, stageValues, setStageValues,
    resistanceValues, setResistanceValues, resistanceLinks, setResistanceLinks, reset,
  };
}

export type GroupDraft = ReturnType<typeof useGroupDraft>;

function useEmbeddedGroup(
  from: { embedded: boolean; pluginName?: string; initialFormId?: string },
  apply: (reply: Reply) => void,
  setBusy: (busy: boolean) => void,
) {
  const { embedded, pluginName, initialFormId } = from;
  useEffect(() => {
    if (!embedded || !pluginName || !initialFormId) return;
    let cancelled = false;
    void (async () => {
      apply({ group: null, plugin: '', dirty: false });
      const bridge = host();
      if (!bridge) {
        if (!cancelled) apply({ error: 'The editor host is not available.' });
        return;
      }
      setBusy(true);
      try {
        const openedReply = parse(await bridge.OpenGroupEditor(pluginName));
        if (cancelled) return;
        apply(openedReply);
        if (openedReply.error) return;
        const readReply = parse(await bridge.ReadGroup(initialFormId));
        if (!cancelled) apply(readReply);
      } catch (err) {
        if (!cancelled) apply({ error: err instanceof Error ? err.message : String(err) });
      } finally {
        if (!cancelled) setBusy(false);
      }
    })();
    return () => { cancelled = true; };
  }, [embedded, pluginName, initialFormId]);
}

export function useDestructibleGroup(embedded: boolean, pluginName?: string, initialFormId?: string) {
  const [group, setGroup] = useState<GroupView | null>(null);
  const [dirty, setDirty] = useState(false);
  const [opened, setOpened] = useState('');
  const [error, setError] = useState('');
  const [busy, setBusy] = useState(false);
  const draft = useGroupDraft();

  const apply = (reply: Reply) => {
    if (reply.group !== undefined) {
      draft.reset(reply.group);
      setGroup(reply.group);
    }
    if (reply.dirty !== undefined) setDirty(reply.dirty);
    if (reply.plugin !== undefined) setOpened(reply.plugin);
    setError(reply.error ?? '');
  };

  const send = async (action: (bridge: DestructibleHost) => Promise<string>): Promise<Reply> => {
    const bridge = host();
    if (!bridge) {
      const refusal = { error: 'The editor host is not available.' };
      apply(refusal);
      return refusal;
    }
    setBusy(true);
    try {
      const reply = parse(await action(bridge));
      apply(reply);
      return reply;
    } catch (err) {
      const refusal = { error: err instanceof Error ? err.message : String(err) };
      apply(refusal);
      return refusal;
    } finally { setBusy(false); }
  };

  useEmbeddedGroup({ embedded, pluginName, initialFormId }, apply, setBusy);

  const create = async (signature: string, editorId: string, onCreated: (formId: string) => void) => {
    const bridge = host();
    if (!bridge) { setError('The editor host is not available.'); return; }
    setBusy(true);
    try {
      const reply = parse(await bridge.CreateGroupRecord(signature.trim(), editorId.trim()));
      apply(reply);
      if (reply.formId) onCreated(reply.formId);
    } catch (err) { setError(err instanceof Error ? err.message : String(err)); }
    finally { setBusy(false); }
  };

  return { group, dirty, opened, error, busy, draft, send, create };
}

export type Send = ReturnType<typeof useDestructibleGroup>['send'];

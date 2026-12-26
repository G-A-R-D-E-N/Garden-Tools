import { EMPTY_VALUES, STAGE_FIELDS, type GroupDraft, type GroupView, type ResistanceRow, type Send, type StageValues } from './useDestructibleGroup';

export interface ActionContext {
  send: Send;
  activePath: string;
  activeFormId: string;
  group: GroupView | null;
  draft: GroupDraft;
  member: string;
  onChanged?: () => void;
}

async function applyStageValues(send: Send, formId: string, index: number, edited: StageValues, original: StageValues) {
  for (const field of STAGE_FIELDS) {
    const value = (edited[field.key] ?? '').trim();
    if (value === '' || value === (original[field.key] ?? '')) continue;
    if ((await send(bridge => bridge.SetGroupStageValue(formId, index, field.key, value))).error) return;
  }
}

async function applyResistanceRow(
  send: Send, formId: string, index: number, original: ResistanceRow | undefined, edit: { link: string; value: string },
) {
  const { link, value } = edit;
  if (original && link !== '' && link !== original.damageType) {
    if ((await send(bridge => bridge.SetGroupResistanceDamageType(formId, index, link))).error) return;
  }
  if (value === '' || (original && value === String(original.value))) return;
  await send(bridge => bridge.SetGroupResistanceValue(formId, index, value));
}

export function destructibleActions({ send, activePath, activeFormId, group, draft, member, onChanged }: ActionContext) {
  const { health, flags, stageValues, resistanceValues, resistanceLinks } = draft;
  const stages = group?.status === 'Present' ? group.stages ?? [] : null;

  const open = () => send(bridge => bridge.OpenGroupEditor(activePath));
  const load = () => send(bridge => bridge.ReadGroup(activeFormId));
  const insertHeader = () => send(bridge => bridge.InsertGroupHeader(activeFormId));
  const removeHeader = () => send(bridge => bridge.RemoveGroupHeader(activeFormId));
  const insertStage = () => send(bridge => bridge.InsertGroupStage(activeFormId, group?.stages?.length ?? 0));
  const removeStage = (index: number) => send(bridge => bridge.RemoveGroupStage(activeFormId, index));
  const insertMember = (index: number) => send(bridge => bridge.InsertGroupStageMember(activeFormId, index, member));
  const removeMember = (index: number, signatureName: string) =>
    send(bridge => bridge.RemoveGroupStageMember(activeFormId, index, signatureName));
  const save = async () => {
    const reply = await send(bridge => bridge.SaveGroup());
    if (!reply.error) onChanged?.();
    return reply;
  };

  const applyHeader = () => send(bridge => bridge.SetGroupHeader(activeFormId, Number(health), Number(flags)));

  const applyStage = (index: number) => applyStageValues(
    send, activeFormId, index, stageValues[index] ?? EMPTY_VALUES, stages?.[index]?.values ?? {});

  const applyResistance = (index: number) => applyResistanceRow(send, activeFormId, index, group?.resistances?.[index], {
    link: (resistanceLinks[index] ?? '').trim(),
    value: (resistanceValues[index] ?? '').trim(),
  });

  return {
    open, load, insertHeader, removeHeader, insertStage, removeStage, insertMember, removeMember,
    save, applyHeader, applyStage, applyResistance,
  };
}

export type DestructibleActions = ReturnType<typeof destructibleActions>;

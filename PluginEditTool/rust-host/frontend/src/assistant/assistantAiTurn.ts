import type { Dispatch, MutableRefObject, SetStateAction } from 'react';
import type { TFunction } from 'i18next';
import type { AssistantStatus } from '../core/backend';
import { askAssistant, buildAskRequest, fetchAssistantStatus } from './provider';
import type { Hit } from './search';
import type { Message } from './assistantMessages';

type AskReply = Awaited<ReturnType<typeof askAssistant>>;
type AddMessage = (message: Omit<Message, 'id'>) => void;

export interface AiTurnContext {
  add: AddMessage;
  generationRef: MutableRefObject<number>;
  busyRef: MutableRefObject<boolean>;
  setStatus: Dispatch<SetStateAction<AssistantStatus | null>>;
  setBusy: Dispatch<SetStateAction<boolean>>;
  t: TFunction;
}

function addAiReply(add: AddMessage, reply: AskReply, current: AssistantStatus, t: TFunction): void {
  if (reply.answer) {
    add({ role: 'bot', text: reply.answer, note: t('assistant.aiNote', { provider: reply.provider ?? current.provider }) });
  } else if (reply.configured === false) {
    add({ role: 'bot', text: '', note: reply.hint || t('assistant.noProviderHint') });
  } else {
    add({ role: 'bot', text: '', note: t('assistant.aiFailed', { error: reply.error ?? '' }) });
  }
}

export async function runAiTurn(
  ctx: AiTurnContext, generation: number, question: string, hits: Hit[], recordContext: string | null,
): Promise<void> {
  const { add, generationRef, busyRef, setStatus, setBusy, t } = ctx;
  busyRef.current = true;
  setBusy(true);
  try {
    const current = await fetchAssistantStatus().catch(() => null);
    if (generation !== generationRef.current) return;
    setStatus(current);
    if (!current) {
      add({ role: 'bot', text: '', note: t('assistant.statusUnknown') });
      return;
    }
    if (!current.configured) {
      add({ role: 'bot', text: '', note: current.hint || t('assistant.noProviderHint') });
      return;
    }
    const reply = await askAssistant(buildAskRequest(question, hits, recordContext));
    if (generation !== generationRef.current || !reply) return;
    addAiReply(add, reply, current, t);
  } finally {
    if (generation === generationRef.current) {
      busyRef.current = false;
      setBusy(false);
    }
  }
}

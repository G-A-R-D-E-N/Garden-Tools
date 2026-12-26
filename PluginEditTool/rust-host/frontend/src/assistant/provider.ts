import { getAssistant, type AssistantAskRequest, type AssistantReply, type AssistantStatus } from '../core/backend';
import type { Hit } from './search';

const PROVIDER_PASSAGES = 4;

export async function fetchAssistantStatus(): Promise<AssistantStatus | null> {
  const host = getAssistant();
  if (!host?.GetStatus) return null;
  try { return JSON.parse(await host.GetStatus()) as AssistantStatus; } catch { return null; }
}

export function buildAskRequest(question: string, hits: Hit[], context: string | null): AssistantAskRequest {
  const request: AssistantAskRequest = {
    question,
    passages: hits.slice(0, PROVIDER_PASSAGES).map(h => ({ title: h.passage.title, text: h.passage.text })),
  };
  if (context) request.context = context;
  return request;
}

export async function askAssistant(request: AssistantAskRequest): Promise<AssistantReply> {
  const host = getAssistant();
  if (!host?.Ask) return { configured: false };
  try {
    return JSON.parse(await host.Ask(JSON.stringify(request))) as AssistantReply;
  } catch (e) {
    return { configured: true, error: e instanceof Error ? e.message : String(e) };
  }
}

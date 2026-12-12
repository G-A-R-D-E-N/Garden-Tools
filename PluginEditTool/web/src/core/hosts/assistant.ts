export interface AssistantAskRequest {
  question: string;
  context?: string;
  passages: { title: string; text: string }[];
}

export interface AssistantStatus {
  configured: boolean;
  provider: string;
  model: string;
  hint: string;
}

export interface AssistantReply {
  configured: boolean;
  provider?: string;
  model?: string;
  answer?: string;
  error?: string;
  hint?: string;
}

export interface AssistantHost {
  GetStatus(): Promise<string>;
  Ask(requestJson: string): Promise<string>;
}

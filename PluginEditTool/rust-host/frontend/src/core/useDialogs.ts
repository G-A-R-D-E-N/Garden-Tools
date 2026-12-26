import { createContext, useContext } from 'react';
import type { TargetRequest, TargetResult } from './PluginTargetDialog';
import type { CompareRequest } from './PluginCompareDialog';
import type { MergeRequest } from './PluginMergeDialog';
import type { MergeOrderRequest } from './MergeOrderDialog';
import type { CheckErrorsRequest } from './checkErrors';

export interface ConfirmRequest {
  title: string;
  message: string;
  confirmLabel?: string;
  cancelLabel?: string;

  danger?: boolean;
}

export interface PromptRequest {
  title: string;
  label: string;
  defaultValue?: string;
  placeholder?: string;
  description?: string;
  confirmLabel?: string;
  suffixes?: string[];

  validate?: (value: string) => string | null;
}

export const withSuffix = (value: string, suffix: string, suffixes: readonly string[]) => {
  const trimmed = value.trim();
  return suffixes.some(s => trimmed.toLowerCase().endsWith(s.toLowerCase())) ? trimmed : trimmed + suffix;
};

export interface DialogApi {
  confirm: (req: ConfirmRequest) => Promise<boolean>;
  prompt: (req: PromptRequest) => Promise<string | null>;
  pickPlugin: (req: TargetRequest) => Promise<TargetResult | null>;
  compare: (req: CompareRequest) => Promise<void>;
  mergePlugins: (req: MergeRequest) => Promise<string | null>;
  pickMergeOrder: (req: MergeOrderRequest) => Promise<string[] | null>;
  checkErrors: (req: CheckErrorsRequest) => Promise<void>;
}

export const DialogContext = createContext<DialogApi | null>(null);

export function useDialogs(): DialogApi {
  const api = useContext(DialogContext);
  if (!api) throw new Error('useDialogs must be used inside <DialogProvider>');
  return api;
}

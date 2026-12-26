export interface TargetRequest {
  title: string;
  description?: string;
  confirmLabel?: string;
  defaultTarget?: string;
  defaultNewName?: string;
  extraField?: { label: string; defaultValue: string; placeholder?: string };
}

export interface TargetResult { target: string; extra: string }

export type PatcherFormat = 'robco' | 'spid' | 'bos';
export type PatcherSeverity = 'error' | 'warning' | 'info';

export interface PatcherDiagnostic {
  Line: number;
  Start: number;
  End: number;
  Severity: PatcherSeverity;
  Code: string;
  Message: string;
}

export interface PatcherValidation {
  Format: PatcherFormat;
  EnvironmentLoaded: boolean;
  Lines: number;
  Errors: number;
  Warnings: number;
  Infos: number;
  Diagnostics: PatcherDiagnostic[];
}

export interface PatcherPreviewTarget {
  Role: string;
  FormKey: string;
  Plugin: string;
  EditorID: string;
  Name: string;
  Type: string;
}

export interface PatcherPreviewEntry {
  Line: number;
  Summary: string;
  TotalTargets: number;
  Truncated: boolean;
  Notes: string[];
  Targets: PatcherPreviewTarget[];
}

export interface PatcherPreview {
  Format: PatcherFormat;
  TotalEntries: number;
  Truncated: boolean;
  Entries: PatcherPreviewEntry[];
}

export interface PatcherAddEntryResult {
  Text: string;
  Line: string;
  LineNumber: number;
}

export interface PatcherIniFile {
  Path: string;
  Text: string;
  Format: PatcherFormat | '';
}

export interface PatcherIniHost {
  BrowseForOpen(): Promise<string>;
  BrowseForSave(suggestedPath: string): Promise<string>;
  Read(path: string): Promise<string>;
  Write(path: string, text: string): Promise<string>;
}

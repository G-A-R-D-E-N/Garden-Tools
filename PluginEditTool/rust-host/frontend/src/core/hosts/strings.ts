export interface StringTableInfo { kind: string; path: string; count: number; source: string; pending?: boolean; }
export interface SkippedStringArchive { path: string; reason: string; }
export interface StringTablesResult { tables: StringTableInfo[]; skippedArchives: SkippedStringArchive[]; }
export interface StringRow { id: number; text: string; }
export interface StringsPage { total: number; offset: number; limit: number; rows: StringRow[]; pending?: boolean; }
export interface StringLookupRow { kind: string; id: number; text: string; pending?: boolean; }
export interface RecordStringEdit { recordPlugin: string; localId: number; subrecord: string; index: number; text: string; }

export interface TranslationRowData {
  key: string; formKey: string; record: string; subrecord: string; index: number; editorId: string;
  state: string; source: string; target: string; status: string; stringId?: number;
  suggestion?: string; suggestionCount?: number;
}
export interface TranslationPage {
  plugin: string; localized: boolean; sourceLanguage: string; targetLanguage: string;
  total: number; offset: number; limit: number;
  counts: { all: number; translated: number; untranslated: number };
  rows: TranslationRowData[]; pending?: boolean; hasDictionary?: boolean; export?: { format: string; text: string };
}
export interface TranslationApplyRow { key: string; source: string; target: string; status: string; }
export interface TranslationApplyResult {
  plugin: string; mode: 'tables' | 'inline'; dryRun: boolean; applied: number; filled: number;
  counts: Record<string, number>; tables?: unknown; results: TranslationApplyRow[]; pending?: boolean;
}
export interface TranslationDictionaryResult {
  name: string; sourceLanguage: string; targetLanguage: string; pairsAdded: number; total: number;
}

export interface StringsHost {
  ListStringTables(plugin: string, language: string): Promise<string>;
  GetStrings(plugin: string, language: string, table: string, filter: string,
             offset: number, limit: number): Promise<string>;
  LookupString(plugin: string, language: string, id: number): Promise<string>;
  SetString(plugin: string, language: string, table: string, id: number, text: string): Promise<string>;
  LocalizePlugin(plugin: string, language: string): Promise<string>;
  ApplyStringEdits(plugin: string, language: string, edits: RecordStringEdit[]): Promise<string>;
  AddString(plugin: string, language: string, table: string, text: string): Promise<string>;
  RemoveString(plugin: string, language: string, table: string, id: number): Promise<string>;
  ImportStrings(plugin: string, language: string, table: string, json: string, mode: string): Promise<string>;
  ExportStrings(plugin: string, language: string, table: string): Promise<string>;
  SaveStringTables(plugin: string, language: string, force?: boolean, recover?: boolean): Promise<string>;
  DiscardStringEdits(plugin: string, language: string, force?: boolean): Promise<string>;
  TranslationCollect(plugin: string, sourceLanguage: string, targetLanguage: string, filter: string,
                     state: string, offset: number, limit: number, dictionary: string,
                     format: string): Promise<string>;
  TranslationApply(plugin: string, rows: string, sourceLanguage: string, targetLanguage: string,
                   fillUntranslated: boolean, dryRun: boolean): Promise<string>;
  TranslationDictionaryBuild(plugin: string, sourceLanguage: string, targetLanguage: string,
                             targetPlugin: string, offset: number, limit: number): Promise<string>;
}

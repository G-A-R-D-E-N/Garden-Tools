import type { EntryOp, FactionList, NpcList } from './records';

export type EslVerdict = 'already_light' | 'eligible' | 'needs_compaction' | 'cannot';

export interface LoadOrderHealthRow {
  Name: string;
  LoadOrder: number;
  Kind: 'ESM' | 'ESP' | 'ESL';
  Light: boolean;
  Writable: boolean;
  WriteNote: string;
  EslVerdict: EslVerdict;
  EslReason: string;
  NativeRecords: number;
  OutOfRange: number;
  Capacity: number;
  Itm: number | null;
  Udr: number | null;
  DeletedNavmeshes: number | null;
  DeletedRecords: number | null;
  Pending: boolean;
  Error: string;
}

export interface LoadOrderHealthScan {
  Plugins: LoadOrderHealthRow[];
  Totals: Record<string, number>;
}

export interface BatchRow {
  Plugin: string;
  Status: 'flagged' | 'skipped' | 'refused' | 'failed' | 'preview' | 'applied';
  Message: string;
  Itm?: number;
  Udr?: number;
  DeletedNavmeshes?: number;
  Pending?: boolean;
}

export interface BatchResult {
  Applied?: boolean;
  Results: BatchRow[];
}

export interface Backend {
  GetConflicts(): Promise<string>;
  GetConflictMatrix(formKey: string): Promise<string>;
  GetRecordTree(plugin: string, id: string): Promise<string>;
  GetReferencedBy(formKey: string): Promise<string>;
  GetUseInfo?(formKey: string): Promise<string>;
  FindText?(text: string, searchId: number, limit?: number): Promise<string>;
  CancelFindText?(searchId: number): Promise<string>;
  GetProblems(formKey: string): Promise<string>;
  SearchRecords(query: string, typeFilter: string, regexOrFormId?: boolean | string, editorId?: string,
                editorIdPattern?: string, displayName?: string, fieldValue?: string, conflictCategories?: string,
                limit?: number, language?: string, regex?: boolean, conflictRoles?: string, plugins?: string,
                deleted?: boolean, itm?: boolean, offset?: number, recordFlags?: string,
                baseSignatures?: string): Promise<string>;
  GetEditablePlugins(): Promise<string>;
  PatcherIniValidate(format: string, text: string | null, path: string | null): Promise<string>;
  PatcherIniPreview(format: string, text: string | null, path: string | null): Promise<string>;
  PatcherIniAddEntry(format: string, text: string, fields: [string, string][]): Promise<string>;


  OpenPlugin(plugin: string): Promise<string>;
  SetLocalizedFlag(plugin: string, localized: boolean): Promise<string>;
  CreatePlugin(name: string): Promise<string>;
  MarkModified(plugin: string): Promise<string>;
  ClosePlugin(plugin: string, discard?: boolean): Promise<string>;
  CreateRecord(plugin: string, type: string, payload: Record<string, unknown>): Promise<string>;
  CreateInteriorCell?(plugin: string, editorId: string): Promise<string>;
  DuplicateInteriorCell?(plugin: string, cell: string, editorId: string): Promise<string>;
  CreateWorldspace?(plugin: string, editorId: string): Promise<string>;
  DeleteCell?(plugin: string, cell: string): Promise<string>;
  SetField(plugin: string, record: string, field: string, value: string): Promise<string>;
  SetQuestAliases(plugin: string, record: string, aliasesJson: string): Promise<string>;
  SetQuestStages(plugin: string, record: string, stagesJson: string): Promise<string>;
  GetQuestStages(plugin: string, formKey: string, context?: object): Promise<string | object>;
  GetQuestObjectives(plugin: string, formKey: string, context?: object): Promise<string | object>;
  GetQuestAliases(plugin: string, formKey: string): Promise<string | object>;
  SetQuestObjectives(plugin: string, record: string, objectivesJson: string): Promise<string>;
  SetQuestFragment(plugin: string, record: string, stage: number, logEntryIndex: number, scriptName: string,
                   outputDirectory: string, importsDirectory: string, actionsJson: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  GetQuestFragments(plugin: string, formKey: string): Promise<string | object>;
  SetInfoFragmentCode(plugin: string, info: string, index: number, scriptName: string, outputDirectory: string,
                      importsDirectory: string, code: string, kmyQuest: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  SetSceneFragmentCode(plugin: string, scene: string, phase: number, end: number, scriptName: string,
                       outputDirectory: string, importsDirectory: string, code: string, kmyQuest: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  SetPackageFragmentCode(plugin: string, pack: string, event: number, scriptName: string, outputDirectory: string,
                         importsDirectory: string, code: string, kmyQuest: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  GetPackageFragments(plugin: string, formKey: string): Promise<string | object>;
  SetTerminalFragmentCode(plugin: string, terminal: string, item: number, scriptName: string, outputDirectory: string,
                          importsDirectory: string, code: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  SetPerkFragmentCode(plugin: string, perk: string, entryId: number, scriptName: string, outputDirectory: string,
                      importsDirectory: string, code: string):
    Promise<string | { script: string; function: string; source: string; pex: string }>;
  GetPerkEffects(plugin: string, formKey: string): Promise<string | object>;
  GetQuestScript(scriptName: string, importsDirectory?: string): Promise<string | object>;
  GetDialogue(plugin: string, questFormKey: string): Promise<string | object>;
  GetVoicePath(plugin: string, infoFormKey: string, voiceType: string, language?: string, extension?: string): Promise<string | object>;
  GetPackageProcedure(plugin: string, formKey: string): Promise<string | object>;
  AddPackageProcedure(plugin: string, formKey: string, parentIndex: number, procedure: string): Promise<string>;
  RemovePackageProcedure(plugin: string, formKey: string, nodeIndex: number): Promise<string>;
  CreateDialogueBranch(plugin: string, questFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  CreateDialogueTopic(plugin: string, questFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  SetDialogueBranchStart(plugin: string, branchFormKey: string, topicFormKey: string): Promise<string>;
  CreateInfo(plugin: string, topicFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  SetInfo(plugin: string, infoFormKey: string, spec: Record<string, unknown>): Promise<string>;
  RemoveInfo(plugin: string, infoFormKey: string): Promise<string>;
  ExportDialogue(plugin: string, questFormKey: string): Promise<string | object>;
  ImportDialogue(plugin: string, text: string, apply: boolean): Promise<string | object>;
  GetVoiceReport(plugin: string, questFormKey: string): Promise<string | object>;
  GenerateLip(plugin: string, infoFormKey: string, response: number, seconds: number): Promise<string | object>;
  GetScene(plugin: string, sceneFormKey: string): Promise<string | object>;
  CreateScene(plugin: string, questFormKey: string, spec?: Record<string, unknown>): Promise<string | { formKey: string }>;
  SetScene(plugin: string, sceneFormKey: string, spec: Record<string, unknown>): Promise<string>;
  AddScenePhase(plugin: string, sceneFormKey: string, index: number, spec?: Record<string, unknown>): Promise<string>;
  SetScenePhase(plugin: string, sceneFormKey: string, phaseIndex: number, spec: Record<string, unknown>): Promise<string>;
  MoveScenePhase(plugin: string, sceneFormKey: string, fromIndex: number, toIndex: number): Promise<string>;
  RemoveScenePhase(plugin: string, sceneFormKey: string, phaseIndex: number): Promise<string>;
  AddSceneActor(plugin: string, sceneFormKey: string, index: number): Promise<string>;
  SetSceneActor(plugin: string, sceneFormKey: string, actorIndex: number, spec: Record<string, unknown>): Promise<string>;
  RemoveSceneActor(plugin: string, sceneFormKey: string, actorIndex: number): Promise<string>;
  AddSceneAction(plugin: string, sceneFormKey: string, index: number, type: number): Promise<string>;
  SetSceneAction(plugin: string, sceneFormKey: string, actionIndex: number, spec: Record<string, unknown>): Promise<string>;
  MoveSceneAction(plugin: string, sceneFormKey: string, fromIndex: number, toIndex: number): Promise<string>;
  RemoveSceneAction(plugin: string, sceneFormKey: string, actionIndex: number): Promise<string>;
  AddListItem(plugin: string, record: string, field: string, value: string): Promise<string>;
  RemoveListItem(plugin: string, record: string, field: string, value: string): Promise<string>;
  DeleteRecord(plugin: string, id: string): Promise<string>;


  CopyAsOverride(sourcePlugin: string, id: string, patchPlugin: string, overwrite: boolean, allowLosing?: boolean): Promise<string>;
  CopyAsOverrideMany(itemsJson: string, patchPlugin: string, overwrite: boolean, allowLosing?: boolean): Promise<string>;
  RevertOverrides(badPlugin: string, patchPlugin: string, signature: string,
                  containsComponent: string, apply: boolean, limit: number): Promise<string>;
  CompactToEsl(plugin: string): Promise<string>;
  PatchRulesPreview(rulesJson: string, rulesPath: string, patchPlugin: string, limit: number): Promise<string | object>;
  PatchRulesApply(patchPlugin: string, rulesJson: string, rulesPath: string): Promise<string>;
  CleanUnusedMasters(plugin: string, apply: boolean): Promise<string>;
  CheckForErrors(plugin: string, limit?: number, formKey?: string, signature?: string, language?: string): Promise<string>;
  CheckQuest(plugin: string, formKey: string, limit?: number): Promise<string>;
  FindUnreachable(plugin: string, limit: number): Promise<string>;
  LootCleaningReport(plugin: string): Promise<string>;
  RuntimeHazards(plugin: string): Promise<string>;
  ExplainRecord(plugin: string, record: string, depth: number): Promise<string>;
  QuestStatus(plugin: string, quest: string | null): Promise<string>;
  UpdateOnam(plugin: string): Promise<string>;
  CopyAsDisabledOverride(sourcePlugin: string, id: string, patchPlugin: string, overwrite: boolean): Promise<string>;
  CopyAsWrapper(sourcePlugin: string, id: string, patchPlugin: string, editorId: string | null): Promise<string>;
  ComparePluginTo(plugin: string, otherPath: string, formKey?: string): Promise<string>;
  CheckEslEligibility(plugin: string): Promise<string>;
  ScanLoadOrderHealth(): Promise<string>;
  FlagEslBatch(plugins: string[]): Promise<string>;
  CleanPluginsBatch(plugins: string[], itm: boolean, udr: boolean, apply: boolean): Promise<string>;
  CleanPlugin(plugin: string): Promise<string>;
  RenumberFormId(plugin: string, record: string, newId: string): Promise<string>;


  DescribeElement(plugin: string, record: string, path: string): Promise<string>;
  AddElement(plugin: string, record: string, path: string, template: string): Promise<string>;
  /** Adds an element and writes its link as one edit; a refused target leaves the record unchanged. */
  AddLinkedElement(plugin: string, record: string, path: string, template: string, field: string, index: number, formKey: string): Promise<string>;
  RemoveElement(plugin: string, record: string, path: string): Promise<string>;
  MoveElement(plugin: string, record: string, path: string, delta: number): Promise<string>;
  ClearElement(plugin: string, record: string, path: string): Promise<string>;
  ResetElement(plugin: string, record: string, path: string): Promise<string>;
  ChangeElementMember(plugin: string, record: string, path: string, delta: number): Promise<string>;
  CopyElementToSelected(sourcePlugin: string, sourceFormKey: string, elementPath: string, targetsJson: string): Promise<string>;
  RemoveElementFromSelected(elementPath: string, targetsJson: string): Promise<string>;
  InsertFormLinkListElement(plugin: string, record: string, path: string, index: number, formKey: string): Promise<string>;
  RemoveFormLinkListElement(plugin: string, record: string, path: string, index: number): Promise<string>;
  GetConditionsAt(plugin: string, record: string, path: string): Promise<string>;
  SetConditionsAt(plugin: string, record: string, path: string, conditionsJson: string): Promise<string>;
  SetMessageButtons(plugin: string, record: string, buttonsJson: string): Promise<string>;
  GetIdleTree(): Promise<string>;
  MoveIdle(plugin: string, record: string, parent: string, previous: string): Promise<string>;
  GetRaceSkeletons(): Promise<string>;
  GetActorBodies?(actorFolder: string): Promise<string>;
  /** Replaces every marker and clears every marker keyword. */
  SetFurnitureMarkers(plugin: string, record: string, markersJson: string): Promise<string>;
  GetMaterialSwap?(plugin: string, record: string): Promise<string | object>;
  GetFormVisual?(formKey: string, race: string, sex: string): Promise<string | object>;
  SetMaterialSwap?(plugin: string, record: string, swapJson: string): Promise<string>;
  GetTerminalEntries(plugin: string, record: string): Promise<string>;
  SetTerminalEntries(plugin: string, record: string, entriesJson: string): Promise<string>;
  RebuildLocationRefs(plugin: string): Promise<string | object>;
  GetConditionFunctions(): Promise<string>;
  GetConditionRunOnTypes(): Promise<string>;
  GetConditionFunctionParams(): Promise<string>;
  ResolveFormKeyLabels(formKeysCsv: string): Promise<string>;
  CopyAsNewRecord(sourcePlugin: string, id: string, targetPlugin: string,
                  newEditorId: string): Promise<string>;
  RemoveIdenticalToMaster(plugin: string, apply: boolean): Promise<string>;
  CreateMergedPatch(plugins: string, patchPlugin: string, apply: boolean): Promise<string>;
  CreateFullMergedPatch(plugins: string, patchPlugin: string, apply: boolean): Promise<string>;
  CreateListMergePatch(plugins: string, patchPlugin: string, apply: boolean, order?: string): Promise<string>;
  MergePlugins(sources: string, targetPlugin: string, apply: boolean): Promise<string>;
  BuildSorterPatch(patchPlugin: string, style: string, plugins: string, excluded: string, rulesPath: string, language: string, dryRun: boolean): Promise<string>;
  AddMasters(plugin: string, mastersCsv: string): Promise<string>;
  RenumberPluginFormIds(plugin: string, start: string, apply: boolean): Promise<string>;
  InjectFormsIntoMaster(plugin: string, master: string, start: string, apply: boolean): Promise<string>;
  CreateSeqFile(plugin: string, outputDir: string): Promise<string>;
  ExportFaceGen(plugin: string, formKeysJson: string, outputDir: string): Promise<string>;
  FaceGenStatus(plugin: string, formKeysJson: string): Promise<string>;
  ExportPluginText(plugin: string, outputDir: string, schemaLabels: boolean): Promise<string>;
  ExportPluginYaml(plugin: string, outputDir: string, schemaLabels: boolean): Promise<string>;
  ImportPluginText(textDir: string, outputPath: string, overwrite: boolean): Promise<string>;
  CheckCircularLeveledLists(plugin: string): Promise<string>;
  DeepCopyAsOverride(sourcePlugin: string, id: string, patchPlugin: string, apply: boolean, overwrite: boolean, maxRecords?: number, allowLosing?: boolean): Promise<string>;
  ChangeReferencingRecords(from: string, to: string, patchPlugin: string, apply: boolean): Promise<string>;
  GetLeveledList(formKey: string): Promise<string | object>;
  SetLeveledListSettings(plugin: string, formKey: string, chanceNone: number, maxCount: number, flags: number): Promise<string>;
  EditLeveledListEntry(plugin: string, formKey: string, op: EntryOp, index: number, value?: Record<string, unknown>): Promise<string>;
  GetNpc(formKey: string): Promise<string | object>;
  EditNpcEntries(plugin: string, formKey: string, list: NpcList, op: EntryOp, index: number, value?: Record<string, unknown>): Promise<string>;
  GetFaction(formKey: string): Promise<string | object>;
  EditFactionEntries(plugin: string, formKey: string, list: FactionList, op: EntryOp, index: number, value?: Record<string, unknown>): Promise<string>;
  GetWeaponDamageTypes(formKey: string): Promise<string | object>;
  GetMagicEffects(plugin: string, formKey: string): Promise<string | object>;
  AddMagicEffect(plugin: string, formKey: string, effect: string, magnitude: number,
                 area: number, duration: number): Promise<string>;
  SetMagicEffect(plugin: string, formKey: string, index: number, effect: string, magnitude: number,
                 area: number, duration: number): Promise<string>;
  RemoveMagicEffect(plugin: string, formKey: string, index: number): Promise<string>;


  GetActivePlugins(): Promise<string>;
  GetRecordTypeIndex(): Promise<string>;
  GetPluginRecordTypes(plugin: string): Promise<string>;
  GetRecordsOfType(signature: string, filter: string,
                   limit: number, offset: number): Promise<string>;
  GetRecordsGrid(plugin: string, type: string, limit: number, offset: number): Promise<string>;
  GetContainmentPath(formKey: string): Promise<string>;
  GetRecordDetails(formKey: string): Promise<string>;
  GetRecordPluginMatrix(formKey: string): Promise<string>;
  GetDependencies(formKey: string): Promise<string>;
  GetHistory(formKey: string): Promise<string>;
  GetPluginWorklist(plugin: string, filter?: string, type?: string, limit?: number, offset?: number): Promise<string>;
  GetLoadOrderSummary(): Promise<string>;


  ResolveConflict(formKey: string, winner: string, patch: string, allowLosing?: boolean): Promise<string>;
  SavePlugin(plugin: string, path: string): Promise<string>;
}

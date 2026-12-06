import type { EntryOp, FactionList, NpcList } from './records';

export interface Backend {
  GetConflicts(): Promise<string>;
  GetConflictMatrix(formKey: string): Promise<string>;
  GetRecordTree(plugin: string, id: string): Promise<string>;
  GetReferencedBy(formKey: string): Promise<string>;
  GetProblems(formKey: string): Promise<string>;
  SearchRecords(query: string, typeFilter: string, regex?: boolean): Promise<string>;
  GetEditablePlugins(): Promise<string>;


  OpenPlugin(plugin: string): Promise<string>;
  CreatePlugin(name: string): Promise<string>;
  CreateRecord(plugin: string, type: string, payload: Record<string, unknown>): Promise<string>;
  SetField(plugin: string, record: string, field: string, value: string): Promise<string>;
  SetComponents(plugin: string, record: string, componentsJson: string): Promise<string>;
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
  GetQuestScript(scriptName: string, importsDirectory?: string): Promise<string | object>;
  GetDialogue(plugin: string, questFormKey: string): Promise<string | object>;
  CreateDialogueBranch(plugin: string, questFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  CreateDialogueTopic(plugin: string, questFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  CreateDialogueTopicBulk(plugin: string, questFormKey: string, spec: Record<string, unknown>): Promise<string | object>;
  SetDialogueBranchStart(plugin: string, branchFormKey: string, topicFormKey: string): Promise<string>;
  CreateInfo(plugin: string, topicFormKey: string, spec: Record<string, unknown>): Promise<string | { formKey: string }>;
  SetInfo(plugin: string, infoFormKey: string, spec: Record<string, unknown>): Promise<string>;
  RemoveInfo(plugin: string, infoFormKey: string): Promise<string>;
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
  SetConditions(plugin: string, record: string, conditionsJson: string): Promise<string>;
  AddListItem(plugin: string, record: string, field: string, value: string): Promise<string>;
  RemoveListItem(plugin: string, record: string, field: string, value: string): Promise<string>;
  DeleteRecord(plugin: string, id: string): Promise<string>;


  CopyAsOverride(sourcePlugin: string, id: string, patchPlugin: string, overwrite: boolean, allowLosing?: boolean): Promise<string>;
  CopyAsOverrideMany(itemsJson: string, patchPlugin: string, overwrite: boolean, allowLosing?: boolean): Promise<string>;
  RevertOverrides(badPlugin: string, patchPlugin: string, signature: string,
                  containsComponent: string, apply: boolean, limit: number): Promise<string>;
  CompactToEsl(plugin: string): Promise<string>;
  CleanUnusedMasters(plugin: string, apply: boolean): Promise<string>;
  CheckForErrors(plugin: string, limit?: number): Promise<string>;
  CheckQuest(plugin: string, formKey: string, limit?: number): Promise<string>;
  FindUnreachable(plugin: string, limit: number): Promise<string>;
  LootCleaningReport(plugin: string): Promise<string>;
  UpdateOnam(plugin: string): Promise<string>;
  CopyAsDisabledOverride(sourcePlugin: string, id: string, patchPlugin: string, overwrite: boolean): Promise<string>;
  CopyAsWrapper(sourcePlugin: string, id: string, patchPlugin: string, editorId: string | null): Promise<string>;
  ComparePluginTo(plugin: string, otherPath: string, formKey?: string): Promise<string>;
  CheckEslEligibility(plugin: string): Promise<string>;
  CleanPlugin(plugin: string): Promise<string>;
  RenumberFormId(plugin: string, record: string, newId: string): Promise<string>;


  DescribeElement(plugin: string, record: string, path: string): Promise<string>;
  AddElement(plugin: string, record: string, path: string, template: string): Promise<string>;
  RemoveElement(plugin: string, record: string, path: string): Promise<string>;
  MoveElement(plugin: string, record: string, path: string, delta: number): Promise<string>;
  ClearElement(plugin: string, record: string, path: string): Promise<string>;
  CopyElementToSelected(sourcePlugin: string, sourceFormKey: string, elementPath: string, targetsJson: string): Promise<string>;
  RemoveElementFromSelected(elementPath: string, targetsJson: string): Promise<string>;
  GetConditions(plugin: string, record: string): Promise<string>;
  GetConditionsAt(plugin: string, record: string, path: string): Promise<string>;
  SetConditionsAt(plugin: string, record: string, path: string, conditionsJson: string): Promise<string>;
  GetConditionFunctions(): Promise<string>;
  GetConditionRunOnTypes(): Promise<string>;
  GetConditionFunctionParams(): Promise<string>;
  ResolveFormKeyLabels(formKeysCsv: string): Promise<string>;
  CopyAsNewRecord(sourcePlugin: string, id: string, targetPlugin: string,
                  newEditorId: string): Promise<string>;
  RemoveIdenticalToMaster(plugin: string, apply: boolean): Promise<string>;
  CreateMergedPatch(plugins: string, patchPlugin: string, apply: boolean): Promise<string>;
  AddMasters(plugin: string, mastersCsv: string): Promise<string>;
  RenumberPluginFormIds(plugin: string, start: string, apply: boolean): Promise<string>;
  InjectFormsIntoMaster(plugin: string, master: string, start: string, apply: boolean): Promise<string>;
  CreateSeqFile(plugin: string, outputDir: string): Promise<string>;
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
  SavePatch(patch: string): Promise<string>;
  SavePlugin(plugin: string, path: string): Promise<string>;
}

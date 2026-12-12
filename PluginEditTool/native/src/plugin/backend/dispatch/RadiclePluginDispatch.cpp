#include "../../common/RadiclePluginSupport.hpp"

#include <string>
#include <string_view>

namespace fo4ide::plugin {

Capabilities RadiclePluginBackend::capabilities() const noexcept {
    return {
        .available = true,
        .readPlugins = true,
        .writePlugins = true,
        .resolveReferences = true,
    };
}

Result<nlohmann::json> RadiclePluginBackend::invoke(std::string_view operation,
                                                     const nlohmann::json& arguments) {
    if (const auto error = testRecoveryGate(operation, arguments)) return std::unexpected(*error);
    if (operation == "environment.LoadMo2") return loadEnvironment(arguments);
    if (operation == "strings.ListStringTables") return listStringTables(arguments);
    if (operation == "strings.GetStrings") return getStrings(arguments);
    if (operation == "strings.LookupString") return lookupString(arguments);
    if (operation == "strings.SetString") return setString(arguments);
    if (operation == "strings.AddString") return addString(arguments);
    if (operation == "strings.RemoveString") return removeString(arguments);
    if (operation == "strings.ImportStrings") return importStrings(arguments);
    if (operation == "strings.ExportStrings") return exportStrings(arguments);
    if (operation == "strings.TranslationCollect") return translationCollect(arguments);
    if (operation == "strings.TranslationApply") return translationApply(arguments);
    if (operation == "strings.TranslationDictionaryBuild") return translationDictionaryBuild(arguments);
    if (operation == "strings.McmTranslationCollect") return mcmTranslationCollect(arguments);
    if (operation == "strings.McmTranslationApply") return mcmTranslationApply(arguments);
    if (operation == "strings.SaveStringTables") return saveStringTables(arguments);
    if (operation == "strings.DiscardStringEdits") return discardStringEdits(arguments);
    if (operation == "strings.LocalizePlugin") return localizePlugin(arguments);
    if (operation == "strings.DelocalizePlugin") return delocalizePlugin(arguments);
    if (operation == "appInterop.GetPlugins") return getPlugins();
    if (operation == "appInterop.GetChildren") return getChildren(arguments);
    if (operation == "appInterop.OpenRecord") return openRecord(arguments);
    if (operation == "appInterop.ScanConflicts") return scanConflicts();
    if (operation == "appInterop.ScanBrokenRefs") return scanBrokenRefs();
    if (operation == "backend.OpenPlugin") return openPlugin(arguments);
    if (operation == "backend.SavePlugin") return savePlugin(arguments);
    if (operation == "backend.RepairHedrCount") return repairHedrCount(arguments);
    if (operation == "backend.SetLocalizedFlag") return setLocalizedFlag(arguments);
    if (operation == "backend.StripMastersClean") return stripMastersClean(arguments);
    if (operation == "backend.ExportPluginText") return exportPluginText(arguments);
    if (operation == "backend.ImportPluginText") return importPluginText(arguments);
    if (operation == "backend.BatchPatchRecords") return batchPatchRecords(arguments);
    if (operation == "backend.PatchRulesPreview") return patchRulesPreview(arguments);
    if (operation == "backend.PatchRulesApply") return patchRulesApply(arguments);
    if (operation == "backend.RemoveVmadFragment") return removeVmadFragment(arguments);
    if (operation == "backend.DiscardPlugin") return discardPlugin(arguments);
    if (operation == "backend.MarkModified") return markPluginModified(arguments);
    if (operation == "backend.ClosePlugin") return closePlugin(arguments);
    if (operation == "backend.BackupPlugin") return backupPlugin(arguments);
    if (operation == "backend.SetField") return setFieldValue(arguments);
    if (operation == "backend.StampCellPrevis") return stampCellPrevis(arguments);
    if (operation == "backend.DisableCellPrevis") return disableCellPrevis(arguments);
    if (operation == "backend.BakeOcNif") return bakeOcNif(arguments);
    if (operation == "backend.PrecombinePlan") return precombinePlan(arguments);
    if (operation == "backend.PrevisImpact") return previsImpact(arguments);
    if (operation == "backend.CleanupPlacedReferences") return cleanupPlacedReferences(arguments);
    if (operation == "backend.GenerateCellPrevis") return generateCellPrevis(arguments);
    if (operation == "backend.BuildPrevisCdx") return buildPrevisCdx(arguments);
    if (operation == "backend.CompressPrevisPsg") return compressPrevisPsg(arguments);
    if (operation == "backend.WritePrevisContainer") return writePrevisContainer(arguments);
    if (operation == "backend.CopyAsOverride") return copyAsOverride(arguments);
    if (operation == "backend.CopyAsOverrideMany") return copyAsOverrideMany(arguments);
    if (operation == "backend.AddMasters") return addMasters(arguments);
    if (operation == "backend.CheckEslEligibility") return checkEslEligibility(arguments);
    if (operation == "backend.ScanLoadOrderHealth") return scanLoadOrderHealth();
    if (operation == "backend.FlagEslBatch") return flagEslBatch(arguments);
    if (operation == "backend.CleanPluginsBatch") return cleanPluginsBatch(arguments);
    if (operation == "backend.CollectAssetReferences") return collectAssetReferences(arguments);
    if (operation == "backend.CollectLoadOrderReportInputs") return collectLoadOrderReportInputs();
    if (operation == "backend.GetObjectBoundsTargets") return getObjectBoundsTargets(arguments);
    if (operation == "backend.SetObjectBounds") return setObjectBounds(arguments);
    if (operation == "backend.GetPluginRecordTypes") return getPluginRecordTypes(arguments);
    if (operation == "backend.GetRecordsOfType") return getRecordsOfType(arguments);
    if (operation == "backend.GetRecordsGrid") return getRecordsGrid(arguments);
    if (operation == "backend.GetRecordDetails") return getRecordDetails(arguments);
    if (operation == "backend.GetCollisionLayers") return getCollisionLayers();
    if (operation == "backend.GetRecordPluginMatrix") return getRecordPluginMatrix(arguments);
    if (operation == "backend.GetContainmentPath") return getContainmentPath(arguments);
    if (operation == "backend.GetEditablePlugins") return getEditablePlugins();
    if (operation == "backend.GetActivePlugins") return getActivePlugins();
    if (operation == "backend.GetRecordTypeIndex") return getRecordTypeIndex();
    if (operation == "backend.GetLoadOrderSummary") return getLoadOrderSummary();
    if (operation == "backend.GetConflicts") return getConflicts(arguments);
    if (operation == "backend.GetConflictMatrix") return getConflictMatrix(arguments);
    if (operation == "backend.GetReferencedBy") return getReferencedBy(arguments);
    if (operation == "backend.SearchRecords") return searchRecords(arguments);
    if (operation == "backend.GetUseInfo") return getUseInfo(arguments);
    if (operation == "backend.PatcherIniValidate") return patcherIniValidate(arguments);
    if (operation == "backend.PatcherIniPreview") return patcherIniPreview(arguments);
    if (operation == "backend.PatcherIniAddEntry") return patcherIniAddEntry(arguments);
    if (operation == "backend.FindText") return findText(arguments);
    if (operation == "backend.CancelFindText") return cancelFindText(arguments);
    if (operation == "backend.ValidatePlugin") return runPluginValidation(arguments);
    if (operation == "backend.GetDuplicateFormIds") return getDuplicateFormIds(arguments);
    if (operation == "backend.ResolveEditorId") return resolveEditorId(arguments);
    if (operation == "backend.GetScripts") return getScripts(arguments);
    if (operation == "backend.GetProblems") return getProblems(arguments);
    if (operation == "backend.GetDependencies") return getDependencies(arguments);
    if (operation == "backend.GetHistory") return getHistory(arguments);
    if (operation == "backend.GetPluginWorklist") return getPluginWorklist(arguments);
    if (operation == "masters.GetPlugins") return getEditablePlugins();
    if (operation == "masters.List") return listMasters(arguments);
    if (operation == "masters.Reorder") return reorderMasters(arguments);
    if (operation == "masters.SetLight") return setLight(arguments);
    if (operation == "masters.SetMaster") return setMasterFlag(arguments);
    if (operation == "records.SetRecordFlags") return setRecordFlags(arguments);
    if (operation == "records.GetRecordFlags") return getRecordFlags(arguments);
    if (operation == "records.SetRecordFlagBits") return setRecordFlagBits(arguments);
    if (operation == "records.SetVwdFromMeshes") return setVwdFromMeshes(arguments);
    if (operation == "backend.SetRecordFlags") return setRecordFlags(arguments);
    if (operation == "backend.ListMasters") return listMasters(arguments);
    if (operation == "destructible.Read") return destructibleRead(arguments);
    if (operation == "destructible.Edit") return destructibleEdit(arguments);
    if (operation == "destructible.Create") return destructibleCreate(arguments);
    if (operation == "plugin.FindIdenticalToPreviousOverride") return findIdenticalToPreviousOverride(arguments);
    if (operation == "plugin.RemoveIdenticalToPreviousOverride") return removeIdenticalToPreviousOverride(arguments);
    if (operation == "plugin.MergeInnr") return mergeInnr(arguments);
    if (operation == "plugin.ExportInnr") return exportInnr(arguments);
    if (operation == "plugin.ImportInnr") return importInnr(arguments);
    if (operation == "plugin.SetNextObjectId") return setNextObjectId(arguments);
    if (operation == "plugin.GetModGroups") return getModGroups(arguments);
    if (operation == "plugin.SetModGroups") return setModGroups(arguments);
    if (operation == "plugin.ImportModGroups") return importModGroups(arguments);
    if (operation == "plugin.UpdateModGroupCrcs") return updateModGroupCrcs(arguments);
    if (operation == "plugin.CreateDeltaPatch") return createDeltaPatch(arguments);
    if (operation == "plugin.BatchChangeReferencingRecords") return batchChangeReferencingRecords(arguments);
    if (operation == "masters.SavePlugin") return saveMastersPlugin(arguments);
    if (operation == "backend.GetConditions") return getConditions(arguments);
    if (operation == "backend.SetConditions") return setConditions(arguments);
    if (operation == "backend.GetConditionsAtPath") return getConditionsAtPath(arguments);
    if (operation == "backend.SetConditionsAtPath") return setConditionsAtPath(arguments);
    if (operation == "backend.GetConditionFunctions") return getConditionFunctions();
    if (operation == "backend.GetConditionRunOnTypes") return getConditionRunOnTypes();

    return std::unexpected(Error{
        "RadicleOperationNotImplemented",
        "Radicle backend operation is not implemented yet: " + std::string(operation)
    });
}

Result<nlohmann::json> RadiclePluginBackend::invokeBackend(
    std::string_view method,
    const nlohmann::json& arguments) {
    if (const auto error = testRecoveryGate(method, arguments)) return std::unexpected(*error);
    if (method == "CreateRecord") return createRecord(arguments);
    if (method == "DeleteRecord") return deleteRecord(arguments);
    if (method == "RenumberRecord") return renumberRecord(arguments);
    if (method == "SetField") return setFieldValue(arguments);
    if (method == "SetRecordName") return setRecordName(arguments);
    if (method == "InsertFormLinkListElement") return insertFormLinkListElement(arguments);
    if (method == "RemoveFormLinkListElement") return removeFormLinkListElement(arguments);
    if (method == "AddListItem") return addListItem(arguments);
    if (method == "RemoveListItem") return removeListItem(arguments);
    if (method == "SetComponents") return setComponents(arguments);
    if (method == "SetQuestAliases") return setQuestAliases(arguments);
    if (method == "SetQuestStages") return setQuestStages(arguments);
    if (method == "SetQuestObjectives") return setQuestObjectives(arguments);
    if (method == "SetQuestFragment") return setQuestFragment(arguments);
    if (method == "RemoveQuestFragment") return removeQuestFragment(arguments);
    if (method == "SetInfoFragmentCode") return setInfoFragmentCode(arguments);
    if (method == "SetSceneFragmentCode") return setSceneFragmentCode(arguments);
    if (method == "SetPackageFragmentCode") return setPackageFragmentCode(arguments);
    if (method == "SetTerminalFragmentCode") return setTerminalFragmentCode(arguments);
    if (method == "SetPerkFragmentCode") return setPerkFragmentCode(arguments);
    if (method == "GetQuestFragments") return getQuestFragments(arguments);
    if (method == "GetQuestScript") return getQuestScript(arguments);
    if (method == "EditQuestScript") return editQuestScript(arguments);
    if (method == "GetQuestObjectives") return getQuestObjectives(arguments);
    if (method == "GetQuestStages") return getQuestStages(arguments);
    if (method == "GetQuestAliases") return getQuestAliases(arguments);
    if (method == "CreateDialogueBranch") return createDialogueBranch(arguments);
    if (method == "CreateDialogueTopic") return createDialogueTopic(arguments);
    if (method == "SetDialogueBranchStart") return setDialogueBranchStart(arguments);
    if (method == "CreateInfo") return createInfo(arguments);
    if (method == "SetInfo") return setInfo(arguments);
    if (method == "RemoveInfo") return removeInfo(arguments);
    if (method == "GetDialogue") return getDialogue(arguments);
    if (method == "GetPackageProcedure") return getPackageProcedure(arguments);
    if (method == "GetPackageFragments") return getPackageFragments(arguments);
    if (method == "CreateScene") return createScene(arguments);
    if (method == "GetScene") return getScene(arguments);
    if (method == "SetScene") return setScene(arguments);
    if (method == "SetScenePhase") return setScenePhase(arguments);
    if (method == "AddScenePhase") return addScenePhase(arguments);
    if (method == "RemoveScenePhase") return removeScenePhase(arguments);
    if (method == "MoveScenePhase") return moveScenePhase(arguments);
    if (method == "SetSceneActor") return setSceneActor(arguments);
    if (method == "AddSceneActor") return addSceneActor(arguments);
    if (method == "RemoveSceneActor") return removeSceneActor(arguments);
    if (method == "SetSceneAction") return setSceneAction(arguments);
    if (method == "AddSceneAction") return addSceneAction(arguments);
    if (method == "RemoveSceneAction") return removeSceneAction(arguments);
    if (method == "MoveSceneAction") return moveSceneAction(arguments);
    if (method == "SetInfoFragment") return setInfoFragment(arguments);
    if (method == "AddInfoFragment") return addInfoFragment(arguments);
    if (method == "RemoveInfoFragment") return removeInfoFragment(arguments);
    if (method == "SetScenePhaseFragment") return setScenePhaseFragment(arguments);
    if (method == "AddScenePhaseFragment") return addScenePhaseFragment(arguments);
    if (method == "RemoveScenePhaseFragment") return removeScenePhaseFragment(arguments);
    if (method == "RemoveVmadFragment") return removeVmadFragment(arguments);
    if (method == "CreateDialogueTopicBulk") return createDialogueTopicBulk(arguments);
    if (method == "GetVoicePath") return getVoicePath(arguments);
    if (method == "ExportDialogue") return exportDialogue(arguments);
    if (method == "ImportDialogue") return importDialogue(arguments);
    if (method == "GetVoiceReport") return getVoiceReport(arguments);
    if (method == "GenerateLip") return generateLip(arguments);
    if (method == "CopyAsOverride") return copyAsOverride(arguments);
    if (method == "CopyAsOverrideMany") return copyAsOverrideMany(arguments);
    if (method == "CopyElementToSelected") return copyElementToSelected(arguments);
    if (method == "RemoveElementFromSelected") return removeElementFromSelected(arguments);
    if (method == "AddMasters") return addMasters(arguments);
    if (method == "CheckEslEligibility") return checkEslEligibility(arguments);
    if (method == "GetPluginRecordTypes") return getPluginRecordTypes(arguments);
    if (method == "GetRecordsOfType") return getRecordsOfType(arguments);
    if (method == "GetRecordsGrid") return getRecordsGrid(arguments);
    if (method == "GetRecordDetails") return getRecordDetails(arguments);
    if (method == "GetRecordPluginMatrix") return getRecordPluginMatrix(arguments);
    if (method == "GetContainmentPath") return getContainmentPath(arguments);
    if (method == "GetFormListEntries") return getFormListEntries(arguments);
    if (method == "AddFormListEntry") return addFormListEntry(arguments);
    if (method == "SetFormListEntry") return setFormListEntry(arguments);
    if (method == "RemoveFormListEntry") return removeFormListEntry(arguments);

    return invoke("backend." + std::string(method), arguments);
}

}

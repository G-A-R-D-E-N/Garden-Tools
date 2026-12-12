#pragma once

#include <expected>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include <fo4ide/core/Result.hpp>

namespace fo4::archive {
class AssetResolver;
}

namespace fo4ide::plugin {

struct Capabilities {
    bool available{false};
    bool readPlugins{false};
    bool writePlugins{false};
    bool resolveReferences{false};
};

class IPluginBackend {
public:
    virtual ~IPluginBackend() = default;

    virtual Capabilities capabilities() const noexcept = 0;
    virtual Result<nlohmann::json> invoke(std::string_view operation,
                                          const nlohmann::json& arguments) = 0;

    virtual Result<nlohmann::json> invokeBackend(std::string_view method,
                                                 const nlohmann::json& arguments) {
        return invoke("backend." + std::string(method), arguments);
    }

    virtual Result<nlohmann::json> invokeLegacyBackend(
        std::string_view method,
        const nlohmann::json& arguments) {
        return invokeBackend(method, arguments);
    }

    virtual Result<void> setTrustedNewPluginRoot(const std::filesystem::path&) {
        return {};
    }

    // Constraint: must be callable from any thread while environment.LoadMo2 runs; the load then returns the "Cancelled" error and leaves the previous environment untouched.
    virtual void requestCancelLoad() noexcept {}

    // Constraint: the caller must reset before it publishes the load as cancellable, because environment.LoadMo2 never clears a pending cancel on entry.
    virtual void resetCancelLoad() noexcept {}

    /* The Data folder this backend must read assets from; empty when it has none. */
    virtual std::filesystem::path dataDirectory() const { return {}; }

    virtual Result<nlohmann::json> createPlugin(const nlohmann::json& arguments) {
        return invokeLegacyBackend("CreatePlugin", arguments);
    }

    virtual Result<void> discardCreatedPlugin(std::string_view) {
        return std::unexpected(Error{
            "DiscardCreatedPluginUnavailable",
            "This backend cannot roll back an auto-created plugin"
        });
    }

    virtual Result<nlohmann::json> setFieldValue(const nlohmann::json& arguments) {
        return invokeBackend("SetField", arguments);
    }

    virtual Result<nlohmann::json> copyAsDisabledOverride(const nlohmann::json&) {
        return std::unexpected(Error{
            "CopyAsDisabledOverrideUnavailable",
            "Native copy as disabled override is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> copyAsWrapper(const nlohmann::json&) {
        return std::unexpected(Error{
            "CopyAsWrapperUnavailable",
            "Native copy as wrapper is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> cleanUnusedMasters(const nlohmann::json&) {
        return std::unexpected(Error{
            "CleanMastersUnavailable",
            "Native clean-masters is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> updateOnam(const nlohmann::json&) {
        return std::unexpected(Error{
            "UpdateOnamUnavailable",
            "Native ONAM update is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> repairHedrCount(const nlohmann::json&) {
        return std::unexpected(Error{"RepairHedrCountUnavailable", "Native HEDR repair is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> setLocalizedFlag(const nlohmann::json&) {
        return std::unexpected(Error{"SetLocalizedFlagUnavailable", "Native localized-flag editing is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> stripMastersClean(const nlohmann::json&) {
        return std::unexpected(Error{"StripMastersCleanUnavailable", "Native strip-masters is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> exportPluginText(const nlohmann::json&) {
        return std::unexpected(Error{"ExportPluginTextUnavailable", "Native plugin text export is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> importPluginText(const nlohmann::json&) {
        return std::unexpected(Error{"ImportPluginTextUnavailable", "Native plugin text import is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> batchPatchRecords(const nlohmann::json&) {
        return std::unexpected(Error{"BatchPatchRecordsUnavailable", "Native batch patching is unavailable for this backend"});
    }
    virtual Result<nlohmann::json> patchRulesPreview(const nlohmann::json&) {
        return std::unexpected(Error{"PatchRulesUnavailable", "Native patch rules are unavailable for this backend"});
    }
    virtual Result<nlohmann::json> patchRulesApply(const nlohmann::json&) {
        return std::unexpected(Error{"PatchRulesUnavailable", "Native patch rules are unavailable for this backend"});
    }
    virtual Result<nlohmann::json> compactToEsl(const nlohmann::json&) {
        return std::unexpected(Error{
            "CompactToEslUnavailable",
            "Native compact-to-ESL is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> renumberPluginFormIds(const nlohmann::json&) {
        return std::unexpected(Error{
            "RenumberPluginUnavailable",
            "Native plugin-wide FormID renumbering is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> injectFormsIntoMaster(const nlohmann::json&) {
        return std::unexpected(Error{
            "InjectFormsIntoMasterUnavailable",
            "Native inject-forms-into-master is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> deepCopyAsOverride(const nlohmann::json&) {
        return std::unexpected(Error{
            "DeepCopyUnavailable",
            "Native deep-copy-as-override is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> changeReferencingRecords(const nlohmann::json&) {
        return std::unexpected(Error{
            "ReferenceRemapUnavailable",
            "Native referencing-record remapping is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> revertOverrides(const nlohmann::json&) {
        return std::unexpected(Error{
            "RevertOverridesUnavailable",
            "Native override reverting is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> createMergedPatch(const nlohmann::json&) {
        return std::unexpected(Error{
            "MergedPatchUnavailable",
            "Native merged-patch creation is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> buildSorterPatch(const nlohmann::json&) {
        return std::unexpected(Error{
            "SorterPatchUnavailable",
            "Native item sorter patching is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> createListMergePatch(const nlohmann::json&) {
        return std::unexpected(Error{
            "ListMergePatchUnavailable",
            "Native list-merge patch creation is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> createFullMergedPatch(const nlohmann::json&) {
        return std::unexpected(Error{
            "FullMergedPatchUnavailable",
            "Native full merged patch creation is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> mergePlugins(const nlohmann::json&) {
        return std::unexpected(Error{
            "MergePluginsUnavailable",
            "Native plugin merging is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> checkCircularLeveledLists(const nlohmann::json&) const {
        return std::unexpected(Error{
            "CircularLeveledListCheckUnavailable",
            "Native circular leveled-list checking is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> lootCleaningReport(const nlohmann::json&) const {
        return std::unexpected(Error{
            "LootCleaningReportUnavailable",
            "Native LOOT cleaning report is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> checkForErrors(const nlohmann::json&) const {
        return std::unexpected(Error{
            "CheckForErrorsUnavailable",
            "Native check for errors is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> analyzeCrashLog(
        const std::string&, std::shared_ptr<const fo4::archive::AssetResolver>) const {
        return std::unexpected(Error{
            "CrashLogUnavailable",
            "Crash log analysis is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> analyzePapyrusLog(const std::string&) const {
        return std::unexpected(Error{
            "PapyrusLogUnavailable",
            "Papyrus log analysis is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> scriptShadowReport() const {
        return std::unexpected(Error{
            "ScriptShadowsUnavailable",
            "The loose script shadow report is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> checkQuest(const nlohmann::json&) const {
        return std::unexpected(Error{
            "CheckQuestUnavailable",
            "Native quest check is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> findUnreachable(const nlohmann::json&) const {
        return std::unexpected(Error{
            "FindUnreachableUnavailable",
            "Native reachable-info analysis is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> comparePluginTo(const nlohmann::json&) const {
        return std::unexpected(Error{
            "ComparePluginUnavailable",
            "Native plugin comparison is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> createSeqFile(const nlohmann::json&) const {
        return std::unexpected(Error{
            "SeqGenerationUnavailable",
            "Native SEQ generation is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> conditionFunctionParams() const {
        return std::unexpected(Error{
            "ConditionMetadataUnavailable",
            "Condition parameter metadata is not provided by this backend"
        });
    }

    virtual Result<nlohmann::json> describeElement(const nlohmann::json&) const {
        return std::unexpected(Error{"ElementBackendUnavailable", "Generic element queries are unavailable"});
    }
    virtual Result<nlohmann::json> addElement(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Generic element insertion is unavailable"});
    }
    virtual Result<nlohmann::json> removeElement(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Generic element removal is unavailable"});
    }
    virtual Result<nlohmann::json> moveElement(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Generic element movement is unavailable"});
    }
    virtual Result<nlohmann::json> clearElement(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Generic element clearing is unavailable"});
    }
    virtual Result<nlohmann::json> resetElement(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Structure reset is unavailable"});
    }
    virtual Result<nlohmann::json> changeElementMember(const nlohmann::json&) {
        return std::unexpected(Error{"ElementBackendUnavailable", "Union member change is unavailable"});
    }
    virtual Result<nlohmann::json> copyElementToSelected(const nlohmann::json&) {
        return std::unexpected(Error{
            "CopyElementToSelectedUnavailable",
            "Bulk element copy is unavailable for this backend"
        });
    }
    virtual Result<nlohmann::json> removeElementFromSelected(const nlohmann::json&) {
        return std::unexpected(Error{
            "RemoveElementFromSelectedUnavailable",
            "Bulk element removal is unavailable for this backend"
        });
    }

    virtual Result<nlohmann::json> listCells(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell listing is unavailable"});
    }
    virtual Result<nlohmann::json> getPlacedReferences(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference queries are unavailable"});
    }
    virtual Result<nlohmann::json> getReferenceDetails(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Reference details are unavailable"});
    }
    virtual Result<nlohmann::json> getReferenceRelations(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Reference relations are unavailable"});
    }
    virtual Result<nlohmann::json> getPlacedReferencesAtGrid(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Exterior-cell queries are unavailable"});
    }
    virtual Result<nlohmann::json> getNavmesh(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Navmesh queries are unavailable"});
    }
    virtual Result<nlohmann::json> editNavmesh(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Navmesh edits are unavailable"});
    }
    virtual Result<nlohmann::json> checkNavmesh(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Navmesh checks are unavailable"});
    }
    virtual Result<nlohmann::json> resolveWorldspace(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Worldspace queries are unavailable"});
    }
    virtual Result<nlohmann::json> resolveWorldspaceId(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Worldspace queries are unavailable"});
    }
    virtual Result<nlohmann::json> setPlacedReferenceTransform(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> editPlacedReference(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> undoCellEdit(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell edit history is unavailable"});
    }
    virtual Result<nlohmann::json> redoCellEdit(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell edit history is unavailable"});
    }
    virtual Result<nlohmann::json> getCellEditHistory(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell edit history is unavailable"});
    }
    virtual Result<nlohmann::json> duplicatePlacedReference(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> deletePlacedReference(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> setPlacedReferencesPersistent(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> pastePlacedReferences(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference paste is unavailable"});
    }
    virtual Result<nlohmann::json> getCellProperties(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell properties are unavailable"});
    }
    virtual Result<nlohmann::json> setCellProperties(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell property writes are unavailable"});
    }
    virtual Result<nlohmann::json> moveCellToGrid(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Exterior grid moves are unavailable"});
    }
    virtual Result<nlohmann::json> getCellLand(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell terrain is unavailable"});
    }
    virtual Result<nlohmann::json> getWorldTerrain(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "World terrain is unavailable"});
    }
    virtual Result<nlohmann::json> getDistantLand(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Distant land is unavailable"});
    }
    virtual Result<nlohmann::json> setCellLand(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell terrain writes are unavailable"});
    }
    virtual Result<nlohmann::json> exportWorldHeightmap(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Heightmap export is unavailable"});
    }
    virtual Result<nlohmann::json> importWorldHeightmap(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Heightmap import is unavailable"});
    }
    virtual Result<nlohmann::json> getWorldProperties(const nlohmann::json&) const {
        return std::unexpected(Error{"WorldBackendUnavailable", "Worldspace properties are unavailable"});
    }
    virtual Result<nlohmann::json> setWorldProperties(const nlohmann::json&) {
        return std::unexpected(Error{"WorldBackendUnavailable", "Worldspace property writes are unavailable"});
    }
    virtual Result<nlohmann::json> getCellLandPaint(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Landscape paint data is unavailable"});
    }
    virtual Result<nlohmann::json> getLandTextureDiffuse(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Landscape textures are unavailable"});
    }
    virtual Result<nlohmann::json> setCellLandPaint(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Landscape paint writes are unavailable"});
    }
    virtual Result<nlohmann::json> getWorldRegions(const nlohmann::json&) const {
        return std::unexpected(Error{"WorldBackendUnavailable", "Worldspace regions are unavailable"});
    }
    virtual Result<nlohmann::json> setRegion(const nlohmann::json&) {
        return std::unexpected(Error{"WorldBackendUnavailable", "Region writes are unavailable"});
    }
    virtual Result<nlohmann::json> createRegion(const nlohmann::json&) {
        return std::unexpected(Error{"WorldBackendUnavailable", "Region creation is unavailable"});
    }
    virtual Result<nlohmann::json> getCellSky(const nlohmann::json&) const {
        return std::unexpected(Error{"WorldBackendUnavailable", "Cell sky data is unavailable"});
    }
    virtual Result<nlohmann::json> planCellCleanup(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell cleanup is unavailable"});
    }
    virtual Result<nlohmann::json> applyCellCleanup(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell cleanup writes are unavailable"});
    }
    virtual Result<nlohmann::json> createPlacedObject(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference creation is unavailable"});
    }
    virtual Result<nlohmann::json> placeReference(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference creation is unavailable"});
    }
    virtual Result<nlohmann::json> placeReferences(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Placed-reference creation is unavailable"});
    }
    virtual Result<nlohmann::json> importSettlementBlueprint(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Settlement blueprint import is unavailable"});
    }
    virtual Result<nlohmann::json> assetOperation(std::string_view, const nlohmann::json&) {
        return std::unexpected(Error{"AssetBackendUnavailable", "Asset browsing is unavailable"});
    }
    virtual Result<nlohmann::json> listBaseObjects(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Base-object listing is unavailable"});
    }
    virtual Result<nlohmann::json> listModelBases(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Base-object model listing is unavailable"});
    }
    virtual Result<nlohmann::json> buildRoom(const nlohmann::json&) {
        return std::unexpected(Error{"LayoutBackendUnavailable", "Room building is unavailable"});
    }
    virtual Result<nlohmann::json> editPlacedReferences(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Batch placed-reference writes are unavailable"});
    }
    virtual Result<nlohmann::json> findPlacedBatchTargets(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Batch placed-reference search is unavailable"});
    }
    virtual Result<nlohmann::json> applyPlacedBatch(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Batch placed-reference edits are unavailable"});
    }
    virtual Result<nlohmann::json> planCollection(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Collection planning is unavailable"});
    }
    virtual Result<nlohmann::json> createCollection(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Collection creation is unavailable"});
    }
    virtual Result<nlohmann::json> createAuthoredReference(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Marker and primitive authoring is unavailable"});
    }
    virtual Result<nlohmann::json> applyMultibound(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Multibound assignment is unavailable"});
    }
    virtual Result<nlohmann::json> validateWorkshopSetup(const nlohmann::json&) const {
        return std::unexpected(Error{"CellBackendUnavailable", "Workshop validation is unavailable"});
    }
    virtual Result<nlohmann::json> applyWorkshopSetup(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Workshop setup is unavailable"});
    }
    virtual Result<nlohmann::json> createInteriorCell(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Interior-cell creation is unavailable"});
    }
    virtual Result<nlohmann::json> duplicateInteriorCell(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Interior-cell duplication is unavailable"});
    }
    virtual Result<nlohmann::json> createWorldspace(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Worldspace creation is unavailable"});
    }
    virtual Result<nlohmann::json> deleteCell(const nlohmann::json&) {
        return std::unexpected(Error{"CellBackendUnavailable", "Cell deletion is unavailable"});
    }

    virtual Result<nlohmann::json> getLeveledList(const nlohmann::json&) const {
        return std::unexpected(Error{"LeveledListBackendUnavailable", "Leveled list queries are unavailable"});
    }
    virtual Result<nlohmann::json> setLeveledListSettings(const nlohmann::json&) {
        return std::unexpected(Error{"LeveledListBackendUnavailable", "Leveled list writes are unavailable"});
    }
    virtual Result<nlohmann::json> editLeveledListEntry(const nlohmann::json&) {
        return std::unexpected(Error{"LeveledListBackendUnavailable", "Leveled list writes are unavailable"});
    }
    virtual Result<nlohmann::json> getFormListEntries(const nlohmann::json&) const {
        return std::unexpected(Error{"FormListBackendUnavailable", "Form-list queries are unavailable"});
    }
    virtual Result<nlohmann::json> addFormListEntry(const nlohmann::json&) {
        return std::unexpected(Error{"FormListBackendUnavailable", "Form-list writes are unavailable"});
    }
    virtual Result<nlohmann::json> setFormListEntry(const nlohmann::json&) {
        return std::unexpected(Error{"FormListBackendUnavailable", "Form-list writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeFormListEntry(const nlohmann::json&) {
        return std::unexpected(Error{"FormListBackendUnavailable", "Form-list writes are unavailable"});
    }
    virtual Result<nlohmann::json> getNpc(const nlohmann::json&) const {
        return std::unexpected(Error{"NpcBackendUnavailable", "NPC queries are unavailable"});
    }
    virtual Result<nlohmann::json> editNpcEntries(const nlohmann::json&) {
        return std::unexpected(Error{"NpcBackendUnavailable", "NPC writes are unavailable"});
    }
    virtual Result<nlohmann::json> getFormVisual(const nlohmann::json&) const {
        return std::unexpected(Error{"VisualBackendUnavailable", "Form visual queries are unavailable"});
    }
    virtual Result<nlohmann::json> getPerkEffects(const nlohmann::json&) const {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK effect queries are unavailable"});
    }
    virtual Result<nlohmann::json> setPerkEffects(const nlohmann::json&) {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK effect writes are unavailable"});
    }
    virtual Result<nlohmann::json> getPerkLinks(const nlohmann::json&) const {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK link queries are unavailable"});
    }
    virtual Result<nlohmann::json> setPerkNext(const nlohmann::json&) {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK next writes are unavailable"});
    }
    virtual Result<nlohmann::json> setPerkSound(const nlohmann::json&) {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK sound writes are unavailable"});
    }
    virtual Result<nlohmann::json> setPerkSwf(const nlohmann::json&) {
        return std::unexpected(Error{"PerkBackendUnavailable", "PERK swf writes are unavailable"});
    }
    // Constraint: sound structure writes keep the in-memory plugin unchanged on refusal.
    // Constraint: package tree writes keep the in-memory plugin unchanged on refusal.
    virtual Result<nlohmann::json> addPackageProcedure(const nlohmann::json&) {
        return std::unexpected(Error{"PackageBackendUnavailable", "Package tree writes are unavailable"});
    }
    virtual Result<nlohmann::json> removePackageProcedure(const nlohmann::json&) {
        return std::unexpected(Error{"PackageBackendUnavailable", "Package tree writes are unavailable"});
    }
    virtual Result<nlohmann::json> addSoundFile(const nlohmann::json&) {
        return std::unexpected(Error{"SoundBackendUnavailable", "Sound file writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeSoundFile(const nlohmann::json&) {
        return std::unexpected(Error{"SoundBackendUnavailable", "Sound file writes are unavailable"});
    }
    virtual Result<nlohmann::json> setSoundBase(const nlohmann::json&) {
        return std::unexpected(Error{"SoundBackendUnavailable", "Sound base-link writes are unavailable"});
    }
    virtual Result<nlohmann::json> createSound(const nlohmann::json&) {
        return std::unexpected(Error{"SoundBackendUnavailable", "Sound record creation is unavailable"});
    }
    // Constraint: memory trimming only pages the process out; it never drops plugin data.
    virtual Result<nlohmann::json> releaseMemory(const nlohmann::json&) {
        return std::unexpected(Error{"MemoryBackendUnavailable", "Memory trimming is unavailable"});
    }

    // Constraint: script value writes must keep the in-memory plugin unchanged on refusal.
    virtual Result<nlohmann::json> setScriptValue(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Script value writes are unavailable"});
    }

    // Constraint: script structure writes keep the in-memory plugin unchanged on refusal.
    virtual Result<nlohmann::json> addScript(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Script writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeScript(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Script writes are unavailable"});
    }
    virtual Result<nlohmann::json> addScriptProperty(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Script property writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeScriptProperty(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Script property writes are unavailable"});
    }
    // Constraint: dialogue fragment writes keep the in-memory plugin unchanged on refusal.
    virtual Result<nlohmann::json> setInfoFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "INFO fragment writes are unavailable"});
    }
    virtual Result<nlohmann::json> addInfoFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "INFO fragment writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeInfoFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "INFO fragment writes are unavailable"});
    }
    virtual Result<nlohmann::json> setScenePhaseFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "Scene phase fragment writes are unavailable"});
    }
    virtual Result<nlohmann::json> addScenePhaseFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "Scene phase fragment writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeScenePhaseFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "Scene phase fragment writes are unavailable"});
    }
    // Constraint: removes one PACK, PERK, TERM or scene-level SCEN binding; INFO and QUST are refused toward their own tools.
    virtual Result<nlohmann::json> removeVmadFragment(const nlohmann::json&) {
        return std::unexpected(Error{"FragmentBackendUnavailable", "VMAD fragment writes are unavailable"});
    }
    // Constraint: quest fragment removal refuses unmanaged script source and leaves the plugin unchanged.
    virtual Result<nlohmann::json> removeQuestFragment(const nlohmann::json&) {
        return std::unexpected(Error{"QuestFragmentBackendUnavailable", "Quest fragment removal is unavailable"});
    }
    virtual Result<nlohmann::json> getQuestFragments(const nlohmann::json&) const {
        return std::unexpected(Error{"QuestFragmentBackendUnavailable", "Quest fragment queries are unavailable"});
    }
    // edit_quest_script must stage only a Quest-extending script and must never write into the game Data folder.
    virtual Result<nlohmann::json> getQuestScript(const nlohmann::json&) const {
        return std::unexpected(Error{"QuestScriptBackendUnavailable", "Quest script reads are unavailable"});
    }
    virtual Result<nlohmann::json> editQuestScript(const nlohmann::json&) {
        return std::unexpected(Error{"QuestScriptBackendUnavailable", "Quest script edits are unavailable"});
    }
    // Constraint: quest alias script writes keep the in-memory plugin unchanged on refusal.
    virtual Result<nlohmann::json> addAliasScript(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Quest alias script writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeAliasScript(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Quest alias script writes are unavailable"});
    }
    virtual Result<nlohmann::json> addAliasScriptProperty(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Quest alias script property writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeAliasScriptProperty(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Quest alias script property writes are unavailable"});
    }
    virtual Result<nlohmann::json> setAliasScriptValue(const nlohmann::json&) {
        return std::unexpected(Error{"ScriptBackendUnavailable", "Quest alias script value writes are unavailable"});
    }
    virtual Result<nlohmann::json> getFaction(const nlohmann::json&) const {
        return std::unexpected(Error{"FactionBackendUnavailable", "Faction queries are unavailable"});
    }
    virtual Result<nlohmann::json> editFactionEntries(const nlohmann::json&) {
        return std::unexpected(Error{"FactionBackendUnavailable", "Faction writes are unavailable"});
    }
    virtual Result<nlohmann::json> getWeaponDamageTypes(const nlohmann::json&) const {
        return std::unexpected(Error{"WeaponBackendUnavailable", "Weapon queries are unavailable"});
    }
    virtual Result<nlohmann::json> getMagicEffects(const nlohmann::json&) const {
        return std::unexpected(Error{"MagicEffectBackendUnavailable", "Magic effect queries are unavailable"});
    }
    virtual Result<nlohmann::json> addMagicEffect(const nlohmann::json&) {
        return std::unexpected(Error{"MagicEffectBackendUnavailable", "Magic effect writes are unavailable"});
    }
    virtual Result<nlohmann::json> setMagicEffect(const nlohmann::json&) {
        return std::unexpected(Error{"MagicEffectBackendUnavailable", "Magic effect writes are unavailable"});
    }
    virtual Result<nlohmann::json> removeMagicEffect(const nlohmann::json&) {
        return std::unexpected(Error{"MagicEffectBackendUnavailable", "Magic effect writes are unavailable"});
    }
    virtual Result<nlohmann::json> exportFaceGen(const nlohmann::json&) const {
        return std::unexpected(Error{"FaceGenBackendUnavailable", "FaceGen export is unavailable"});
    }
    virtual Result<nlohmann::json> faceGenStatus(const nlohmann::json&) const {
        return std::unexpected(Error{"FaceGenBackendUnavailable", "FaceGen status is unavailable"});
    }
    virtual Result<nlohmann::json> getIdleTree(const nlohmann::json&) const {
        return std::unexpected(Error{"IdleBackendUnavailable", "Idle animation reads are unavailable"});
    }
    virtual Result<nlohmann::json> moveIdle(const nlohmann::json&) {
        return std::unexpected(Error{"IdleBackendUnavailable", "Idle animation writes are unavailable"});
    }
    virtual Result<nlohmann::json> getRaceSkeletons(const nlohmann::json&) const {
        return std::unexpected(Error{"IdleBackendUnavailable", "Race skeleton reads are unavailable"});
    }
    virtual Result<nlohmann::json> setFurnitureMarkers(const nlohmann::json&) {
        return std::unexpected(Error{"FurnitureBackendUnavailable", "Furniture marker writes are unavailable"});
    }
    virtual Result<nlohmann::json> rebuildLocationRefs(const nlohmann::json&) {
        return std::unexpected(Error{"LocationBackendUnavailable", "Location data rebuilds are unavailable"});
    }
    virtual Result<nlohmann::json> setMessageButtons(const nlohmann::json&) {
        return std::unexpected(Error{"MessageBackendUnavailable", "Message button writes are unavailable"});
    }
    virtual Result<nlohmann::json> getMaterialSwap(const nlohmann::json&) const {
        return std::unexpected(Error{"MaterialSwapBackendUnavailable", "Material swap reads are unavailable"});
    }
    virtual Result<nlohmann::json> setMaterialSwap(const nlohmann::json&) {
        return std::unexpected(Error{"MaterialSwapBackendUnavailable", "Material swap writes are unavailable"});
    }
    virtual Result<nlohmann::json> getTerminalEntries(const nlohmann::json&) {
        return std::unexpected(Error{"TerminalBackendUnavailable", "Terminal reads are unavailable"});
    }
    virtual Result<nlohmann::json> setTerminalEntries(const nlohmann::json&) {
        return std::unexpected(Error{"TerminalBackendUnavailable", "Terminal writes are unavailable"});
    }
};

class NullPluginBackend final : public IPluginBackend {
public:
    Capabilities capabilities() const noexcept override {
        return {};
    }

    Result<nlohmann::json> invoke(std::string_view,
                                  const nlohmann::json&) override {
        return std::unexpected(Error{
            "PluginBackendUnavailable",
            "Native plugin backend is not connected yet"
        });
    }
};

}

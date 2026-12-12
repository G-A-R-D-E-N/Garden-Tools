#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace fo4ide::http {

inline bool isPluginMutationTarget(std::string_view target) {
    return target == "backend" || target == "masters" || target == "cell" || target == "strings" ||
           target == "assets" || target == "layout" || target == "records" || target == "plugin";
}

inline constexpr std::size_t kNoPluginArg = static_cast<std::size_t>(-1);

inline std::size_t pluginArgIndex(std::string_view method) {
    if (method == "CopyAsNewRecord" || method == "DeepCopyAsOverride" ||
        method == "ChangeReferencingRecords" || method == "ResolveConflict" ||
        method == "CopyAsOverride" || method == "CopyAsDisabledOverride" ||
        method == "CopyAsWrapper" || method == "CreateDeltaPatch") return 2;
    if (method == "SetPlacedReferenceTransform" || method == "EditPlacedReference" ||
        method == "DuplicatePlacedReference" || method == "DeletePlacedReference" ||
        method == "SetPlacedReferencesPersistent" ||
        method == "SetCellProperties" || method == "ApplyCellCleanup" ||
        method == "CreateMergedPatch" || method == "CreateFullMergedPatch" ||
        method == "CreateListMergePatch" || method == "CopyAsOverrideMany" ||
        method == "RevertOverrides" || method == "MergePlugins" || method == "ImportSettlementBlueprint" ||
        method == "MoveCellToGrid" || method == "SetCellLand" || method == "SetWorldProperties" ||
        method == "DisableCellPrevis" || method == "ImportWorldHeightmap" || method == "MergeInnr" ||
        method == "ImportInnr" || method == "BatchChangeReferencingRecords") return 1;
    if (method == "CopyElementToSelected" || method == "RemoveElementFromSelected" ||
        method == "FlagEslBatch" || method == "CleanPluginsBatch") return kNoPluginArg;
    return 0;
}

struct ApplySwitch {
    std::size_t index;
    bool applyValue;
    bool appliesByDefault;
};

inline std::optional<ApplySwitch> applySwitch(std::string_view method) {
    struct Entry {
        std::string_view method;
        ApplySwitch flag;
    };
    static constexpr std::array entries{
        Entry{"ImportSettlementBlueprint", {3, false, false}},
        Entry{"PlaceAsset", {12, false, true}},
        Entry{"BuildRoom", {6, false, true}},
        Entry{"BuildSorterPatch", {6, false, false}},
        Entry{"BatchPatchRecords", {6, false, false}},
        Entry{"TranslationApply", {5, false, true}},
        Entry{"RevertOverrides", {4, true, false}},
        Entry{"CleanUnusedMasters", {1, true, true}},
        Entry{"CleanUnused", {1, true, true}},
        Entry{"RemoveIdenticalToMaster", {1, true, false}},
        Entry{"RemoveIdenticalToPreviousOverride", {1, true, false}},
        Entry{"CreateMergedPatch", {2, true, false}},
        Entry{"CreateFullMergedPatch", {2, true, false}},
        Entry{"CreateListMergePatch", {2, true, false}},
        Entry{"CreateDeltaPatch", {3, true, false}},
        Entry{"MergePlugins", {2, true, false}},
        Entry{"RenumberPluginFormIds", {2, true, false}},
        Entry{"InjectFormsIntoMaster", {3, true, false}},
        Entry{"DeepCopyAsOverride", {3, true, false}},
        Entry{"ChangeReferencingRecords", {3, true, false}},
        Entry{"BatchChangeReferencingRecords", {2, true, false}},
        Entry{"SetVwdFromMeshes", {1, true, false}},
        Entry{"CleanupPlacedReferences", {2, true, false}},
        Entry{"CleanPluginsBatch", {3, true, false}},
        Entry{"MergeInnr", {2, true, false}},
        Entry{"ImportInnr", {2, true, false}},
        Entry{"ImportWorldHeightmap", {4, true, false}},
        Entry{"StampCellPrevis", {6, true, true}},
        Entry{"DisableCellPrevis", {3, true, true}}
    };
    for (const auto& entry : entries) {
        if (entry.method == method) return entry.flag;
    }
    return std::nullopt;
}

inline bool isPluginMutatingMethod(std::string_view method) {
    static constexpr std::array exactMethods{
        std::string_view{"PlaceReference"},
        std::string_view{"PlaceReferences"},
        std::string_view{"ImportSettlementBlueprint"},
        std::string_view{"CreateInteriorCell"},
        std::string_view{"DuplicateInteriorCell"},
        std::string_view{"CreateWorldspace"},
        std::string_view{"DeleteCell"},
        std::string_view{"CreatePlacedObject"},
        std::string_view{"DeletePlacedReference"},
        std::string_view{"DuplicatePlacedReference"},
        std::string_view{"PastePlacedReferences"},
        std::string_view{"EditPlacedReference"},
        std::string_view{"SetPlacedReferenceTransform"},
        std::string_view{"SetCellProperties"},
        std::string_view{"UndoCellEdit"},
        std::string_view{"RedoCellEdit"},
        std::string_view{"CleanupCell"},
        std::string_view{"PlaceAsset"},
        std::string_view{"BuildRoom"},
        std::string_view{"AlignReferences"},
        std::string_view{"EditPlacedReferences"},
        std::string_view{"ChangeReferencingRecords"},
        std::string_view{"CleanPlugin"},
        std::string_view{"CleanUnused"},
        std::string_view{"CleanUnusedMasters"},
        std::string_view{"InsertFormLinkListElement"},
        std::string_view{"RepairHedrCount"},
        std::string_view{"ResolveConflict"},
        std::string_view{"CreatePlugin"},
        std::string_view{"ClosePlugin"},
        std::string_view{"MarkModified"},
        std::string_view{"MergePlugins"},
        std::string_view{"SavePlugin"},
        std::string_view{"SavePatch"},
        std::string_view{"Reorder"},
        std::string_view{"ChangeElementMember"},
        std::string_view{"ResetElement"},
        std::string_view{"BatchPatchRecords"},
        std::string_view{"PatchRulesApply"},
        std::string_view{"FlagEslBatch"},
        std::string_view{"CleanPluginsBatch"},
        std::string_view{"StampCellPrevis"},
        std::string_view{"DisableCellPrevis"},
        std::string_view{"GenerateNavmesh"},
        std::string_view{"FinalizeNavmesh"},
        std::string_view{"FindNavmeshCover"},
        std::string_view{"DropNavmeshToGround"},
        std::string_view{"SinkNavmesh"},
        std::string_view{"ImportWorldHeightmap"},
        std::string_view{"TranslationApply"},
        std::string_view{"LocalizePlugin"},
        std::string_view{"DelocalizePlugin"},
        std::string_view{"ImportStrings"},
        std::string_view{"MergeInnr"},
        std::string_view{"ImportInnr"},
        std::string_view{"BatchChangeReferencingRecords"}
    };
    static constexpr std::array prefixes{
        std::string_view{"Set"},
        std::string_view{"Create"},
        std::string_view{"Delete"},
        std::string_view{"Add"},
        std::string_view{"Remove"},
        std::string_view{"Edit"},
        std::string_view{"Copy"},
        std::string_view{"DeepCopy"},
        std::string_view{"Move"},
        std::string_view{"Clear"},
        std::string_view{"Update"},
        std::string_view{"Apply"},
        std::string_view{"Save"},
        std::string_view{"Undo"},
        std::string_view{"Redo"},
        std::string_view{"Place"},
        std::string_view{"Duplicate"},
        std::string_view{"Build"},
        std::string_view{"Align"},
        std::string_view{"Cleanup"},
        std::string_view{"Compact"},
        std::string_view{"Renumber"},
        std::string_view{"Inject"},
        std::string_view{"Discard"},
        std::string_view{"Rename"},
        std::string_view{"Revert"}
    };
    if (method == "SetModGroups" || method == "UpdateModGroupCrcs") return false;
    for (const auto name : exactMethods) {
        if (method == name) return true;
    }
    for (const auto prefix : prefixes) {
        if (method.starts_with(prefix)) return true;
    }
    return false;
}

}

add_library(fo4ide_core INTERFACE)
target_include_directories(fo4ide_core INTERFACE "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(fo4ide_core INTERFACE nlohmann_json::nlohmann_json)

add_library(fo4ide_plugin_api INTERFACE)
target_link_libraries(fo4ide_plugin_api INTERFACE fo4ide_core)

set(FO4IDE_PCH_HEADERS <memory> <optional> <string> <vector> <nlohmann/json.hpp>)

function(fo4ide_add_plugin_library name)
    add_library(${name} STATIC ${ARGN})
    target_link_libraries(${name} PUBLIC fo4ide_plugin_api fo4 fo4ide_archive PRIVATE ZLIB::ZLIB fo4ide_layout)
    if(WIN32)
        target_link_libraries(${name} PRIVATE advapi32 ntdll)
    endif()
    if(FO4IDE_BUILD_TESTS)
        target_compile_definitions(${name} PUBLIC FO4IDE_TEST_HOOKS FO4_TEST_HOOKS)
    endif()
    fo4ide_enable_warnings(${name})
    fo4ide_enable_sanitizers(${name})
    if(name STREQUAL "fo4ide_plugin_common")
        fo4_use_pch(${name} ${FO4IDE_PCH_HEADERS})
    else()
        fo4_reuse_pch(${name} fo4ide_plugin_common)
    endif()
endfunction()

fo4ide_add_plugin_library(
    fo4ide_plugin_common
    plugin/common/RadiclePluginFields.cpp
    plugin/common/RadiclePluginKeywordCreation.cpp
    plugin/common/RadiclePluginStringLanguages.cpp
    plugin/common/RadiclePluginPathIdentity.cpp
    plugin/common/RadiclePluginPerkEpfd.cpp
    plugin/common/RadiclePluginCellEditArguments.cpp
    plugin/common/RadicleLightJson.cpp
    plugin/common/RadiclePluginAssetCatalog.cpp
)

fo4ide_add_plugin_library(
    fo4ide_plugin_conditions
    plugin/conditions/ConditionCodec.cpp
    plugin/conditions/ConditionFunctions.cpp
)

fo4ide_add_plugin_library(
    fo4ide_plugin_journal
    plugin/journal/RadiclePluginJournalProfile.cpp
    plugin/journal/RadiclePluginHeldArchives.cpp
    plugin/journal/RadiclePluginHeldStrings.cpp
    plugin/journal/RadiclePluginHeldLocalization.cpp
)

fo4ide_add_plugin_library(
    fo4ide_plugin_quest
    plugin/quest/RadiclePluginQuestArgs.cpp
    plugin/quest/RadiclePluginQuestFormKeys.cpp
    plugin/quest/RadiclePluginQuestCondition.cpp
    plugin/quest/RadiclePluginQuestAliasFill.cpp
    plugin/quest/RadiclePluginQuestAliasJson.cpp
    plugin/quest/RadiclePluginQuestExisting.cpp
    plugin/quest/RadiclePluginQuestLocalized.cpp
    plugin/quest/RadiclePluginQuestStageSetters.cpp
)
target_link_libraries(fo4ide_plugin_quest PUBLIC fo4ide_plugin_conditions)

fo4ide_add_plugin_library(
    fo4ide_plugin_validate
    plugin/validate/RadiclePluginValidate.cpp
)

fo4ide_add_plugin_library(
    fo4ide_plugin_previs
    plugin/previs/RadiclePluginPrevisAssets.cpp
    plugin/previs/RadiclePluginPrevisPrep.cpp
)

fo4ide_add_plugin_library(
    fo4ide_plugin_backend
    plugin/backend/dispatch/RadiclePluginDispatch.cpp
    plugin/backend/session/RadiclePluginBackend.cpp
    plugin/backend/session/RadiclePluginSessionState.cpp
    plugin/backend/session/RadiclePluginWriteGuard.cpp
    plugin/backend/reads/RadiclePluginQueries.cpp
    plugin/backend/reads/RadiclePluginConditions.cpp
    plugin/backend/session/RadiclePluginPending.cpp
    plugin/backend/session/RadiclePluginHeldBackend.cpp
    plugin/backend/session/RadiclePluginJournalBackend.cpp
    plugin/backend/reads/RadiclePluginAnalysis.cpp
    plugin/backend/masters/RadiclePluginMasters.cpp
    plugin/backend/masters/RadiclePluginStripMasters.cpp
    plugin/backend/mutation/RadiclePluginBatchPatch.cpp
    plugin/backend/mutation/RadiclePluginMutation.cpp
    plugin/backend/mutation/RadiclePluginMutationConditions.cpp
    plugin/backend/mutation/RadiclePluginCopyOverride.cpp
    plugin/backend/mutation/RadiclePluginLifecycle.cpp
    plugin/backend/records/RadiclePluginProjExplHazd.cpp
    plugin/backend/mutation/RadiclePluginCreate.cpp
    plugin/backend/mutation/RadiclePluginScalar.cpp
    plugin/backend/records/RadiclePluginArmor.cpp
    plugin/backend/records/RadiclePluginEffects.cpp
    plugin/backend/records/RadiclePluginFormLinkList.cpp
    plugin/backend/records/RadiclePluginFormList.cpp
    plugin/backend/mutation/RadiclePluginCreationExtras.cpp
    plugin/backend/records/RadiclePluginComponents.cpp
    plugin/backend/quest/RadiclePluginQuest.cpp
    plugin/backend/quest/RadiclePluginQuestStageParse.cpp
    plugin/backend/quest/RadiclePluginQuestAliases.cpp
    plugin/backend/quest/RadiclePluginQuestObjectives.cpp
    plugin/backend/quest/RadiclePluginQuestFragments.cpp
    plugin/backend/quest/RadiclePluginQuestScriptEdit.cpp
    plugin/backend/quest/RadiclePluginQuestReads.cpp
    plugin/backend/dialogue/RadiclePluginDialogue.cpp
    plugin/backend/dialogue/RadiclePluginDialogueRead.cpp
    plugin/backend/dialogue/RadiclePluginScene.cpp
    plugin/backend/dialogue/RadiclePluginSceneRead.cpp
    plugin/backend/quest/RadiclePluginFragments.cpp
    plugin/backend/dialogue/RadiclePluginDialogueBulk.cpp
    plugin/backend/reads/RadiclePluginAssetReferences.cpp
    plugin/backend/strings/RadiclePluginStrings.cpp
    plugin/backend/strings/RadiclePluginStringsEdit.cpp
    plugin/backend/strings/RadiclePluginStringsOverlay.cpp
    plugin/backend/perk/RadiclePluginPerk.cpp
    plugin/backend/perk/RadiclePluginPerkCreate.cpp
    plugin/backend/mutation/RadiclePluginValidateTool.cpp
    plugin/backend/cell/RadiclePluginPrevisPatch.cpp
    plugin/backend/cell/RadiclePluginPrevisGenerate.cpp
    plugin/backend/mutation/RadiclePluginBatchMutation.cpp
    plugin/backend/mutation/RadiclePluginBulkElements.cpp
    plugin/backend/masters/RadiclePluginMasterMutation.cpp
    plugin/backend/reads/RadiclePluginReadApi.cpp
    plugin/backend/reads/RadiclePluginScriptLookup.cpp
    plugin/backend/masters/RadiclePluginEsl.cpp
    plugin/backend/reads/RadiclePluginRecordFlags.cpp
    plugin/backend/records/RadiclePluginDestructible.cpp
    plugin/backend/records/RadiclePluginItpo.cpp
    plugin/backend/cell/RadiclePluginCell.cpp
    plugin/backend/cell/RadiclePluginCellReference.cpp
    plugin/backend/records/RadiclePluginTypedRecords.cpp
)
target_link_libraries(fo4ide_plugin_backend PUBLIC fo4ide_plugin_common fo4ide_plugin_conditions fo4ide_plugin_journal fo4ide_plugin_quest fo4ide_plugin_validate fo4ide_plugin_previs)

fo4ide_add_plugin_library(
    fo4ide_plugin_cell
    plugin/cell/RadiclePluginCellProperties.cpp
    plugin/cell/RadiclePluginWorldProperties.cpp
    plugin/cell/RadiclePluginCellCleanup.cpp
    plugin/cell/RadiclePluginBaseObjects.cpp
    plugin/cell/RadiclePluginLayout.cpp
    plugin/cell/RadiclePluginPlace.cpp
    plugin/cell/RadiclePluginAssets.cpp
)
target_link_libraries(fo4ide_plugin_cell PUBLIC fo4ide_plugin_backend fo4ide_plugin_common)

fo4ide_add_plugin_library(
    fo4ide_plugin_ops
    plugin/ops/RadiclePluginFurnitureMarkers.cpp
    plugin/ops/RadiclePluginMessageButtons.cpp
    plugin/ops/RadiclePluginElement.cpp
    plugin/ops/RadiclePluginMaintenance.cpp
    plugin/ops/RadiclePluginCompact.cpp
    plugin/ops/RadiclePluginRenumber.cpp
    plugin/ops/RadiclePluginInject.cpp
    plugin/ops/RadiclePluginDeepCopy.cpp
    plugin/ops/RadiclePluginReferenceRemap.cpp
    plugin/ops/RadiclePluginOverridePatch.cpp
    plugin/ops/RadiclePluginLeveled.cpp
    plugin/ops/RadiclePluginPerkLinks.cpp
    plugin/ops/RadiclePluginSeq.cpp
    plugin/ops/RadiclePluginCompare.cpp
    plugin/ops/RadiclePluginDisabledOverride.cpp
    plugin/ops/RadiclePluginCopyAsWrapper.cpp
    plugin/ops/RadiclePluginCheck.cpp
    plugin/ops/RadiclePluginSound.cpp
    plugin/ops/RadiclePluginPackage.cpp
    plugin/ops/RadiclePluginScripts.cpp
    plugin/ops/RadiclePluginQuestAliasScripts.cpp
)
target_link_libraries(fo4ide_plugin_ops PUBLIC fo4ide_plugin_backend fo4ide_plugin_conditions)

fo4ide_add_plugin_library(
    fo4ide_plugin_root
    plugin/root/RadiclePluginGraphCache.cpp
    plugin/root/RadiclePluginMemory.cpp
)
target_link_libraries(fo4ide_plugin_root PUBLIC fo4ide_plugin_backend fo4ide_plugin_cell fo4ide_plugin_ops fo4ide_plugin_conditions)

add_library(fo4ide_plugin INTERFACE)
target_link_libraries(fo4ide_plugin INTERFACE fo4ide_plugin_root)

add_library(fo4ide_logging logging/Logger.cpp)
target_link_libraries(fo4ide_logging PUBLIC fo4ide_core spdlog::spdlog)
fo4ide_enable_warnings(fo4ide_logging)
fo4ide_enable_sanitizers(fo4ide_logging)

add_library(fo4ide_settings settings/Settings.cpp)
target_link_libraries(fo4ide_settings PUBLIC fo4ide_core nlohmann_json::nlohmann_json PRIVATE fo4ide_logging)
fo4ide_enable_warnings(fo4ide_settings)
fo4ide_enable_sanitizers(fo4ide_settings)

add_library(fo4ide_process process/ProcessRunner.cpp)
target_link_libraries(fo4ide_process PUBLIC fo4ide_core PRIVATE reproc++)
fo4ide_enable_warnings(fo4ide_process)
fo4ide_enable_sanitizers(fo4ide_process)

add_library(fo4ide_platform platform/PlatformServices.cpp)
target_link_libraries(fo4ide_platform PUBLIC fo4ide_core fo4ide_process)
if(WIN32)
    target_link_libraries(fo4ide_platform PRIVATE ole32 shell32 uuid)
endif()
fo4ide_enable_warnings(fo4ide_platform)
fo4ide_enable_sanitizers(fo4ide_platform)

add_library(fo4ide_window platform/NativeWindow.cpp platform/PopoutRoute.cpp)
target_link_libraries(fo4ide_window PUBLIC fo4ide_core)
if(WIN32)
    target_include_directories(fo4ide_window PRIVATE "${FO4IDE_WEBVIEW2_INCLUDE_DIR}")
    target_compile_definitions(fo4ide_window PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(
        fo4ide_window
        PRIVATE
            "${FO4IDE_WEBVIEW2_LOADER_LIB}"
            user32
            gdi32
            ole32
            oleaut32
            shell32
            shlwapi
            version
    )
endif()
fo4ide_enable_warnings(fo4ide_window)
fo4ide_enable_sanitizers(fo4ide_window)

add_library(fo4ide_mo2 mo2/Mo2Profile.cpp)
target_link_libraries(fo4ide_mo2 PUBLIC fo4ide_core fo4)
fo4ide_enable_warnings(fo4ide_mo2)
fo4ide_enable_sanitizers(fo4ide_mo2)

add_library(fo4ide_tools tools/ToolLocator.cpp)
target_link_libraries(fo4ide_tools PUBLIC fo4ide_core fo4ide_settings)
if(WIN32)
    target_link_libraries(fo4ide_tools PRIVATE advapi32)
endif()
fo4ide_enable_warnings(fo4ide_tools)
fo4ide_enable_sanitizers(fo4ide_tools)

add_library(fo4ide_events events/EventBus.cpp)
target_link_libraries(fo4ide_events PUBLIC fo4ide_core nlohmann_json::nlohmann_json)
fo4ide_enable_warnings(fo4ide_events)
fo4ide_enable_sanitizers(fo4ide_events)

add_library(fo4ide_rpc rpc/RpcDispatcher.cpp)
target_link_libraries(fo4ide_rpc PUBLIC fo4ide_core nlohmann_json::nlohmann_json)
fo4ide_enable_warnings(fo4ide_rpc)
fo4ide_enable_sanitizers(fo4ide_rpc)

add_library(fo4ide_mcp mcp/McpServer.cpp)
target_link_libraries(fo4ide_mcp PUBLIC fo4ide_core fo4ide_rpc nlohmann_json::nlohmann_json)
fo4ide_enable_warnings(fo4ide_mcp)
fo4ide_enable_sanitizers(fo4ide_mcp)

add_library(fo4ide_nif assets/NifService.cpp assets/nifservice/NifServiceImport.cpp assets/nifservice/NifServiceEdit.cpp
    assets/nifservice/NifServiceKeys.cpp assets/nifservice/NifServiceShape.cpp assets/nifservice/NifServiceSkin.cpp assets/NifRender.cpp assets/NifGltfService.cpp
    assets/NifCollisionService.cpp)
target_sources(fo4ide_nif PRIVATE assets/NifSkinBinding.cpp)
target_link_libraries(fo4ide_nif PUBLIC fo4ide_core fo4ide_process fo4 nlohmann_json::nlohmann_json)
fo4ide_enable_warnings(fo4ide_nif)
fo4ide_enable_sanitizers(fo4ide_nif)

add_library(fo4ide_hkx hkx/HkxService.cpp hkx/service/HkxServiceMotion.cpp hkx/service/HkxServiceProject.cpp hkx/service/HkxServiceSkeleton.cpp
    hkx/service/HkxServiceBehavior.cpp hkx/service/HkxServicePhysics.cpp hkx/service/HkxServiceMappers.cpp hkx/service/HkxServiceAnimationIndex.cpp
    hkx/service/HkxServiceCharacter.cpp hkx/HkxBehaviorAuthoring.cpp hkx/HkxRagdollService.cpp hkx/HkxClipEdit.cpp hkx/HkxConvertService.cpp)
target_sources(fo4ide_hkx PRIVATE hkx/HkxInspectService.cpp)
target_sources(fo4ide_hkx PRIVATE hkx/HkxSweepService.cpp)
target_link_libraries(fo4ide_hkx PUBLIC fo4ide_core nlohmann_json::nlohmann_json fo4)
fo4ide_enable_warnings(fo4ide_hkx)
fo4ide_enable_sanitizers(fo4ide_hkx)
if(FO4IDE_BUILD_TESTS)
    target_compile_definitions(fo4ide_hkx PUBLIC FO4IDE_TEST_HOOKS)
endif()

add_library(fo4ide_audio audio/AudioService.cpp)
target_link_libraries(fo4ide_audio PUBLIC fo4ide_core fo4ide_process fo4ide_tools fo4)
fo4ide_enable_warnings(fo4ide_audio)
fo4ide_enable_sanitizers(fo4ide_audio)

add_library(fo4ide_material material/MaterialService.cpp)
target_link_libraries(fo4ide_material PUBLIC fo4ide_core nlohmann_json::nlohmann_json fo4)
fo4ide_enable_warnings(fo4ide_material)
fo4ide_enable_sanitizers(fo4ide_material)

add_library(fo4ide_layout layout/LayoutMath.cpp)
target_link_libraries(fo4ide_layout PUBLIC fo4ide_core)
fo4ide_enable_warnings(fo4ide_layout)
fo4ide_enable_sanitizers(fo4ide_layout)

add_library(
    fo4ide_textures
    textures/DdsDecoder.cpp
    textures/PngWriter.cpp
)
target_link_libraries(fo4ide_textures PUBLIC fo4ide_core fo4 ZLIB::ZLIB)
fo4ide_enable_warnings(fo4ide_textures)
fo4ide_enable_sanitizers(fo4ide_textures)

add_library(
    fo4ide_preview
    preview/PreviewRender.cpp
    preview/PreviewVolumes.cpp
)
target_link_libraries(fo4ide_preview PUBLIC fo4ide_core fo4ide_rpc fo4ide_textures)
fo4ide_enable_warnings(fo4ide_preview)
fo4ide_enable_sanitizers(fo4ide_preview)

add_library(
    fo4ide_archive
    archive/ArchiveService.cpp
    archive/ArchiveBackendCompatibility.cpp
    archive/RadicleArchiveBackend.cpp
    archive/Ba2Reader.cpp
)
target_link_libraries(
    fo4ide_archive
    PUBLIC fo4ide_core fo4ide_process fo4ide_tools nlohmann_json::nlohmann_json fo4
    PRIVATE fo4ide_textures
)
fo4ide_enable_warnings(fo4ide_archive)
fo4ide_enable_sanitizers(fo4ide_archive)

add_library(
    fo4ide_assets
    assets/TextureResolver.cpp
    assets/TextureResolverHash.cpp
    assets/MaterialJson.cpp
    assets/AssetPath.cpp
    assets/NifMaterialLink.cpp
)
target_link_libraries(
    fo4ide_assets
    PUBLIC
        fo4ide_core
        fo4ide_archive
        fo4ide_material
        fo4ide_textures
        nlohmann_json::nlohmann_json
)
fo4ide_enable_warnings(fo4ide_assets)
fo4ide_enable_sanitizers(fo4ide_assets)

add_library(
    fo4ide_app
    app/ServiceTargets.cpp
    app/NifTarget.cpp
    app/NifTargetAssets.cpp
    app/HkxTarget.cpp
    app/NifUvOps.cpp
    app/NifAssetAudit.cpp
    app/PapyrusTarget.cpp
    app/GraphTarget.cpp
    app/AppInteropTarget.cpp
    app/AudioTarget.cpp
    app/MaterialTarget.cpp
    app/ArchiveTarget.cpp
    app/PluginBackendTarget.cpp
    app/LodTarget.cpp
    app/SwfTarget.cpp
    app/SwfTargetFile.cpp
    app/WikiService.cpp
    app/GuiEndpoint.cpp
    app/LayoutTarget.cpp
    app/PreviewTarget.cpp
    app/DestructibleTarget.cpp
    app/DebugChecksTarget.cpp
    app/DebugToolsTarget.cpp
    app/DebugToolsSupport.cpp
    app/DebugToolsTools.cpp
    app/DebugToolsAssetTools.cpp
    app/DebugToolsReferenceTools.cpp
    rpc/PrevisTarget.cpp
)
target_link_libraries(
    fo4ide_app
    PUBLIC
        fo4ide_preview
        fo4
        fo4ide_core
        fo4ide_rpc
        fo4ide_settings
        fo4ide_nif
        fo4ide_hkx
        fo4ide_audio
        fo4ide_material
        fo4ide_archive
        fo4ide_assets
        fo4ide_platform
        fo4ide_process
        fo4ide_mo2
        fo4ide_tools
        fo4ide_plugin_api
        fo4ide_layout
        Threads::Threads
)
# Constraint: the SWF target calls the C ABI, so a static Radicle build must link radicle_c too.
if(TARGET radicle_c)
    target_link_libraries(fo4ide_app PUBLIC radicle_c)
endif()
fo4ide_enable_warnings(fo4ide_app)
fo4_use_pch(fo4ide_app ${FO4IDE_PCH_HEADERS})
fo4ide_enable_sanitizers(fo4ide_app)

if(FO4IDE_BUILD_HTTP)
    add_subdirectory(http)
endif()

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
    plugin/backend/reads/RadiclePluginRecordSearch.cpp
    plugin/backend/reads/RadiclePluginUseInfo.cpp
    plugin/backend/reads/RadiclePluginPatcherIni.cpp
    plugin/backend/reads/RadiclePluginFindText.cpp
    plugin/backend/reads/RadiclePluginConditions.cpp
    plugin/backend/session/RadiclePluginPending.cpp
    plugin/backend/session/RadiclePluginHeldBackend.cpp
    plugin/backend/session/RadiclePluginJournalBackend.cpp
    plugin/backend/reads/RadiclePluginAnalysis.cpp
    plugin/backend/masters/RadiclePluginMasters.cpp
    plugin/backend/masters/RadiclePluginStripMasters.cpp
    plugin/backend/records/RadiclePluginObjectBounds.cpp
    plugin/backend/mutation/RadiclePluginBatchPatch.cpp
    plugin/backend/mutation/RadiclePluginPatchRules.cpp
    plugin/backend/mutation/RadiclePluginBatchReferenceRemap.cpp
    plugin/backend/mutation/RadiclePluginDeltaPatch.cpp
    plugin/backend/mutation/RadiclePluginPackage.cpp
    plugin/backend/mutation/RadiclePluginMutation.cpp
    plugin/backend/mutation/RadiclePluginMutationConditions.cpp
    plugin/backend/mutation/RadiclePluginCopyOverride.cpp
    plugin/backend/mutation/RadiclePluginLifecycle.cpp
    plugin/backend/records/RadiclePluginProjExplHazd.cpp
    plugin/backend/mutation/RadiclePluginCreate.cpp
    plugin/backend/mutation/RadiclePluginScalar.cpp
    plugin/backend/records/RadiclePluginArmor.cpp
    plugin/backend/records/RadiclePluginFormVisual.cpp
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
    plugin/backend/dialogue/RadiclePluginDialogueExport.cpp
    plugin/backend/reads/RadiclePluginAssetReferences.cpp
    plugin/backend/reads/RadiclePluginCrashLog.cpp
    plugin/backend/reads/RadiclePluginPapyrusLog.cpp
    plugin/backend/strings/RadiclePluginStrings.cpp
    plugin/backend/strings/RadiclePluginStringsEdit.cpp
    plugin/backend/strings/RadiclePluginStringsOverlay.cpp
    plugin/backend/strings/RadiclePluginTranslation.cpp
    plugin/backend/perk/RadiclePluginPerk.cpp
    plugin/backend/perk/RadiclePluginPerkCreate.cpp
    plugin/backend/mutation/RadiclePluginValidateTool.cpp
    plugin/backend/cell/RadiclePluginPrevisPatch.cpp
    plugin/backend/cell/RadiclePluginPrevisGenerate.cpp
    plugin/backend/cell/RadiclePluginPrevisCdx.cpp
    plugin/backend/cell/RadiclePluginPrevisPsg.cpp
    plugin/backend/mutation/RadiclePluginBatchMutation.cpp
    plugin/backend/mutation/RadiclePluginBulkElements.cpp
    plugin/backend/masters/RadiclePluginMasterMutation.cpp
    plugin/backend/reads/RadiclePluginReadApi.cpp
    plugin/backend/reads/RadiclePluginScriptLookup.cpp
    plugin/backend/masters/RadiclePluginEsl.cpp
    plugin/backend/masters/RadiclePluginLoadOrderHealth.cpp
    plugin/backend/reads/RadiclePluginRecordFlags.cpp
    plugin/backend/reads/RadiclePluginRecordFlagEdit.cpp
    plugin/backend/reads/RadiclePluginVwdMesh.cpp
    plugin/backend/records/RadiclePluginDestructible.cpp
    plugin/backend/records/RadiclePluginItpo.cpp
    plugin/backend/records/RadiclePluginInnr.cpp
    plugin/backend/session/RadiclePluginModGroups.cpp
    plugin/backend/cell/RadiclePluginCell.cpp
    plugin/backend/cell/RadiclePluginNavmesh.cpp
    plugin/backend/cell/RadiclePluginCellLifecycle.cpp
    plugin/backend/cell/RadiclePluginCellPersistence.cpp
    plugin/backend/cell/RadiclePluginCellPaste.cpp
    plugin/backend/cell/RadiclePluginCellList.cpp
    plugin/backend/cell/RadiclePluginCellAudit.cpp
    plugin/backend/cell/RadiclePluginCellReference.cpp
    plugin/backend/cell/RadiclePluginCellParts.cpp
    plugin/backend/cell/RadiclePluginCellRelations.cpp
    plugin/backend/records/RadiclePluginTypedRecords.cpp
)
target_link_libraries(fo4ide_plugin_backend PUBLIC fo4ide_plugin_common fo4ide_plugin_conditions fo4ide_plugin_journal fo4ide_plugin_quest fo4ide_plugin_validate fo4ide_plugin_previs)

fo4ide_add_plugin_library(
    fo4ide_plugin_cell
    plugin/cell/RadiclePluginCellProperties.cpp
    plugin/cell/RadiclePluginWorldProperties.cpp
    plugin/cell/RadiclePluginRegions.cpp
    plugin/cell/RadiclePluginLandPaint.cpp
    plugin/cell/RadiclePluginHeightmap.cpp
    plugin/cell/RadiclePluginCellCleanup.cpp
    plugin/cell/RadiclePluginBaseObjects.cpp
    plugin/cell/RadiclePluginLayout.cpp
    plugin/cell/RadiclePluginPlace.cpp
    plugin/cell/RadiclePluginBlueprint.cpp
    plugin/cell/RadiclePluginCellAuthoring.cpp
    plugin/cell/RadiclePluginCellMarkers.cpp
    plugin/cell/RadiclePluginAssets.cpp
)
target_link_libraries(fo4ide_plugin_cell PUBLIC fo4ide_plugin_backend fo4ide_plugin_common)

fo4ide_add_plugin_library(
    fo4ide_plugin_ops
    plugin/ops/RadiclePluginFaceGen.cpp
    plugin/ops/RadiclePluginFurnitureMarkers.cpp
    plugin/ops/RadiclePluginIdleAnimations.cpp
    plugin/ops/RadiclePluginLocationRefs.cpp
    plugin/ops/RadiclePluginMessageButtons.cpp
    plugin/ops/RadiclePluginMaterialSwap.cpp
    plugin/ops/RadiclePluginTerminal.cpp
    plugin/ops/RadiclePluginElement.cpp
    plugin/ops/RadiclePluginMaintenance.cpp
    plugin/ops/RadiclePluginCompact.cpp
    plugin/ops/RadiclePluginRenumber.cpp
    plugin/ops/RadiclePluginInject.cpp
    plugin/ops/RadiclePluginDeepCopy.cpp
    plugin/ops/RadiclePluginReferenceRemap.cpp
    plugin/ops/RadiclePluginOverridePatch.cpp
    plugin/ops/RadiclePluginItemSorter.cpp
    plugin/ops/RadiclePluginMerge.cpp
    plugin/ops/RadiclePluginLeveled.cpp
    plugin/ops/RadiclePluginPerkLinks.cpp
    plugin/ops/RadiclePluginSeq.cpp
    plugin/ops/RadiclePluginTextExport.cpp
    plugin/ops/RadiclePluginCompare.cpp
    plugin/ops/RadiclePluginDisabledOverride.cpp
    plugin/ops/RadiclePluginCopyAsWrapper.cpp
    plugin/ops/RadiclePluginCheck.cpp
    plugin/ops/RadiclePluginSound.cpp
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

add_library(fo4ide_tools tools/ToolLocator.cpp tools/GameWriteGuard.cpp)
target_link_libraries(fo4ide_tools PUBLIC fo4ide_core fo4ide_settings)
if(WIN32)
    target_link_libraries(fo4ide_tools PRIVATE advapi32 version)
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
target_sources(fo4ide_nif PRIVATE assets/NifSkinBinding.cpp assets/NifSliderStudio.cpp)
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

add_library(
    fo4ide_fomod
    fomod/Xml.cpp
    fomod/FomodReader.cpp
    fomod/FomodWriter.cpp
    fomod/FomodJson.cpp
    fomod/FomodFiles.cpp
    fomod/FomodValidator.cpp
)
target_link_libraries(fo4ide_fomod PUBLIC fo4ide_core nlohmann_json::nlohmann_json fo4)
fo4ide_enable_warnings(fo4ide_fomod)
fo4ide_enable_sanitizers(fo4ide_fomod)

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
    assets/DataAssetIndex.cpp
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

# Constraint: Lua must build as C++ so lua_error throws instead of longjmp-ing over live C++ objects.
file(GLOB FO4IDE_LUA_SOURCES CONFIGURE_DEPENDS "${lua_SOURCE_DIR}/*.c")
list(FILTER FO4IDE_LUA_SOURCES EXCLUDE REGEX "/(lua|luac|onelua|ltests|linit|liolib|loslib|loadlib|ldblib|lcorolib)[.]c$")
add_library(fo4ide_lua STATIC ${FO4IDE_LUA_SOURCES})
set_source_files_properties(${FO4IDE_LUA_SOURCES} PROPERTIES LANGUAGE CXX)
target_include_directories(fo4ide_lua SYSTEM PUBLIC "${lua_SOURCE_DIR}")
if(MSVC)
    target_compile_options(fo4ide_lua PUBLIC /external:W0)
endif()

add_library(
    fo4ide_app
    app/DoctorService.cpp
    app/ServiceTargets.cpp
    app/NifTarget.cpp
    app/NifTargetAssets.cpp
    app/HkxTarget.cpp
    app/NifUvOps.cpp
    app/NifAssetAudit.cpp
    app/NifObjectBounds.cpp
    app/PapyrusTarget.cpp
    app/PapyrusFindText.cpp
    app/GraphTarget.cpp
    app/AppInteropTarget.cpp
    app/AudioTarget.cpp
    app/MaterialTarget.cpp
    app/PatcherIniTarget.cpp
    app/ArchiveTarget.cpp
    app/AssetPipelineTarget.cpp
    app/AssetResolverSupport.cpp
    app/PluginBackendTarget.cpp
    app/LodTarget.cpp
    app/SwfTarget.cpp
    app/SwfTargetFile.cpp
    app/DataFilesTarget.cpp
    app/WikiService.cpp
    app/GuiEndpoint.cpp
    app/LayoutTarget.cpp
    app/PreviewTarget.cpp
    app/DestructibleTarget.cpp
    app/DiagnosticsTarget.cpp
    app/PapyrusLogTarget.cpp
    app/DebugChecksTarget.cpp
    app/DebugToolsTarget.cpp
    app/DebugToolsSupport.cpp
    app/DebugToolsTools.cpp
    app/DebugToolsAssetTools.cpp
    app/DebugToolsReferenceTools.cpp
    app/AssistantPlatform.cpp
    app/AssistantService.cpp
    app/UpdatePlatform.cpp
    app/UpdateService.cpp
    app/UpdateTarget.cpp
    app/SaveTarget.cpp
    app/FomodTarget.cpp
    app/ScriptTarget.cpp
    script/LuaSandbox.cpp
    script/LuaApi.cpp
    script/LuaPrelude.cpp
    script/ScriptRunner.cpp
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
        fo4ide_fomod
        fo4ide_tools
        fo4ide_plugin_api
        fo4ide_layout
        fo4ide_events
        Threads::Threads
    PRIVATE
        fo4ide_lua
)
# Constraint: the SWF target calls the C ABI, so a static Radicle build must link radicle_c too.
if(TARGET radicle_c)
    target_link_libraries(fo4ide_app PUBLIC radicle_c)
endif()
if(WIN32)
    target_link_libraries(fo4ide_app PRIVATE winhttp)
endif()
fo4ide_enable_warnings(fo4ide_app)
fo4_use_pch(fo4ide_app ${FO4IDE_PCH_HEADERS})
fo4ide_enable_sanitizers(fo4ide_app)

if(FO4IDE_BUILD_HTTP)
    add_subdirectory(http)
endif()

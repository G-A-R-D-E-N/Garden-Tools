add_executable(fo4ide main.cpp HostSetup.cpp McpTools.cpp McpArchiveTools.cpp McpPreviewTools.cpp McpSliderTools.cpp McpPathPolicy.cpp PluginCheck.cpp ScriptCli.cpp CliModes.cpp CkCli.cpp McpCatalog.cpp McpCatalogRead.cpp McpCatalogEdit.cpp McpCatalogService.cpp McpCatalogAssets.cpp McpCatalogLayout.cpp)

target_link_libraries(
    fo4ide
    PRIVATE
        fo4ide_core
        fo4ide_logging
        fo4ide_settings
        fo4ide_process
        fo4ide_events
        fo4ide_rpc
        fo4ide_mcp
        fo4ide_nif
        fo4ide_window
        fo4ide_app
        fo4ide_plugin
)

if(FO4IDE_BUILD_HTTP)
    target_link_libraries(fo4ide PRIVATE fo4ide_http)
    target_compile_definitions(fo4ide PRIVATE FO4IDE_HAS_HTTP=1)
endif()

if(WIN32)
    target_link_libraries(fo4ide PRIVATE dbghelp)
endif()

target_sources(fo4ide PRIVATE McpAttach.cpp)

target_compile_definitions(
    fo4ide
    PRIVATE FO4IDE_SOURCE_WEB_ROOT="${PROJECT_SOURCE_DIR}/../web/dist"
            FO4IDE_VERSION="${PROJECT_VERSION}"
)

set(FO4IDE_PREVIS_BASELINE "${PROJECT_SOURCE_DIR}/../../Radicle/testdata/previs/vanilla_1_11_240_broken.tsv")
if(NOT EXISTS "${FO4IDE_PREVIS_BASELINE}")
    message(FATAL_ERROR "Missing previs baseline: ${FO4IDE_PREVIS_BASELINE}")
endif()
add_custom_command(
    TARGET fo4ide POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:fo4ide>/data/previs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${FO4IDE_PREVIS_BASELINE}" "$<TARGET_FILE_DIR:fo4ide>/data/previs"
)

add_custom_command(
    TARGET fo4ide POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${PROJECT_SOURCE_DIR}/../scripts" "$<TARGET_FILE_DIR:fo4ide>/scripts"
)

fo4ide_enable_warnings(fo4ide)
fo4ide_enable_sanitizers(fo4ide)

# Preserve the historical executable name so existing MO2 launch entries and
# MCP configurations continue to work after the C++ cutover.
set_target_properties(fo4ide PROPERTIES OUTPUT_NAME "FO4RecordEditor")

fo4ide_use_utf8_code_page()

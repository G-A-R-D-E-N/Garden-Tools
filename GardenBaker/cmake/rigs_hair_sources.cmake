# Wave 3 (rigs + hair) standalone C API sources.
# Excluded from standalone target (depend on garden_texture_baker.h / GPU / Object binding headers):
#   - baker_cloth_batch.cpp
#   - baker_hair_scalp_cap.cpp
#   - baker_hair_scalp_cap_grid.cpp
#   - baker_hair_skin.cpp
#   - baker_hair_skin_grid.cpp
#   - baker_skin_mesh.cpp
#   - baker_skin_scatter.cpp
#   - baker_skin_scatter_parse.cpp
#   - baker_skin_weld.cpp
#   - baker_skin_weld_geom.cpp

function(_garden_baker_add_rigs_hair_sources)
	get_target_property(_existing garden_baker SOURCES)
	foreach(_src IN LISTS ARGN)
		if(NOT _src IN_LIST _existing)
			target_sources(garden_baker PRIVATE "${_src}")
			list(APPEND _existing "${_src}")
		endif()
	endforeach()
endfunction()

_garden_baker_add_rigs_hair_sources(
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hair_cards.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hair_grid.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hair_parse.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hair_strands.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_skin_tint.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_skin_tint_math.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_skin_tint_batch.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_dds_codec.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc7.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc_dxt.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc_rgtc.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_mip.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_fft.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_fft_kernels.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_fft_slope.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_backend.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_nif_skin.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_mesh_packer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_npc_rig_scene.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_npc_rig_batch.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_variant_writer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_rigs_hair_json.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_rigs_hair_parse.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_rigs_hair_api.cpp"
)

if(WIN32)
	target_compile_definitions(garden_baker PRIVATE WINDOWS_ENABLED)
endif()

if(GARDEN_BAKER_BUILD_SMOKE)
	add_executable(garden_baker_smoke_rigs_hair
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_rigs_hair.cpp"
	)
	target_compile_features(garden_baker_smoke_rigs_hair PRIVATE cxx_std_17)
	target_include_directories(garden_baker_smoke_rigs_hair PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/compat" "${CMAKE_CURRENT_SOURCE_DIR}")
	target_compile_definitions(garden_baker_smoke_rigs_hair PRIVATE GARDEN_BAKER_STANDALONE=1)
	if(GARDEN_BAKER_DOUBLE_PRECISION)
		target_compile_definitions(garden_baker_smoke_rigs_hair PRIVATE REAL_T_IS_DOUBLE=1)
	endif()
	target_link_libraries(garden_baker_smoke_rigs_hair PRIVATE garden_baker)
	if(MINGW)
		target_link_options(garden_baker_smoke_rigs_hair PRIVATE -static -static-libgcc -static-libstdc++)
	endif()
	enable_testing()
	add_test(NAME garden_baker_smoke_rigs_hair COMMAND garden_baker_smoke_rigs_hair)
endif()

# Pure-C++ Wave 4 (cells + startworld + worldspace + HLOD) baker sources and smoke test.
# Included from GardenCore/baker_standalone/CMakeLists.txt after GARDEN_BAKER_SOURCES is initialized.

set(_GARDEN_WORLD_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_air_pockets.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_air_pockets_core.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_air_pockets_fit.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_air_pockets_placed.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_air_pockets_voxel.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_ao_occlusion.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_far_shadow_raster.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_ground_occlusion.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_ground_occlusion_bvh.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_vertex_occlusion.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_land_repair.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_exterior_occluder.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_ao_self.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_ao_self_bvh.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_ao_self_transfer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_atlas_rebake.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_atlas_rebake_overlay.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_atlas_rebake_raster.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_layer.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_layers_pack.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_mega_chunks.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_mega_chunks_dag.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_mega_chunks_math.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_mips.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hlod_mips_post.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_impostor_push_pull.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_impostor_trace.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_proxy_bake.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_proxy_bvh.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_proxy_input.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_proxy_surface.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_lod_select.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_placed_transform.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_placement_dedupe.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_room_portal.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_room_portal_bvh.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_cell.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_lod_colour.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_lod_noise.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_lod_pages.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_lod_ring.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_terrain_lod_textures.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_worldspace_tscn.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc_dxt.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc_rgtc.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_bc7.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_cpu_mip.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_dds_codec.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_json.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_coerce.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_serialize.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_tscn_json.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_dispatch.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_hlod_dispatch.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_world_api.cpp"
)

foreach(_world_src IN LISTS _GARDEN_WORLD_SOURCES)
	if(NOT _world_src IN_LIST GARDEN_BAKER_SOURCES)
		list(APPEND GARDEN_BAKER_SOURCES "${_world_src}")
	endif()
endforeach()

function(garden_baker_add_world_smoke)
	if(NOT GARDEN_BAKER_BUILD_SMOKE)
		return()
	endif()
	enable_testing()
	add_executable(garden_baker_smoke_world
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_world.cpp"
	)
	target_compile_features(garden_baker_smoke_world PRIVATE cxx_std_17)
	target_include_directories(garden_baker_smoke_world PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	target_compile_definitions(garden_baker_smoke_world PRIVATE GARDEN_BAKER_STANDALONE=1)
	if(GARDEN_BAKER_DOUBLE_PRECISION)
		target_compile_definitions(garden_baker_smoke_world PRIVATE REAL_T_IS_DOUBLE=1)
	endif()
	target_link_libraries(garden_baker_smoke_world PRIVATE garden_baker)
	add_test(NAME garden_baker_smoke_world COMMAND garden_baker_smoke_world)
endfunction()

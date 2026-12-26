# Wave 2 (meshes + lodnifs) standalone gap closures:
#   - thirdparty/meshoptimizer (allocator.cpp, simplifier.cpp) for real ImporterMesh LOD generation
#   - thirdparty/xatlas (xatlas.cpp) for real SurfaceTool lightmap UV unwrap
#   - baker_hex_{fft,fields,joints,tiling}.cpp for periodic hex-lattice detection
#   - baker_scenery_geometry.cpp via compat/core/object/class_db.h
# Intentionally still excluded:
#   - baker_material_utils.cpp (requires GardenCore/baker/garden_texture_baker.h / RenderingDevice
#     plus baker_skin_scatter*.cpp which belong to Wave 3 rigs_hair gaps; shadowing
#     garden_texture_baker.h partially would collide with Wave 3 and Wave 4)

FetchContent_Declare(
	garden_meshopt_src
	URL "https://github.com/zeux/meshoptimizer/archive/refs/tags/v1.3.tar.gz"
	URL_HASH SHA256=ca4f47d451201593904b9e3067fa54b65db94bc34ab5173864950862b748a145
)
FetchContent_GetProperties(garden_meshopt_src)
if(NOT garden_meshopt_src_POPULATED)
	FetchContent_Populate(garden_meshopt_src)
endif()

add_library(garden_meshopt STATIC
	"${garden_meshopt_src_SOURCE_DIR}/src/allocator.cpp"
	"${garden_meshopt_src_SOURCE_DIR}/src/simplifier.cpp"
)
target_compile_features(garden_meshopt PRIVATE cxx_std_17)
target_include_directories(garden_meshopt PUBLIC "${garden_meshopt_src_SOURCE_DIR}/src")
set_target_properties(garden_meshopt PROPERTIES
	POSITION_INDEPENDENT_CODE ON
	CXX_VISIBILITY_PRESET hidden
)

FetchContent_Declare(
	garden_xatlas_src
	URL "https://github.com/jpcy/xatlas/archive/f700c7790aaa030e794b52ba7791a05c085faf0c.tar.gz"
	URL_HASH SHA256=57b56dbedab3bf0a487e4c0ed3cc3fe79210d4a008d59a8326af59196a3487eb
)
FetchContent_GetProperties(garden_xatlas_src)
if(NOT garden_xatlas_src_POPULATED)
	FetchContent_Populate(garden_xatlas_src)
endif()

add_library(garden_xatlas STATIC
	"${garden_xatlas_src_SOURCE_DIR}/source/xatlas/xatlas.cpp"
)
target_compile_features(garden_xatlas PRIVATE cxx_std_17)
target_include_directories(garden_xatlas PUBLIC "${garden_xatlas_src_SOURCE_DIR}/source/xatlas")
if(MSVC)
	target_compile_options(garden_xatlas PRIVATE /FIstdlib.h)
else()
	# Upstream commit f700c779 omits <stdlib.h> (matches Godot's 0001-missing-stdlib-include.patch).
	target_compile_options(garden_xatlas PRIVATE -include stdlib.h)
endif()
target_link_libraries(garden_xatlas PUBLIC Threads::Threads)
set_target_properties(garden_xatlas PROPERTIES
	POSITION_INDEPENDENT_CODE ON
	CXX_VISIBILITY_PRESET hidden
)

target_sources(garden_baker PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hex_fft.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hex_fields.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hex_joints.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_hex_tiling.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/baker_scenery_geometry.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_nif_geom_lods.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_nif_geom_unwrap.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_meshes_gaps_arrays.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_meshes_gaps_coerce.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/src/garden_baker_meshes_gaps.cpp"
)

target_link_libraries(garden_baker PRIVATE garden_meshopt garden_xatlas)

if(GARDEN_BAKER_BUILD_SMOKE)
	add_executable(garden_baker_smoke_meshes_gaps
		"${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_meshes_gaps.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_nif_geom_stubs.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_nif_geom_lods.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_nif_geom_unwrap.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/compat/compat_string.cpp"
	)
	target_compile_features(garden_baker_smoke_meshes_gaps PRIVATE cxx_std_17)
	target_include_directories(garden_baker_smoke_meshes_gaps PRIVATE
		"${CMAKE_CURRENT_SOURCE_DIR}/compat"
		"${CMAKE_CURRENT_SOURCE_DIR}"
		"${CMAKE_CURRENT_SOURCE_DIR}/src"
	)
	target_compile_definitions(garden_baker_smoke_meshes_gaps PRIVATE GARDEN_BAKER_STANDALONE=1)
	if(GARDEN_BAKER_DOUBLE_PRECISION)
		target_compile_definitions(garden_baker_smoke_meshes_gaps PRIVATE REAL_T_IS_DOUBLE=1)
	endif()
	target_link_libraries(garden_baker_smoke_meshes_gaps PRIVATE garden_baker garden_meshopt garden_xatlas Threads::Threads)
endif()

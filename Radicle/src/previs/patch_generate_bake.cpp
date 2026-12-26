#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/patch_assets.hpp"
#include "fo4/previs/uvd.hpp"

namespace fo4::previs::generate_detail {

Stop bake_cell(GenerateRun& run, BakeOutput& baked) {
  const auto& key = run.key;
  const auto& options = run.options;
  const auto& progress = run.progress;
  const auto& data_dir = options.data_dir;
  const auto& winner_name = run.winner_name;
  const auto& plan = run.plan;
  const auto& prepared = run.prepared;
  const auto& oc_files = run.oc_files;
  const auto& output_root = run.output_root;
  const auto cell_prefix = hex8(key.local().value() & 0xFFFFFFu);
  const auto csg_hash = csg_file_hash(run.patch_name);
  const auto material_of = [&](const OcFile& file) {
    return run.materials.empty() ? std::string{} : run.materials[file.objects.front().group_index];
  };
  auto& images = baked.images;
  auto& used_shell = baked.shell;
  auto& physics_triangles = baked.physics_triangles;
  auto& occluder_triangles = baked.occluders;
  auto& physics_meshes = baked.physics_meshes;
  auto& physics_path = baked.physics_path;
  auto& physics_bytes = baked.physics_bytes;

  const auto& models = prepared->models;
  const auto shells = oc_shells(data_dir, options.shell, cell_prefix,
                                {fo4::io::utf8(fo4::io::from_utf8(winner_name).filename()), std::string(key.owner().filename())},
                                run.plugin_load_order.front());
  if (shells.empty()) {
    return std::unexpected(make_error(
        PatchFailure::not_found, "PrevisGenerateShell",
        options.shell.empty() ? "no _OC.NIF template for cell " + cell_prefix + " was found under Data; name the template explicitly"
                              : "could not read the _OC template " + options.shell + " as a loose file or from the Data archives"));
  }
  images.resize(oc_files.size());
  used_shell = shells.front().path;
  baked.shell_count = shells.size();

  physics_meshes = placed_physics_meshes(plan, models, physics_triangles, occluder_triangles);

  for (std::size_t run_index = 0; run_index < oc_files.size(); ++run_index) {
    progress.step("bake", run_index, oc_files.size());
    if (progress.cancelled()) return cancelled_result(run, "bake");
    std::vector<SharedGeomObjectWrite> objects;
    for (const auto& planned : oc_files[run_index].objects) {
      const auto index = planned.group_index;
      for (std::size_t shape_index = 0; shape_index < models[index].shapes.size(); ++shape_index) {
        const auto& shape = models[index].shapes[shape_index];
        const auto& csg_row = prepared->csg.rows[prepared->csg_row_start[index] + shape_index];
        SharedGeomObjectWrite object;
        object.data_offset = csg_row.data_offset;
        object.vertex_desc = shape.mesh.vertex_desc;
        object.vertex_count = shape.mesh.vertex_count;
        object.triangle_count = csg_row.lod_triangle_count;
        object.records.reserve(planned.instances.size());
        for (const auto* planned_instance : planned.instances) {
          const auto& instance = *planned_instance;
          OcPlacement placement;
          placement.source_nif = models[index].path;
          placement.xform = placement_transform_from_euler(instance.transform.x, instance.transform.y, instance.transform.z,
                                                           instance.transform.rx, instance.transform.ry,
                                                           instance.transform.rz, instance.scale);
          object.records.push_back(record_for_placement(placement, shape.local_center, shape.local_radius));
        }
        objects.push_back(std::move(object));
      }
    }
    const auto first_group = oc_files[run_index].objects.front().group_index;
    std::optional<std::vector<std::byte>> image;
    for (const auto& shell : shells) {
      auto attempt = bake_oc_shared_objects_image(models[first_group].nif_bytes, shell.bytes, csg_hash, objects);
      if (!attempt.has_value()) continue;
      image = std::move(*attempt);
      used_shell = shell.path;
      break;
    }
    if (!image.has_value()) {
      return std::unexpected(make_error(
          PatchFailure::parse, "PrevisGenerateBake",
          "Could not bake material " + material_of(oc_files[run_index]) +
              " into a _OC.NIF that addresses the patch's own geometry; none of the " + std::to_string(shells.size()) +
              " templates tried for cell " + cell_prefix + " is a measured _OC shell."));
    }
    images[run_index] = std::move(*image);
  }
  progress.step("bake", oc_files.size(), oc_files.size());

  // Constraint: the cell physics NIF lives beside the cell's _OC files, so one patch never writes another's.
  physics_path = output_root / "Meshes" / "PreCombined" / fo4::io::from_utf8(run.patch_name).filename() /
                 (cell_prefix + "_Physics.NIF");
  if (physics_triangles > 0) {
    try {
      physics_bytes = nif::build_physics_nif(cell_prefix + "_Physics", physics_meshes);
    } catch (const std::exception& error) {
      return std::unexpected(make_error(PatchFailure::parse, "PrevisGeneratePhysics",
                                        std::string("the cell physics NIF could not be built: ") + error.what()));
    }
    if (physics_bytes.empty()) {
      return std::unexpected(make_error(PatchFailure::parse, "PrevisGeneratePhysics", "the cell physics NIF came out empty"));
    }
  }
  return std::nullopt;
}

Stop build_cell_tome(GenerateRun& run, BakeOutput& baked, TomeOutput& out) {
  const auto& key = run.key;
  const auto& options = run.options;
  const auto& progress = run.progress;
  const auto& data_dir = options.data_dir;
  const auto& winner_name = run.winner_name;
  const auto& plan = run.plan;
  const auto& cell_grid = run.cell_grid;
  const auto& output_root = run.output_root;
  const auto& plugin_load_order = run.plugin_load_order;
  const auto plugin_folder = fo4::io::utf8(fo4::io::from_utf8(run.patch_name).filename());
  const auto cell_low24 = key.local().value() & 0xFFFFFFu;
  auto& physics_meshes = baked.physics_meshes;
  auto& tome_path = out.path;
  progress.step("tome", 0, 1);
  tome_path = uvd_tome_path(output_root, plugin_folder, cell_low24);
  if (const auto existing = existing_file_ignoring_case(tome_path.parent_path(), fo4::io::utf8(tome_path.filename()));
      !existing.empty()) {
    tome_path = existing;
  }
  TomeRequest tome_request;
  tome_request.bodies = physics_meshes;
  tome_request.occluders = std::move(baked.occluders);
  tome_request.copy_vanilla = options.copy_vanilla_tome;
  std::vector<std::string> tome_folders{fo4::io::utf8(fo4::io::from_utf8(winner_name).filename())};
  if (const auto owner_folder = std::string(key.owner().filename());
      lower_ascii(owner_folder) != lower_ascii(tome_folders.front())) {
    tome_folders.push_back(owner_folder);
  }
  tome_request.vanilla_tome = uvd_tome_path(data_dir, tome_folders.front(), cell_low24);
  if (options.copy_vanilla_tome) {
    for (const auto& folder : tome_folders) {
      auto bytes = read_vis_tome(data_dir, folder, cell_low24, plugin_load_order, options.asset_roots, options.output_root);
      if (!bytes) continue;
      if (bytes->empty()) {
        return std::unexpected(
            make_error(PatchFailure::parse, "PrevisGenerateTome", "copy_vanilla_tome: source tome is empty in " + folder));
      }
      tome_request.vanilla_tome = uvd_tome_path(data_dir, folder, cell_low24);
      tome_request.vanilla_tome_bytes = std::move(*bytes);
      break;
    }
  }
  if (!plan.interior && cell_grid) {
    constexpr float cell_size = 4096.0f;
    const auto min_x = static_cast<float>(cell_grid->x) * cell_size;
    const auto min_y = static_cast<float>(cell_grid->y) * cell_size;
    tome_request.cell_xy = std::array<float, 4>{min_x, min_y, min_x + cell_size, min_y + cell_size};
  }
  auto tome = build_tome(std::move(tome_request));
  if (!tome) return std::unexpected(make_error(PatchFailure::parse, "PrevisGenerateTome", tome.error()));
  progress.step("tome", 1, 1);
  if (progress.cancelled()) return cancelled_result(run, "tome");
  out.build = std::move(*tome);
  out.written = out.build.result.copied_vanilla || out.build.result.objects > 0;
  return std::nullopt;
}

}  // namespace fo4::previs::generate_detail

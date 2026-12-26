#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/previs/uvd.hpp"

namespace fo4::previs::generate_detail {

void queue_outputs(GenerateRun& run, BakeOutput& baked, const TomeOutput& tome, FileTransaction& files, WrittenFiles& written) {
  const auto& csg_path = run.csg_path;
  const auto& physics_path = baked.physics_path;
  auto& prepared = run.prepared;
  auto& physics_bytes = baked.physics_bytes;
  const auto& materials = run.materials;
  const auto& used_shell = baked.shell;
  const auto& options = run.options;
  const auto physics_triangles = baked.physics_triangles;
  auto& result = run.result;
  const auto csg_rows = prepared->csg.rows.size();
  const auto csg_size = prepared->csg.bytes.size();
  files.write(csg_path, std::move(prepared->csg.bytes));
  files.expect_before(csg_path, std::move(run.existing_csg));
  // Constraint: the grown CSG publishes first, so no _OC.NIF ever addresses rows that are not on disk yet.
  for (std::size_t index = 0; index < run.oc_files.size(); ++index) files.write(run.outputs[index], std::move(baked.images[index]));
  if (physics_triangles > 0) {
    files.write(physics_path, std::move(physics_bytes));
  } else {
    files.remove(physics_path);
  }

  written.csg = {{"path", fo4::io::utf8(csg_path)}, {"rows", csg_rows}, {"bytes", csg_size}};
  result["materials"] = materials;
  result["shell"] = {{"path", used_shell}, {"autoResolved", options.shell.empty()}, {"candidates", baked.shell_count}};
  if (physics_triangles > 0) written.physics = {{"path", fo4::io::utf8(physics_path)}, {"triangles", physics_triangles}};
  auto warnings = nlohmann::json::array();
  if (tome.build.result.copied_vanilla) warnings.push_back("copy_vanilla_tome: reused a shipped cluster tome instead of generating one");
  for (const auto& warning : tome.build.result.warnings) warnings.push_back(warning);
  if (!warnings.empty()) result["warnings"] = std::move(warnings);
  if (tome.build.result.objects > 0) {
    written.uvd = {{"path", fo4::io::utf8(tome.path)},
                   {"objects", tome.build.result.objects},
                   {"culled", tome.build.result.culled},
                   {"bytes", tome.build.result.bytes}};
  }
  if (!tome.written && run.options.patch_into_data) {
    result["warnings"].push_back("no tome was written, so the Data folder's tome for this cell was left as it was");
  }
}

Stop stage_tome_files(GenerateRun& run, const TomeOutput& tome, GeneratedTomeLedger& ledger, FileTransaction& files,
                      WrittenFiles& written) {
  const auto& options = run.options;
  const auto& data_dir = options.data_dir;
  const auto plugin_folder = fo4::io::utf8(fo4::io::from_utf8(run.patch_name).filename());
  const auto cell_low24 = run.key.local().value() & 0xFFFFFFu;
  auto& data_target = written.data_target;
  if (options.patch_into_data && tome.written) {
    const auto data_tome = uvd_tome_path(data_dir, plugin_folder, cell_low24);
    const auto existing = existing_file_ignoring_case(data_tome.parent_path(), fo4::io::utf8(data_tome.filename()));
    const auto target = existing.empty() ? data_tome : existing;
    const auto resolved = [](const std::filesystem::path& path) {
      const auto text = fo4::io::generic_utf8(std::filesystem::weakly_canonical(path));
#if defined(_WIN32)
      return lower_ascii(text);
#else
      return text;
#endif
    };
    if (resolved(target) != resolved(tome.path)) data_target = target;
    written.patched = {{"path", fo4::io::utf8(target)}, {"bytes", tome.build.bytes.size()}, {"issues", 0}};
  }
  std::vector<std::filesystem::path> destinations{tome.path};
  if (data_target) destinations.push_back(*data_target);
  run.destination_lock = lock_patch_paths(std::move(destinations));
  const auto tome_origin = tome.build.result.copied_vanilla ? TomeOrigin::copied : TomeOrigin::generated;
  if (const auto refused = stage_generated_tomes(files, ledger, tome.path, data_target, tome.build.bytes, tome_origin)) {
    return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateTome", *refused));
  }
  return std::nullopt;
}

PatchResult<nlohmann::json> publish_override(GenerateRun& run, const TomeOutput& tome, FileTransaction& files,
                                             WrittenFiles& written) {
  const auto& progress = run.progress;
  const auto& plan = run.plan;
  auto& result = run.result;
  progress.step("cdx", 0, 1);
  GeneratedTomeLedger ledger(run.ledger_path);
  ledger.claim(run.patch_name, run.key.to_string());
  if (ledger.problem()) return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateTome", *ledger.problem()));
  const auto before = read_cell_cdx(run, ledger);
  auto mutated = run.patch;
  if (auto failed = stamp_override(run, mutated, before)) return std::unexpected(*failed);
  auto cdx = stage_cell_cdx(run, mutated, before, ledger);
  if (!cdx) return std::unexpected(cdx.error());
  if (auto stop = stage_tome_files(run, tome, ledger, files, written)) return std::move(*stop);
  if (cdx->staged) {
    files.write(before.path, std::move(cdx->bytes));
    files.expect_before(before.path, before.bytes);
  }
  if (!cdx->note.empty()) result["warnings"].push_back(cdx->note);
  progress.step("cdx", 1, 1);
  if (progress.cancelled()) return cancelled_result(run, "cdx");
  if (attach_completeness(result, plan, cdx->staged, tome.written, cdx->note)) return result;
  progress.step("commit", 0, 1);
  if (progress.cancelled()) return cancelled_result(run, "commit");
  result["csg"] = written.csg;
  if (!written.physics.is_null()) result["physics"] = written.physics;
  if (!written.uvd.is_null()) result["uvd"] = written.uvd;
  if (!written.patched.is_null()) result["patched"] = written.patched;
  if (cdx->written.has_value()) result["cdx"] = *cdx->written;
  if (run.options.acknowledge && !run.options.acknowledge(result)) {
    return std::unexpected(make_error(PatchFailure::internal, "PrevisReply", "the reply could not be prepared"));
  }
  if (const auto failed = files.commit()) {
    return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateWrite", "could not write the previs files: " + *failed));
  }
  run.patch = std::move(mutated);
  return std::move(result);
}

}  // namespace fo4::previs::generate_detail

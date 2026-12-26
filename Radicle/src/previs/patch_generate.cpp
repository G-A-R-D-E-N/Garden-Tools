#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"

#include <cctype>
#include <cstdio>

namespace fo4::previs {

namespace generate_detail {

PatchError make_error(PatchFailure kind, std::string code, std::string message) {
  return PatchError{kind, std::move(code), std::move(message)};
}

std::string lower_ascii(std::string text) {
  for (char& character : text) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  return text;
}

std::filesystem::path existing_file_ignoring_case(const std::filesystem::path& dir, const std::string& name) {
  std::error_code error;
  if (!std::filesystem::is_directory(dir, error)) return {};
  const auto wanted = lower_ascii(name);
  for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
    if (!it->is_regular_file(error)) continue;
    if (lower_ascii(fo4::io::utf8(it->path().filename())) == wanted) return it->path();
  }
  return {};
}

std::string hex8(std::uint32_t value) {
  char buffer[9]{};
  std::snprintf(buffer, sizeof(buffer), "%08X", value);
  return buffer;
}

bool attach_completeness(nlohmann::json& result, const PrecombinePlan& plan, bool cdx_written, bool tome_written,
                         const std::string& cdx_note) {
  nlohmann::json limitations = nlohmann::json::array();
  std::size_t partial = 0;
  if (plan.skipped.foreign_plugin > 0) {
    limitations.push_back("foreign_plugin_refs:" + std::to_string(plan.skipped.foreign_plugin));
  }
  if (plan.skipped.unresolved_plugin > 0) {
    limitations.push_back("unresolved_plugin_refs:" + std::to_string(plan.skipped.unresolved_plugin));
  }
  if (plan.skipped.rotated_node > 0) {
    limitations.push_back("rotated_node_refs:" + std::to_string(plan.skipped.rotated_node));
    ++partial;
  }
  if (!cdx_written) limitations.push_back(cdx_note.empty() ? "cdx_row_missing" : cdx_note);
  if (!tome_written) limitations.push_back("tome_not_written");
  const bool blocked = limitations.size() > partial;
  result["complete"] = limitations.empty();
  result["ok"] = !blocked;
  if (!limitations.empty()) result["limitations"] = std::move(limitations);
  return blocked;
}

nlohmann::json cancelled_result(const GenerateRun& run, const char* stage) {
  return {{"cell", run.key.to_string()}, {"plugin", run.patch_name}, {"cancelled", true}, {"ok", false}, {"stage", stage}};
}

}  // namespace generate_detail

PatchResult<nlohmann::json> generate_cell_previs(Plugin& patch, const env::Environment& env, const FormKey& key,
                                                 const GenerateOptions& options, const PatchProgress& progress) {
  using namespace generate_detail;
  GenerateRun run{patch, env, key, options, progress};
  run.patch_name = std::string(patch.key.filename());
  if (auto stop = check_handle_current(run)) return std::move(*stop);
  if (auto stop = plan_cell(run)) return std::move(*stop);
  if (auto stop = group_exterior(run)) return std::move(*stop);

  run.csg_path = run.output_root / (fo4::io::from_utf8(run.patch_name).stem() += " - Geometry.csg");
  std::shared_ptr<void> csg_lock;
  if (options.apply) csg_lock = lock_patch_paths({run.csg_path});

  if (auto stop = prepare_plan(run)) return std::move(*stop);
  if (auto stop = describe_layout(run)) return std::move(*stop);

  BakeOutput baked;
  if (auto stop = bake_cell(run, baked)) return std::move(*stop);
  TomeOutput tome;
  if (auto stop = build_cell_tome(run, baked, tome)) return std::move(*stop);

  FileTransaction files;
  WrittenFiles written;
  queue_outputs(run, baked, tome, files, written);
  const auto patch_folder = options.patch_dir.empty() ? options.data_dir : options.patch_dir;
  run.ledger_path = patch_folder / (fo4::io::from_utf8(run.patch_name).stem() += " - Generated tomes.json");
  const auto ledger_lock = lock_patch_paths({run.ledger_path});
  try {
    return publish_override(run, tome, files, written);
  } catch (const std::exception& error) {
    return std::unexpected(make_error(PatchFailure::internal, "PrevisGenerateFailed", error.what()));
  }
}

}  // namespace fo4::previs

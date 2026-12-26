#include "fo4/patch/mod_override.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::patch {
namespace {

std::optional<localization::LocalizationTables> source_strings(const Plugin& source,
                                                               const mod::ModProjectRequest& request) {
  if (!source.header.tes4_flags.is_localized()) return std::nullopt;
  std::vector<std::filesystem::path> dirs{request.from.parent_path() / "Strings"};
  for (const auto& root : request.asset_roots) dirs.push_back(root / "Strings");
  const auto opened = archive::AssetResolver::open_roots(request.asset_roots, request.archives,
                                                         archive::ArchiveFailurePolicy::skip);
  localization::LocalizationTables tables;
  for (auto& found : env::load_plugin_string_tables(dirs, source, request.language, &opened.resolver)) {
    localization::table_for(tables, found.table.kind) = std::move(found.table);
  }
  return tables;
}

}  // namespace

mod::ModProjectReport add_mod_override(const mod::ModProjectRequest& request) {
  if (!request.from.is_absolute() || !std::filesystem::is_regular_file(request.from)) {
    throw std::invalid_argument("an override needs the full path of the plugin that holds the record");
  }
  if (request.record.empty()) throw std::invalid_argument("an override needs the record's form key");
  const auto source = read_plugin_file(request.from);
  auto target = mod::read_mod_source(request);
  const auto source_name = std::string(source.key.filename());
  if (source.key == target.key) throw std::invalid_argument("a plugin cannot override its own record: " + source_name);
  const auto key = FormKey::parse(request.record);
  const auto strings = source_strings(source, request);
  const CopiedTextRequired text_required;
  const auto status = copy_record_as_override(target, source, key, request.overwrite, {},
                                              strings ? &*strings : nullptr);
  switch (status) {
    case RecordCopyStatus::inserted:
    case RecordCopyStatus::replaced:
      break;
    case RecordCopyStatus::source_missing:
      throw std::invalid_argument(request.record + " is not in " + source_name);
    case RecordCopyStatus::source_containment_unsupported:
      throw std::invalid_argument("the groups holding " + request.record + " cannot be reproduced");
    case RecordCopyStatus::already_exists:
      throw std::invalid_argument(request.record +
                                  " is already in the patch; overwrite replaces it and discards its edits");
  }
  auto report = mod::write_mod_source(request, target);
  report.actions.insert(report.actions.begin(),
                        {status == RecordCopyStatus::replaced ? "replace" : "add", key.to_string(),
                         "override of " + source_name});
  std::string masters;
  for (const auto& master : target.header.masters) {
    masters += (masters.empty() ? "" : ", ") + std::string(master.key.filename());
  }
  report.notes.push_back("masters: " + masters);
  return report;
}

}  // namespace fo4::patch

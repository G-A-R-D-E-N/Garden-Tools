#include "fo4/c_api_conflict.h"

#include "../core/c_api_env_internal.hpp"
#include "fo4/checks/conflict_kind.hpp"
#include "fo4/checks/modgroups.hpp"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

std::string conflict_row(std::string_view record,
                         std::string_view level,
                         std::string_view path,
                         fo4::ConflictCategory category,
                         const std::vector<fo4::ConflictRole>& roles) {
  std::string row{record};
  row += '\t';
  row += level;
  row += '\t';
  row += path;
  row += '\t';
  row += fo4::conflict_category_name(category);
  row += '\t';
  for (std::size_t index = 0; index < roles.size(); ++index) {
    if (index != 0) row += ',';
    row += fo4::conflict_role_name(roles[index]);
  }
  return row;
}

std::vector<fo4::ModGroupModule> mod_group_modules(const radicle_env& env) {
  std::vector<fo4::ModGroupModule> modules;
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) {
    const auto& plugin = env.value.plugin(i);
    modules.push_back({plugin.key, i, fo4::file_crc32(plugin.path).value_or(0)});
  }
  return modules;
}

radicle_status classify_rows(const radicle_env& env,
                             std::span<const fo4::ModGroupHide> hides,
                             char*** out_strings,
                             size_t* out_count) {
  std::vector<const fo4::Plugin*> load_order;
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) {
    load_order.push_back(&env.value.plugin(i));
  }
  const auto graph = fo4::ConflictGraph::build(load_order);

  std::vector<std::string> rows;
  for (const auto& record : fo4::classify_conflicts(graph, load_order, {}, hides)) {
    const auto key = record.key.to_string();
    rows.push_back(conflict_row(key, "record", {}, record.category, record.roles));
    for (const auto& subrecord : record.subrecords) {
      rows.push_back(conflict_row(key, "subrecord", subrecord.signature.to_string(),
                                  subrecord.category, subrecord.roles));
    }
    for (const auto& field : record.fields) {
      rows.push_back(conflict_row(key, "field", field.path, field.category, field.roles));
    }
  }
  return copy_strings(rows, out_strings, out_count);
}

}  // namespace

extern "C" {

radicle_status radicle_env_classify_conflicts(const radicle_env* env,
                                              char*** out_strings,
                                              size_t* out_count) {
  clear_error();
  if (env == nullptr || out_strings == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  }
  *out_strings = nullptr;
  *out_count = 0;
  return guarded("unknown exception while classifying conflicts",
                 [&] { return classify_rows(*env, {}, out_strings, out_count); });
}

radicle_status radicle_env_classify_conflicts_with_mod_groups(const radicle_env* env,
                                                              const char* mod_groups,
                                                              char*** out_strings,
                                                              size_t* out_count) {
  clear_error();
  if (env == nullptr || mod_groups == nullptr || out_strings == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, mod_groups, out_strings and out_count are required");
  }
  *out_strings = nullptr;
  *out_count = 0;
  return guarded("unknown exception while classifying conflicts", [&] {
    const auto groups = fo4::parse_mod_groups(mod_groups);
    const auto hides = fo4::active_mod_group_hides(groups, mod_group_modules(*env));
    return classify_rows(*env, hides, out_strings, out_count);
  });
}

radicle_status radicle_env_check_mod_groups(const radicle_env* env,
                                            const char* mod_groups,
                                            char*** out_strings,
                                            size_t* out_count) {
  clear_error();
  if (env == nullptr || mod_groups == nullptr || out_strings == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, mod_groups, out_strings and out_count are required");
  }
  *out_strings = nullptr;
  *out_count = 0;
  return guarded("unknown exception while checking mod groups", [&] {
    const auto modules = mod_group_modules(*env);
    std::vector<std::string> rows;
    for (const auto& group : fo4::parse_mod_groups(mod_groups)) {
      const auto status = fo4::check_mod_group(group, modules);
      rows.push_back("group\t" + group.name + "\t" + (status.valid ? "1" : "0") + "\t" +
                     std::to_string(status.present));
      for (const auto& message : status.messages) {
        rows.push_back("message\t" + group.name + "\t" + std::string(fo4::mod_group_level_name(message.level)) +
                       "\t" + message.text);
      }
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

}  // extern "C"

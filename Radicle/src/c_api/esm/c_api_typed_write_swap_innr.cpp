#include "c_api_typed_write.hpp"

#include "../core/c_api_refusal.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/text/encoding.hpp"

#include <set>

namespace radicle_c_typed {
namespace {

constexpr std::size_t k_innr_line_limit = 50;

Refusal bad_swap(const std::string& message) { return {"InvalidMaterialSwap", message}; }

std::optional<std::string> swap_text(const json& object, const char* name, const std::string& where) {
  const auto found = object.find(name);
  if (found == object.end() || found->is_null()) return std::nullopt;
  if (!found->is_string()) throw bad_swap(where + " " + name + " must be a string or null");
  auto stored = fo4::text::utf8_to_windows1252(found->get<std::string>());
  if (!stored) throw bad_swap(where + " " + name + " must be valid UTF-8 representable in Windows-1252");
  if (stored->find('\0') != std::string::npos) throw bad_swap(where + " " + name + " must not contain a NUL byte");
  return std::move(*stored);
}

fo4::forms::MaterialSwapContents swap_contents(const json& argument) {
  const auto parsed = argument.is_string() ? json::parse(argument.get<std::string>(), nullptr, false) : argument;
  if (!parsed.is_object()) throw bad_swap("swap must be an object with treeFolder and substitutions");

  fo4::forms::MaterialSwapContents contents;
  if (auto folder = swap_text(parsed, "treeFolder", "The"); folder && !folder->empty()) {
    contents.tree_folder = std::move(*folder);
  }
  const auto list = parsed.find("substitutions");
  if (list == parsed.end() || list->is_null()) return contents;
  if (!list->is_array()) throw bad_swap("substitutions must be an array");
  if (list->size() > fo4::forms::k_max_material_substitutions) {
    throw bad_swap("An MSWP record holds at most 4096 substitutions");
  }
  for (std::size_t index = 0; index < list->size(); ++index) {
    const auto& item = (*list)[index];
    const auto where = "Substitution " + std::to_string(index + 1);
    if (!item.is_object()) throw bad_swap(where + " must be an object");
    auto original = swap_text(item, "original", where);
    if (!original || original->empty()) throw bad_swap(where + " needs a non-empty original");
    auto replacement = swap_text(item, "replacement", where);
    auto folder = swap_text(item, "folder", where);
    std::optional<float> remap;
    if (const auto found = item.find("colorRemappingIndex"); found != item.end() && !found->is_null()) {
      if (!found->is_number()) throw bad_swap(where + " colorRemappingIndex must be a number or null");
      remap = finite_float(*found);
      if (!remap) throw bad_swap(where + " colorRemappingIndex must be a finite 32-bit float");
    }
    contents.substitutions.push_back({std::move(*original), std::move(replacement), std::move(folder), remap});
  }
  return contents;
}

void check_swap(fo4::forms::MaterialSwapWrite status, const std::string& key) {
  using Write = fo4::forms::MaterialSwapWrite;
  switch (status) {
    case Write::written: return;
    case Write::record_missing: throw Refusal("RecordNotFound", "Record is not present: " + key);
    case Write::unsupported_record:
      throw Refusal("WrongRecordType", "set_material_swap requires an MSWP record: " + key);
    case Write::too_many_substitutions: throw bad_swap("An MSWP record holds at most 4096 substitutions");
    case Write::invalid_path: throw bad_swap("Every original needs a path, and no path may contain a NUL byte");
    case Write::duplicate_original:
      throw Refusal("MaterialSwapDuplicate",
                    "Two substitutions swap the same original material; each original may appear once");
    case Write::invalid_color_remap: throw bad_swap("A colour remapping index must be a finite number");
    case Write::unexpected_layout:
      throw Refusal("MaterialSwapLayout",
                    "The substitutions of " + key + " are not in the expected BNAM, SNAM, FNAM, CNAM layout");
  }
  throw Refusal("MaterialSwapWriteFailed", "The material swap could not be written to " + key);
}

fo4::InnrHost innr_host(const EditContext& context) {
  return {[&context](fo4::Plugin& target, const fo4::PluginKey& owner) {
    EditContext scoped{context.env, target, context.name};
    ensure_owner_master(scoped, owner);
  }};
}

bool apply_arg(const json& args) {
  const auto& value = arg_at(args, 2);
  return value.is_boolean() && value.get<bool>();
}

std::string more_line(std::size_t total, const char* suffix) {
  if (total <= k_innr_line_limit) return {};
  return "\n  ...and " + std::to_string(total - k_innr_line_limit) + suffix;
}

std::string skip_lines(const std::vector<fo4::InnrSkip>& skipped) {
  std::string text;
  for (std::size_t i = 0; i < std::min(skipped.size(), k_innr_line_limit); ++i) {
    const auto& item = skipped[i];
    text += "\n  skipped ";
    if (item.key != fo4::FormKey{}) text += item.key.to_string() + " ";
    if (!item.plugin.empty()) text += "(" + std::string(item.plugin.filename()) + ") ";
    text += "- " + item.reason;
  }
  return text + more_line(skipped.size(), " more skipped.");
}

Edit innr_reply(const EditContext& context, std::string text, bool apply, std::size_t written) {
  if (!apply) return {text + "\nRe-run with apply=true to write.", false};
  if (written == 0) return {text + "\nNothing to write.", false};
  return {text + "\nSavePlugin to persist " + context.name + ".", true};
}

}  // namespace

// Constraint: args is [plugin, formKey, swap].
Edit set_swap(EditContext& context, const json& args) {
  const auto key = form_key(string_arg(args, 1));
  const auto contents = swap_contents(arg_at(args, 2));
  check_swap(fo4::forms::set_material_swap(context.plugin, key, contents), key.to_string());
  return {"Set " + std::to_string(contents.substitutions.size()) + " material substitution(s) on " + key.to_string() +
              " in " + context.name + ". Call save_plugin to persist.",
          true};
}

// Constraint: args is [sources, patch, apply]; the edited plugin is the patch.
Edit merge_innr(EditContext& context, const json& args) {
  const auto names = radicle_c_detail::split_csv(string_arg(args, 0).c_str());
  std::set<std::size_t> indices;
  for (const auto& name : names) {
    const auto index = context.env.find_plugin(name);
    if (!index) throw Refusal("SourcePluginNotLoaded", "Source plugin is not loaded: " + name);
    if (context.env.plugin(*index).key == context.plugin.key) {
      throw Refusal("InnrPatchIsSource", "The patch cannot also be a source: " + name);
    }
    indices.insert(*index);
  }
  if (indices.size() < 2) {
    throw Refusal("InnrNeedsSources", "Choose at least two source plugins that override INNR records.");
  }
  std::vector<const fo4::Plugin*> sources;
  for (const auto index : indices) sources.push_back(&context.env.plugin(index));

  const bool apply = apply_arg(args);
  const auto report = fo4::merge_innr_into_patch(context.plugin, sources, apply, innr_host(context));
  if (report.status != fo4::InnrStatus::ok) throw Refusal("MergeInnrFailed", report.message);

  auto text = std::string(apply ? "Merged " : "DRY RUN: would merge ") + std::to_string(report.written) +
              " INNR record(s) into " + context.name + " (" + std::to_string(report.single_source) +
              " held by one plugin left alone).";
  for (std::size_t i = 0; i < std::min(report.entries.size(), k_innr_line_limit); ++i) {
    const auto& entry = report.entries[i];
    text += "\n  " + entry.key.to_string() + " " + utf8(entry.editor_id) + ": " + std::to_string(entry.rules_total) +
            " rule(s), +" + std::to_string(entry.rules_added) + " added, " + std::to_string(entry.rules_replaced) +
            " replaced by a later plugin";
    if (entry.winner_complete) text += " [last plugin already holds all of them, not written]";
    if (entry.replaces_patch_record) text += " [replaces the record already in the patch]";
  }
  text += more_line(report.entries.size(), " more.") + skip_lines(report.skipped);
  return innr_reply(context, std::move(text), apply, report.written);
}

// Constraint: args is [json, patch, apply]; the edited plugin is the patch.
Edit import_innr(EditContext& context, const json& args) {
  const auto document = string_arg(args, 0);
  if (document.empty()) throw Refusal("InnrJsonMissing", "Paste the INNR JSON document to import.");
  std::vector<const fo4::Plugin*> load_order;
  for (std::size_t i = 0; i < context.env.plugins().size(); ++i) load_order.push_back(&context.env.plugin(i));

  const bool apply = apply_arg(args);
  const auto report = fo4::import_innr_json(context.plugin, load_order, document, apply, innr_host(context));
  if (report.status != fo4::InnrStatus::ok) throw Refusal("ImportInnrFailed", report.message);

  auto text = std::string(apply ? "Imported " : "DRY RUN: would import ") + std::to_string(report.written) +
              " INNR record(s) into " + context.name + ".";
  for (std::size_t i = 0; i < std::min(report.entries.size(), k_innr_line_limit); ++i) {
    const auto& entry = report.entries[i];
    text += "\n  " + entry.key.to_string() + ": " + std::to_string(entry.rules_total) + " rule(s)" +
            (entry.unchanged ? " [same as the loaded record, not written]" : "");
  }
  text += more_line(report.entries.size(), " more.") + skip_lines(report.skipped);
  return innr_reply(context, std::move(text), apply, report.written);
}

}  // namespace radicle_c_typed

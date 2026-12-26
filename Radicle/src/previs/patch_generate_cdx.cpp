#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/previs/detect.hpp"

#include <algorithm>
#include <unordered_map>
#include <unordered_set>

namespace fo4::previs::generate_detail {

namespace {

// Constraint: a row's form (and kind-6 extra, a CELL FormID) is encoded against the patch masters that wrote it, so it is decoded there and re-encoded against the final masters.
bool remap_cdx_rows(CdxFile& file, const PluginFormIdContext& from, const PluginFormIdContext& to) {
  const auto remap = [&](std::uint32_t value) {
    return encode_plugin_form_id(resolve_plugin_form_id(RawFormId{value}, from), to).value();
  };
  try {
    for (auto& row : file.rows) {
      row.form = remap(row.form);
      if (cdx_kind(row.key) == k_cdx_kind_exterior_oc) row.extra = remap(row.extra);
    }
  } catch (const std::exception&) {
    return false;
  }
  std::ranges::sort(file.rows, [](const CdxRow& left, const CdxRow& right) {
    return left.form != right.form ? left.form < right.form : left.key < right.key;
  });
  return true;
}

std::filesystem::path cell_cdx_path(const GenerateRun& run) {
  const auto patch_folder = run.options.patch_dir.empty() ? run.options.data_dir : run.options.patch_dir;
  return patch_folder / (fo4::io::from_utf8(run.patch_name).stem() += ".cdx");
}

std::vector<std::string> master_names(const PluginFormIdContext& context) {
  std::vector<std::string> names;
  names.reserve(context.masters.size());
  for (const auto& master : context.masters) names.emplace_back(master.key.filename());
  return names;
}

// Constraint: existing master indices never move once a CDX exists, so a patch that was not saved still reads its rows.
std::optional<PatchError> add_reference_masters(GenerateRun& run, Plugin& mutated, const CdxState& before) {
  const auto& env = run.env;
  const auto& plan = run.plan;
  const auto& worldspace_key = run.worldspace_key;
  const auto& patch_name = run.patch_name;
  bool masters_added = false;
  const auto load_index = [&](const PluginKey& plugin_key) -> std::optional<std::size_t> {
    for (std::size_t index = 0; index < env.plugins().size(); ++index) {
      if (env.plugins()[index].key == plugin_key) return index;
    }
    return std::nullopt;
  };
  std::vector<MasterDescriptor> masters;
  masters.reserve(mutated.header.masters.size() + 1);
  for (const auto& master : mutated.header.masters) masters.push_back({master.key, master.kind});
  const auto patch_index = load_index(mutated.key);
  std::vector<PluginKey> required_owners;
  required_owners.reserve(before.masters.size() + 1 + plan.groups.size());
  for (const auto& name : before.masters) required_owners.push_back(PluginKey::from_filename(name));
  if (worldspace_key) required_owners.push_back(worldspace_key->owner());
  for (const auto& group : plan.groups) {
    for (const auto& instance : group.instances) required_owners.push_back(instance.reference.owner());
  }
  for (const auto& owner : required_owners) {
    if (owner == mutated.key) continue;
    if (std::ranges::any_of(masters, [&](const auto& master) { return master.key == owner; })) continue;
    const auto owner_index = load_index(owner);
    if (!owner_index.has_value()) {
      return make_error(PatchFailure::not_found, "PrevisGenerateMaster",
                        "Reference owner is not loaded: " + std::string(owner.filename()));
    }
    if (patch_index.has_value() && *patch_index <= *owner_index) {
      return make_error(PatchFailure::invalid_argument, "MasterOrder",
                        "Master " + std::string(owner.filename()) + " does not load before " + patch_name +
                            "; a master must precede the plugin that declares it");
    }
    const auto& owner_plugin = env.plugin(*owner_index);
    masters.push_back({owner, classify_plugin_kind(owner_plugin.header.tes4_flags, owner_plugin.key)});
    masters_added = true;
  }
  if (masters_added) {
    mutated = remap_plugin_masters(std::move(mutated), std::move(masters));
    std::vector<PluginKey> load_order;
    load_order.reserve(env.plugins().size());
    for (const auto& info : env.plugins()) load_order.push_back(info.key);
    const bool every_master_loaded = std::ranges::all_of(mutated.header.masters, [&](const auto& master) {
      return std::ranges::find(load_order, master.key) != load_order.end();
    });
    if (every_master_loaded && before.bytes.empty()) mutated = sort_plugin_masters(std::move(mutated), load_order);
  }
  return std::nullopt;
}

struct CdxRows {
  std::vector<CdxRow> copied;
  std::vector<CdxRow> built;
  std::string source;
  std::string note;
};

CdxRows find_cell_cdx_rows(GenerateRun& run, const Plugin& mutated, const PluginFormIdContext& patch_context) {
  const auto& env = run.env;
  const auto& key = run.key;
  const auto& plan = run.plan;
  const auto& worldspace_key = run.worldspace_key;
  const auto& cell_grid = run.cell_grid;
  const auto& exterior = run.exterior;
  const auto& data_dir = run.options.data_dir;
  const auto& source = *run.source;
  CdxRows rows;
  auto& cdx_rows = rows.copied;
  auto& built_rows = rows.built;
  auto& cdx_source = rows.source;
  auto& cdx_note = rows.note;
  if (!plan.interior && !worldspace_key) {
    cdx_note = std::string(k_no_worldspace_cdx_note);
  } else {
    const auto& row_key = plan.interior ? key : *worldspace_key;
    const auto grid = plan.interior || !cell_grid ? 0u : encode_cdx_grid(CdxGrid{cell_grid->x, cell_grid->y});
    std::vector<const Plugin*> index_order{&source};
    for (std::size_t index = 0; index < env.plugins().size(); ++index) {
      if (!(env.plugin(index).key == source.key)) index_order.push_back(&env.plugin(index));
    }
    auto indexed = find_cdx_rows_in_indexes(data_dir, index_order, mutated, row_key, grid);
    const auto searched = std::move(indexed.searched);
    cdx_rows = std::move(indexed.rows);
    cdx_source = std::move(indexed.source);
    if (exterior) {
      std::erase_if(cdx_rows, [](const CdxRow& row) { return cdx_kind(row.key) == k_cdx_kind_exterior_oc; });
      std::vector<std::uint32_t> mesh_ids;
      for (const auto& mesh_group : exterior->groups) mesh_ids.push_back(mesh_group.mesh_id);
      built_rows = build_exterior_oc_cdx_rows(encode_plugin_form_id(row_key, patch_context).value(),
                                              encode_plugin_form_id(key, patch_context).value(),
                                              CdxGrid{plan.grid->x, plan.grid->y}, mesh_ids);
      cdx_source = cdx_source.empty() ? std::string("built kind-6 rows") : cdx_source + " and built kind-6 rows";
    }
    if (cdx_rows.empty() && built_rows.empty()) {
      cdx_note = "no readable CDX under Data has a row for this cell (" +
                 (searched.empty() ? std::string("no index was readable") : searched) +
                 "); its kind and opaque words are unmeasured, so no row was written";
    }
  }
  return rows;
}

CdxState read_cdx_state(std::filesystem::path path, const Plugin& patch, const GeneratedTomeLedger& ledger) {
  CdxState before;
  before.path = std::move(path);
  before.bytes = read_patch_file(before.path);
  auto recorded = ledger.cdx_masters(before.bytes);
  before.masters = recorded ? std::move(*recorded) : master_names(plugin_form_id_context(patch));
  return before;
}

PatchResult<CdxFile> open_cdx_file(const CdxState& before, const PluginFormIdContext& patch_context) {
  const auto& cdx_path = before.path;
  const auto existing_cdx = read_patch_cdx(cdx_path);
  std::error_code cdx_size_error;
  if (!existing_cdx && std::filesystem::file_size(cdx_path, cdx_size_error) > 0 && !cdx_size_error) {
    return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateCdx",
                                      "the existing CDX " + fo4::io::utf8(cdx_path) + " could not be read, so it was not replaced"));
  }
  auto file = existing_cdx.value_or(CdxFile{});
  if (existing_cdx && before.masters != master_names(patch_context)) {
    auto original_context = patch_context;
    original_context.masters.clear();
    for (const auto& name : before.masters) {
      const auto key = PluginKey::from_filename(name);
      for (const auto& master : patch_context.masters) {
        if (master.key == key) original_context.masters.push_back(master);
      }
    }
    if (original_context.masters.size() != before.masters.size() ||
        !remap_cdx_rows(file, original_context, patch_context)) {
      return std::unexpected(make_error(PatchFailure::parse, "PrevisGenerateCdx",
                                        "the existing CDX " + fo4::io::utf8(cdx_path) +
                                            " has a row that cannot move to the new master table"));
    }
  }
  return file;
}

void apply_cdx_rows(CdxFile& file, const CdxRows& rows) {
  auto sorted_rows = rows.copied;
  std::ranges::stable_sort(sorted_rows, [](const CdxRow& left, const CdxRow& right) {
    return left.form < right.form || (left.form == right.form && left.key < right.key);
  });
  const std::span<const CdxRow> ordered(sorted_rows);
  for (std::size_t begin = 0; begin < ordered.size();) {
    std::size_t end = begin + 1;
    while (end < ordered.size() && ordered[end].form == ordered[begin].form && ordered[end].key == ordered[begin].key) ++end;
    replace_cdx_rows(file, ordered.subspan(begin, end - begin));
    begin = end;
  }
  replace_cdx_rows(file, rows.built);
}

PatchResult<std::vector<std::byte>> seal_cdx_file(const CdxFile& file) {
  auto bytes = write_cdx(file);
  const auto issues = validate_cdx(bytes);
  if (!issues.empty()) {
    return std::unexpected(make_error(PatchFailure::parse, "PrevisGenerateCdx", "merged CDX failed validation: " + issues.front()));
  }
  return bytes;
}

PatchResult<nlohmann::json> merge_cdx_file(const CdxState& before, const CdxRows& rows,
                                           const PluginFormIdContext& patch_context,
                                           std::vector<std::byte>& out_bytes) {
  auto file = open_cdx_file(before, patch_context);
  if (!file)
    return std::unexpected(file.error());
  apply_cdx_rows(*file, rows);
  auto bytes = seal_cdx_file(*file);
  if (!bytes)
    return std::unexpected(bytes.error());
  out_bytes = std::move(*bytes);
  return nlohmann::json{{"path", fo4::io::utf8(before.path)}, {"rows", file->rows.size()}, {"source", rows.source}};
}

}  // namespace

CdxState read_cell_cdx(const GenerateRun& run, const GeneratedTomeLedger& ledger) {
  return read_cdx_state(cell_cdx_path(run), run.patch, ledger);
}

std::optional<PatchError> stamp_override(GenerateRun& run, Plugin& mutated, const CdxState& before) {
  const auto& key = run.key;
  const auto& plan = run.plan;
  const auto& exterior = run.exterior;
  const auto& group_ids = run.group_ids;
  if (auto failed = copy_cell_override(mutated, *run.source, key)) return failed;
  if (find_record(mutated, key) == nullptr) {
    return make_error(PatchFailure::internal, "CopyOverrideFailed", "Could not copy CELL override into patch");
  }
  if (auto failed = add_reference_masters(run, mutated, before)) return failed;
  const auto patch_context = plugin_form_id_context(mutated);
  const auto xcri = exterior ? xcri_from_exterior_grouping(*exterior, patch_context)
                             : xcri_from_group_ids(plan, group_ids, patch_context);
  StampRequest request{.pcmb_stamp = run.stamp, .visi_stamp = run.stamp, .xcri = xcri, .rvis_root = std::nullopt};
  if (!plan.interior && !record_has_subrecord(mutated, key, Signature::from_string("RVIS"))) {
    request.rvis_root = encode_plugin_form_id(key, patch_context);
  }
  if (const auto status = stamp_cell_previs(mutated, key, request); status != StampStatus::ok) {
    return make_error(PatchFailure::internal, "PrevisGenerateFailed",
                      status == StampStatus::form_version_unsupported
                          ? "XCRI holds one-word references, which cannot be stamped"
                          : "Could not write PCMB/VISI/XCRI on the CELL override");
  }
  set_no_previs_flag(mutated, key, false);
  return std::nullopt;
}

PatchResult<CdxOutcome> stage_cell_cdx(GenerateRun& run, const Plugin& mutated, const CdxState& before,
                                       GeneratedTomeLedger& ledger) {
  const auto patch_context = plugin_form_id_context(mutated);
  const auto rows = find_cell_cdx_rows(run, mutated, patch_context);
  CdxOutcome out;
  out.note = rows.note;
  out.staged = !rows.copied.empty() || !rows.built.empty();
  if (!out.staged) return out;
  auto written = merge_cdx_file(before, rows, patch_context, out.bytes);
  if (!written) return std::unexpected(written.error());
  out.written = std::move(*written);
  ledger.record_cdx(out.bytes, master_names(patch_context), before.bytes, before.masters);
  return out;
}

}  // namespace fo4::previs::generate_detail

namespace fo4::previs {

PatchResult<BuiltCdx> build_patch_cdx(const env::Environment& env, const std::string& patch_name,
                                      std::span<const FormKey> cells, const BuildCdxOptions& options) {
  using namespace generate_detail;
  const auto patch_index = env.find_plugin(patch_name);
  if (!patch_index) {
    return std::unexpected(
        make_error(PatchFailure::not_found, "TargetPluginNotLoaded", "Patch plugin is not loaded: " + patch_name));
  }
  const auto& patch = env.plugin(*patch_index);
  if (options.apply) {
    if (auto refused = previs_patch_error(env, patch))
      return std::unexpected(*refused);
  }
  if (options.data_dir.empty()) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisDataDir", "dataDir is required"));
  }
  if (options.apply) {
    if (const auto other = stem_alias(env, patch_name, options.patch_dir, options.data_dir)) {
      return std::unexpected(
          make_error(PatchFailure::invalid_argument, "PrevisGenerateStemAlias",
                     patch_name + " would share its CDX with " + *other + "; rename the patch plugin"));
    }
  }
  const auto xcri_signature = Signature::from_string("XCRI");
  std::vector<FormKey> requested(cells.begin(), cells.end());
  std::unordered_map<FormKey, const Record*> stamped;
  visit_records(patch, [&](const Record& record) {
    if (record.header.signature != Signature::from_string("CELL") || !find_subrecord(record, xcri_signature))
      return;
    if (stamped.emplace(record.form_key, &record).second && cells.empty())
      requested.push_back(record.form_key);
  });
  std::vector<const Plugin*> index_order;
  for (std::size_t index = env.plugins().size(); index-- > 0;) {
    if (index != *patch_index)
      index_order.push_back(&env.plugin(index));
  }

  const auto patch_context = plugin_form_id_context(patch);
  const auto folder = options.patch_dir.empty() ? options.data_dir : options.patch_dir;
  const auto stem = fo4::io::from_utf8(patch_name).stem();
  auto cdx_path = folder / stem;
  auto ledger_path = folder / stem;
  GeneratedTomeLedger ledger(ledger_path += " - Generated tomes.json");
  ledger.claim(patch_name, "");
  if (ledger.problem())
    return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateTome", *ledger.problem()));
  const auto before = read_cdx_state(cdx_path += ".cdx", patch, ledger);
  auto file = open_cdx_file(before, patch_context);
  if (!file)
    return std::unexpected(file.error());

  nlohmann::json results = nlohmann::json::array();
  std::unordered_set<FormKey> seen;
  std::size_t written = 0;
  for (const auto& key : requested) {
    if (!seen.insert(key).second)
      continue;
    nlohmann::json result{{"cell", key.to_string()}, {"status", "missing"}};
    try {
      const auto summary = fo4::env::describe_cell(env, key);
      if (!summary) {
        result["detail"] = "the cell is not in the loaded load order";
      } else if (!summary->interior && !summary->worldspace) {
        result["detail"] = "the exterior cell has no worldspace; no CDX row can be keyed";
      } else {
        const auto& row_key = summary->interior ? key : *summary->worldspace;
        const auto grid =
            summary->interior || !summary->grid ? 0u : encode_cdx_grid(CdxGrid{summary->grid->x, summary->grid->y});
        auto indexed = find_cdx_rows_in_indexes(options.data_dir, index_order, patch, row_key, grid);
        CdxRows rows{std::move(indexed.rows), {}, std::move(indexed.source), {}};
        const auto own = stamped.find(key);
        if (!summary->interior && summary->grid && own != stamped.end()) {
          const auto mesh_ids =
              parse_xcri_bytes(find_subrecord(*own->second, xcri_signature)->data, own->second->header.form_version)
                  .mesh_ids;
          if (!mesh_ids.empty()) {
            std::erase_if(rows.copied, [](const CdxRow& row) { return cdx_kind(row.key) == k_cdx_kind_exterior_oc; });
            rows.built = build_exterior_oc_cdx_rows(encode_plugin_form_id(row_key, patch_context).value(),
                                                    encode_plugin_form_id(key, patch_context).value(),
                                                    CdxGrid{summary->grid->x, summary->grid->y}, mesh_ids);
            rows.source =
                rows.source.empty() ? std::string("built kind-6 rows") : rows.source + " and built kind-6 rows";
          }
        }
        if (rows.copied.empty() && rows.built.empty()) {
          result["detail"] = "no readable CDX under Data has a row for this cell (" +
                             (indexed.searched.empty() ? std::string("no index was readable") : indexed.searched) +
                             "); its kind and opaque words are unmeasured, so no row was written";
        } else {
          apply_cdx_rows(*file, rows);
          result["status"] = "written";
          result["source"] = rows.source;
          ++written;
        }
      }
    } catch (const std::exception& error) {
      result["detail"] = error.what();
    }
    results.push_back(std::move(result));
  }

  BuiltCdx built;
  built.report = {{"patch", patch_name},
                  {"cellCount", results.size()},
                  {"written", written},
                  {"missing", results.size() - written},
                  {"cells", std::move(results)}};
  if (written == 0)
    return built;
  auto bytes = seal_cdx_file(*file);
  if (!bytes)
    return std::unexpected(bytes.error());
  built.bytes = std::move(*bytes);
  built.report["cdx"] = {{"path", fo4::io::utf8(before.path)}, {"rows", file->rows.size()}};
  ledger.record_cdx(built.bytes, master_names(patch_context), before.bytes, before.masters);
  if (const auto pending = ledger.pending_bytes(); !pending.empty())
    built.report["ledger"] = std::string(reinterpret_cast<const char*>(pending.data()), pending.size());
  return built;
}

}  // namespace fo4::previs

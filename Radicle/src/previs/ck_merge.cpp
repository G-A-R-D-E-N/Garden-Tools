#include "fo4/previs/ck_merge.hpp"

#include "fo4/forms/cell_edit.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/patch.hpp"
#include "fo4/previs/uvd.hpp"

#include <algorithm>
#include <optional>
#include <stdexcept>

namespace fo4::previs {
namespace {

namespace fs = std::filesystem;

struct Generated {
  FormKey cell;
  std::optional<std::vector<std::byte>> pcmb;
  std::optional<std::vector<std::byte>> visi;
  std::optional<XcriRaw> xcri;
  std::vector<std::pair<FormKey, std::uint32_t>> combined;
  std::optional<std::vector<FormKey>> xpri;
  std::optional<FormKey> rvis;
};

std::uint32_t read_u32(std::span<const std::byte> data, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(data[at + i]) << (8 * i);
  return value;
}

std::vector<std::byte> u32_bytes(std::span<const std::uint32_t> values) {
  std::vector<std::byte> out;
  out.reserve(values.size() * 4);
  for (const auto value : values) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFu));
  }
  return out;
}

const Subrecord* find_sub(const Record& record, const char* signature) {
  const auto wanted = Signature::from_string(signature);
  for (const auto& sub : record.subrecords) {
    if (sub.signature == wanted) return &sub;
  }
  return nullptr;
}

std::vector<std::byte> copy_of(const Subrecord& sub) {
  const std::span<const std::byte> data{sub.data};
  return {data.begin(), data.end()};
}

void drop(Record& record, const char* signature) {
  const auto wanted = Signature::from_string(signature);
  for (auto it = record.subrecords.begin(); it != record.subrecords.end();) {
    it = it->signature == wanted ? record.subrecords.erase(it) : it + 1;
  }
}

void put_sub(Record& record, const char* signature, std::vector<std::byte> data) {
  drop(record, signature);
  const auto field = Signature::from_string(signature);
  const auto rank = forms::cell_subrecord_rank(field);
  auto at = record.subrecords.begin();
  while (at != record.subrecords.end() && forms::cell_subrecord_rank(at->signature) <= rank) ++at;
  Subrecord sub;
  sub.signature = field;
  sub.data = std::move(data);
  record.subrecords.insert(at, std::move(sub));
}

bool is_interior(const Record& cell) {
  const auto* data = find_sub(cell, "DATA");
  return data != nullptr && !data->data.empty() && (std::to_integer<std::uint8_t>(data->data[0]) & 1u) != 0;
}

// Reads the generated data with every reference resolved to its owner; the generated file's own records count as the target's.
std::vector<Generated> read_generated(const Plugin& source, const PluginKey& target, CkMergeKind kind,
                                      std::vector<std::string>& warnings) {
  const auto context = plugin_form_id_context(source);
  const auto retarget = [&](const FormKey& key) {
    return key.owner() == source.key ? FormKey{target, key.local()} : key;
  };
  const auto resolve = [&](std::uint32_t raw) {
    return raw == 0 ? FormKey{} : retarget(resolve_plugin_link(RawFormId{raw}, context));
  };
  std::vector<Generated> out;
  visit_records(source, [&](const Record& record) {
    if (record.header.signature != Signature::from_string("CELL")) return;
    Generated cell;
    cell.cell = retarget(record.form_key);
    const auto* pcmb = find_sub(record, "PCMB");
    const auto* xcri = find_sub(record, "XCRI");
    const auto* visi = find_sub(record, "VISI");
    const auto* xpri = find_sub(record, "XPRI");
    const auto* rvis = find_sub(record, "RVIS");
    if (kind == CkMergeKind::precombined) {
      if (pcmb == nullptr && xcri == nullptr) return;
      if (pcmb != nullptr) cell.pcmb = copy_of(*pcmb);
      if (xcri != nullptr) {
        cell.xcri = parse_xcri_bytes(xcri->data, record.header.form_version);
        if (cell.xcri->one_word_refs && !cell.xcri->refs.empty()) {
          warnings.push_back(cell.cell.to_string() + " uses the old XCRI layout and was left alone");
          return;
        }
        for (const auto& [ref, mesh] : cell.xcri->refs) cell.combined.emplace_back(resolve(ref), mesh);
      }
    } else {
      if (visi == nullptr && xpri == nullptr && rvis == nullptr) return;
      if (visi != nullptr) cell.visi = copy_of(*visi);
      if (xpri != nullptr) {
        const std::span<const std::byte> data{xpri->data};
        if (data.size() % 4 != 0) throw std::runtime_error(cell.cell.to_string() + " XPRI is malformed");
        cell.xpri.emplace();
        for (std::size_t at = 0; at < data.size(); at += 4) cell.xpri->push_back(resolve(read_u32(data, at)));
      }
      if (rvis != nullptr) {
        if (rvis->data.size() != 4) throw std::runtime_error(cell.cell.to_string() + " RVIS is malformed");
        cell.rvis = resolve(read_u32(rvis->data, 0));
      }
    }
    out.push_back(std::move(cell));
  });
  return out;
}

std::vector<MasterDescriptor> missing_masters(const Plugin& source, const Plugin& target,
                                              const std::vector<Generated>& cells) {
  const auto source_context = plugin_form_id_context(source);
  auto masters = plugin_form_id_context(target).masters;
  std::vector<MasterDescriptor> added;
  const auto need = [&](const FormKey& key) {
    const auto& owner = key.owner();
    if (owner.empty() || owner == target.key) return;
    const auto same = [&](const MasterDescriptor& master) { return master.key == owner; };
    if (std::any_of(masters.begin(), masters.end(), same) || std::any_of(added.begin(), added.end(), same)) return;
    const auto known = std::find_if(source_context.masters.begin(), source_context.masters.end(), same);
    added.push_back(known != source_context.masters.end()
                        ? *known
                        : MasterDescriptor{owner, owner.looks_light() ? PluginKind::light : PluginKind::full});
  };
  for (const auto& cell : cells) {
    for (const auto& [ref, mesh] : cell.combined) need(ref);
    if (cell.xpri) {
      for (const auto& ref : *cell.xpri) need(ref);
    }
    if (cell.rvis) need(*cell.rvis);
  }
  return added;
}

void apply_precombined(Plugin& target, const Generated& generated, const PluginFormIdContext& context) {
  const auto* before = find_record(target, generated.cell);
  const bool had_xcri = before != nullptr && find_sub(*before, "XCRI") != nullptr;
  raise_cell_form_version(target, generated.cell);
  auto& record = *fo4::detail::find_mutable_record(target, generated.cell);
  drop(record, "PCMB");
  drop(record, "XPRI");
  drop(record, "XCRI");
  if (generated.pcmb) put_sub(record, "PCMB", *generated.pcmb);
  bool has_refs = false;
  if (generated.xcri) {
    XcriRaw raw;
    raw.mesh_ids = generated.xcri->mesh_ids;
    for (const auto& [ref, mesh] : generated.combined) {
      raw.refs.emplace_back(ref.owner().empty() ? 0u : encode_plugin_link(ref, context).value(), mesh);
    }
    has_refs = !raw.refs.empty();
    put_sub(record, "XCRI", write_xcri_bytes(raw));
  } else if (had_xcri && generated.pcmb) {
    put_sub(record, "XCRI", write_xcri_bytes(XcriRaw{}));
  }
  fo4::detail::mark_record_modified(target, record);
  if (has_refs) set_no_previs_flag(target, generated.cell, false);
}

bool apply_previs(Plugin& target, const Generated& generated, const PluginFormIdContext& context,
                  const fs::path& data_dir, std::vector<std::string>& warnings) {
  auto& record = *fo4::detail::find_mutable_record(target, generated.cell);
  const bool interior = is_interior(record);
  const auto name = generated.cell.to_string();
  drop(record, "VISI");
  drop(record, "XPRI");
  auto tome_cell = generated.cell.local().value();
  if (!interior) {
    if (generated.rvis && !generated.rvis->owner().empty()) {
      const std::uint32_t root[] = {encode_plugin_link(*generated.rvis, context).value()};
      put_sub(record, "RVIS", u32_bytes(root));
      tome_cell = generated.rvis->local().value();
    } else if (const auto* kept = find_sub(record, "RVIS"); kept != nullptr && kept->data.size() == 4) {
      tome_cell = resolve_plugin_link(RawFormId{read_u32(kept->data, 0)}, context).local().value();
    } else {
      warnings.push_back(name + " has no RVIS root cell, so its previs data was removed and not replaced");
      fo4::detail::mark_record_modified(target, record);
      return false;
    }
  }
  if (generated.visi) {
    if (fs::is_regular_file(uvd_tome_path(data_dir, target.key.filename(), tome_cell & 0xFFFFFFu))) {
      put_sub(record, "VISI", *generated.visi);
    } else {
      warnings.push_back(name + " has no .uvd file under Vis, so VISI was left out");
    }
  }
  if (generated.xpri) {
    std::vector<std::uint32_t> refs;
    refs.reserve(generated.xpri->size());
    for (const auto& ref : *generated.xpri) {
      refs.push_back(ref.owner().empty() ? 0u : encode_plugin_link(ref, context).value());
    }
    put_sub(record, "XPRI", u32_bytes(refs));
  }
  fo4::detail::mark_record_modified(target, record);
  return true;
}

}  // namespace

std::string_view ck_output_name(CkMergeKind kind) {
  return kind == CkMergeKind::precombined ? "CombinedObjects.esp" : "PreVis.esp";
}

CkMergeResult merge_ck_output(const fs::path& data_dir, const std::string& plugin, CkMergeKind kind) {
  const auto name = io::from_utf8(plugin);
  if (name.empty() || name.has_parent_path() || name.has_root_path()) {
    throw std::invalid_argument("name a plugin file without a path");
  }
  const auto target_path = data_dir / name;
  const auto source_path = data_dir / ck_output_name(kind);
  if (!fs::is_regular_file(target_path)) throw std::invalid_argument("the plugin is not in Data: " + plugin);
  if (!fs::is_regular_file(source_path)) {
    throw std::invalid_argument(std::string(ck_output_name(kind)) + " is not in Data; run the Creation Kit job first");
  }
  if (fs::equivalent(target_path, source_path)) throw std::invalid_argument("name the plugin to merge into");

  auto source = read_plugin_file(source_path);
  auto target = read_plugin_file(target_path);
  assign_record_form_keys(source);
  assign_record_form_keys(target);
  fo4::detail::require_plugin_decodable(source, "merge");
  fo4::detail::require_plugin_decodable(target, "merge");

  CkMergeResult result;
  auto cells = read_generated(source, target.key, kind, result.warnings);
  const auto wanted = cells.size();
  std::erase_if(cells, [&](const Generated& cell) {
    const auto* record = find_record(target, cell.cell);
    return record == nullptr || record->header.signature != Signature::from_string("CELL");
  });
  result.skipped = wanted - cells.size();
  if (result.skipped != 0) {
    result.warnings.push_back(std::to_string(result.skipped) + " cells are not in " + plugin + " and were skipped");
  }
  if (cells.empty()) return result;

  const auto added = missing_masters(source, target, cells);
  if (!added.empty()) {
    auto masters = plugin_form_id_context(target).masters;
    for (const auto& master : added) {
      masters.push_back(master);
      result.added_masters.emplace_back(master.key.filename());
    }
    target = remap_plugin_masters(std::move(target), std::move(masters));
    result.warnings.push_back("masters were added at the end; sort the plugin's masters before release");
  }

  const auto context = plugin_form_id_context(target);
  for (const auto& cell : cells) {
    if (kind == CkMergeKind::precombined) {
      apply_precombined(target, cell, context);
      ++result.cells;
    } else if (apply_previs(target, cell, context, data_dir, result.warnings)) {
      ++result.cells;
    }
  }
  io::write_file_atomic(target_path, write_plugin(target, target_path));
  return result;
}

}  // namespace fo4::previs

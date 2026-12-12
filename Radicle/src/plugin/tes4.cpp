#include "fo4/plugin_core/reader.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin/loose_plugins.hpp"
#include "fo4/plugin/master_kinds.hpp"
#include "fo4/plugin/load_order.hpp"
#include "fo4/plugin/master_usage.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/plugin/strip_masters.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin/onam.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <set>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

std::string read_zstring(std::span<const std::byte> data) {
  if (data.empty()) {
    return {};
  }
  const auto* chars = reinterpret_cast<const char*>(data.data());
  std::size_t n = data.size();
  if (chars[n - 1] == '\0') {
    --n;
  }
  return std::string{chars, n};
}

std::uint64_t read_u64_le(std::span<const std::byte> data) {
  if (data.size() < 8) {
    return 0;
  }
  std::uint64_t value = 0;
  std::memcpy(&value, data.data(), 8);
  return value;
}

std::uint32_t read_u32_le(std::span<const std::byte> data) {
  if (data.size() < 4) {
    return 0;
  }
  std::uint32_t value = 0;
  std::memcpy(&value, data.data(), 4);
  return value;
}

MasterReference named_master(const std::string& name) {
  MasterReference master;
  master.key = PluginKey::from_filename(text::windows1252_to_utf8(name));
  master.kind = master.key.looks_light() ? PluginKind::light : PluginKind::full;
  return master;
}

}

PluginHeader parse_tes4_header(const Record& tes4) {
  PluginHeader header;
  header.tes4_flags = tes4.header.flags;
  header.form_version = tes4.header.form_version;

  std::optional<std::string> pending_master;
  for (const auto& sub : tes4.subrecords) {
    if (sub.signature == sig_hedr) {
      if (sub.data.size() >= 12) {
        binary::Cursor cursor{sub.data};
        header.version = cursor.read_f32();
        header.record_count = cursor.read_u32();
        header.next_form_id = cursor.read_u32();
      }
    } else if (sub.signature == sig_cnam) {
      header.author = read_zstring(sub.data);
    } else if (sub.signature == sig_snam) {
      header.description = read_zstring(sub.data);
    } else if (sub.signature == sig_mast) {
      if (pending_master) header.masters.push_back(named_master(*pending_master));
      pending_master = read_zstring(sub.data);
    } else if (sub.signature == sig_data) {
      MasterReference master;
      if (pending_master) {
        master = named_master(*pending_master);
        pending_master.reset();
      }
      master.data_bytes.assign(sub.data.begin(), sub.data.end());
      master.data_size = read_u64_le(sub.data);
      header.masters.push_back(std::move(master));
    } else if (sub.signature == sig_onam) {
      const std::span<const std::byte> onam = sub.data;
      for (std::size_t i = 0; i + 4 <= onam.size(); i += 4) {
        header.overrides.push_back(RawFormId{read_u32_le(onam.subspan(i, 4))});
      }
    } else if (sub.signature == sig_intv) {
      header.intv = read_u32_le(sub.data);
    } else if (sub.signature == sig_incc) {
      header.incc = read_u32_le(sub.data);
    } else if (sub.signature == sig("SCRN")) {
      header.screenshot = std::vector<std::byte>{sub.data.begin(), sub.data.end()};
    }
  }

  if (pending_master) header.masters.push_back(named_master(*pending_master));
  return header;
}

}

namespace fo4 {

void LoosePlugins::replace(std::string_view name, std::shared_ptr<Plugin> plugin) {
  if (!plugin) throw std::invalid_argument("plugin is required");
  const auto key = std::string(name);
  indexes_.erase(key);
  loose_.insert_or_assign(key, std::move(plugin));
}

void LoosePlugins::release(std::string_view name) {
  const auto key = std::string(name);
  indexes_.erase(key);
  loose_.erase(key);
}

void LoosePlugins::set_editable(std::string_view name, std::shared_ptr<Plugin> plugin) {
  const auto key = std::string(name);
  if (plugin) editable_.insert_or_assign(key, std::move(plugin));
  else editable_.erase(key);
}

std::shared_ptr<Plugin> LoosePlugins::get(std::string_view name) const {
  const auto it = loose_.find(std::string(name));
  return it == loose_.end() ? nullptr : it->second;
}

std::shared_ptr<const RecordIndex> LoosePlugins::index(std::string_view name) {
  const auto key = std::string(name);
  const auto plugin = loose_.find(key);
  if (plugin == loose_.end()) return nullptr;
  auto replacement = std::make_shared<IndexedPlugin>(*plugin->second);
  auto result = std::shared_ptr<const RecordIndex>(replacement, &replacement->index);
  indexes_.insert_or_assign(key, std::move(replacement));
  return result;
}

bool LoosePlugins::has_index(std::string_view name) const {
  return indexes_.contains(std::string(name));
}

}

namespace fo4 {

void stamp_master_kinds_from_files(
    Plugin& plugin,
    std::span<const std::filesystem::path> master_paths) {
  std::vector<MasterDescriptor> known;
  known.reserve(master_paths.size());

  for (const auto& path : master_paths) {
    try {
      const auto master = read_plugin_file(path);
      if (master.key.empty()) {
        continue;
      }
      known.push_back({
          master.key,
          classify_plugin_kind(master.header.tes4_flags, master.key),
      });
    } catch (const std::exception&) {

    }
  }

  apply_master_kinds(plugin, known);
}

}

namespace fo4 {

RuntimeFormIdContext build_runtime_form_id_context(
    std::span<const Plugin* const> load_order) {
  RuntimeFormIdContext context;
  context.full_plugins.reserve(load_order.size());
  context.light_plugins.reserve(load_order.size());
  std::set<PluginKey> seen;

  for (const auto* plugin : load_order) {
    if (plugin == nullptr || plugin->key.empty()) {
      continue;
    }
    if (!seen.insert(plugin->key).second) {
      throw FormIdError("duplicate plugin in runtime load order: " +
                        std::string{plugin->key.filename()});
    }

    MasterDescriptor descriptor{
        plugin->key,
        classify_plugin_kind(plugin->header.tes4_flags, plugin->key),
    };
    if (descriptor.kind == PluginKind::light) {
      if (context.light_plugins.size() >= 0x1000u) {
        throw FormIdError(
            "runtime light-plugin table exceeds 4096 FE slots (0x000-0xFFF)");
      }
      context.light_plugins.push_back(std::move(descriptor));
    } else {
      if (context.full_plugins.size() >= 0xFEu) {
        throw FormIdError(
            "runtime full-plugin table exceeds 254 compile indexes (0x00-0xFD); 0xFE and 0xFF are reserved");
      }
      context.full_plugins.push_back(std::move(descriptor));
    }
  }

  return context;
}

}

namespace fo4 {

MasterUsage scan_master_usage(const Plugin& plugin) {
  const auto& masters = plugin.header.masters;
  MasterUsage usage;
  usage.references.assign(masters.size(), 0);

  visit_records(plugin, [&](const Record& record) {
    if (record.header.signature == sig_tes4) return;
    if (record.undecodable) ++usage.undecodable_records;
    for (std::size_t i = 0; i < masters.size(); ++i) {
      if (record.form_key.owner() == masters[i].key) ++usage.references[i];
    }
  });

  const auto links = collect_form_links_detailed(plugin);
  usage.records_with_incomplete_vmad = links.records_with_incomplete_vmad;
  usage.unclaimed_link_payloads = links.unclaimed_link_payloads.size();
  for (const auto& hit : links.links) {
    const auto index = hit.raw.index_byte();
    if (!hit.raw.is_null() && index < masters.size()) ++usage.references[index];
  }
  return usage;
}

std::vector<MasterDescriptor> used_masters(const Plugin& plugin, const MasterUsage& usage) {
  std::vector<MasterDescriptor> kept;
  for (std::size_t i = 0; i < plugin.header.masters.size(); ++i) {
    if (!usage.complete() || usage.references[i] != 0) {
      kept.push_back({plugin.header.masters[i].key, plugin.header.masters[i].kind});
    }
  }
  return kept;
}

}

namespace fo4 {
namespace {

std::string usage_refusal(const MasterUsage& usage) {
  std::string reason;
  if (usage.records_with_incomplete_vmad != 0) {
    reason += std::to_string(usage.records_with_incomplete_vmad) + " record(s) carry VMAD data Radicle cannot fully scan";
  }
  if (usage.undecodable_records != 0) {
    if (!reason.empty()) reason += "; ";
    reason += std::to_string(usage.undecodable_records) + " undecodable record(s) cannot be scanned";
  }
  return reason + "; nothing was written";
}

bool names_stripped_master(const CtdaCondition& condition, const PluginFormIdContext& context,
                           const std::set<PluginKey>& strip) {
  const Subrecord sub{sig_ctda, serialize_ctda_condition(condition)};
  for (const auto offset : ctda_formid_offsets(sub)) {
    if (offset + 4 > sub.data.size()) continue;
    const auto raw = binary::raw::read_u32(sub.data, offset);
    if (raw == 0) continue;
    try {
      if (strip.contains(resolve_plugin_form_id(RawFormId{raw}, context).owner())) return true;
    } catch (const FormIdError&) {
    }
  }
  return false;
}

}

std::expected<StripMastersReport, StripMastersError> strip_masters_clean(
    const std::filesystem::path& source,
    const std::set<PluginKey>& strip,
    const std::optional<std::filesystem::path>& output) {
  try {
    auto plugin = read_plugin_file(source);
    const auto original = plugin.header.masters;
    StripMastersReport report;
    for (const auto& master : original) {
      if (strip.contains(master.key)) report.targets.emplace_back(master.key.filename());
    }

    std::optional<StripMastersError> failure;
    const auto context = plugin_form_id_context(plugin);
    const auto cobj = Signature::from_string("COBJ");
    visit_records(plugin, [&](Record& record) {
      if (failure || record.header.signature != cobj || record.undecodable) return;
      const auto read = schema::read_root_conditions(record);
      if (!read.ok) {
        failure = StripMastersError{"ConditionReadFailed",
                                    "COBJ conditions could not be read losslessly: " + record.form_key.to_string()};
        return;
      }
      std::vector<CtdaCondition> kept;
      for (const auto& condition : read.conditions) {
        if (!names_stripped_master(condition, context, strip)) kept.push_back(condition);
      }
      if (kept.size() == read.conditions.size()) return;
      const auto window = schema::root_condition_window(record);
      const auto written = write_ctda_conditions_in(record, window.begin, window.end, kept, window.insert_anchor);
      if (written != CtdaScopeWrite::replaced) {
        failure = StripMastersError{"ConditionWriteFailed",
                                    "COBJ conditions could not be rewritten: " + record.form_key.to_string()};
        return;
      }
      report.dropped_conditions += read.conditions.size() - kept.size();
      ++report.touched_records;
      record.original_range.clear();
      record.header.data_size = 0;
      record.uncompressed_size = 0;
    });
    if (failure) return std::unexpected(*failure);
    if (report.dropped_conditions != 0) plugin.original_range.clear();

    const auto usage = scan_master_usage(plugin);
    if (!usage.complete()) return std::unexpected(StripMastersError{"MasterUsageIncomplete", usage_refusal(usage)});
    const auto used = used_masters(plugin, usage);

    std::vector<MasterDescriptor> kept;
    for (const auto& master : original) {
      const bool targeted = strip.contains(master.key);
      const bool in_use = std::any_of(used.begin(), used.end(), [&](const auto& item) { return item.key == master.key; });
      if (targeted && !in_use) {
        report.removed.emplace_back(master.key.filename());
        continue;
      }
      if (targeted) report.survivors.emplace_back(master.key.filename());
      kept.push_back({master.key, master.kind});
    }

    const bool nothing_to_do = report.removed.empty() && report.dropped_conditions == 0;
    if (!output || nothing_to_do) {
      for (const auto& master : plugin.header.masters) report.masters_after.emplace_back(master.key.filename());
      return report;
    }

    if (!report.removed.empty()) plugin = remap_plugin_masters(std::move(plugin), std::move(kept));
    const auto bytes = write_plugin(plugin, *output);
    io::write_file_atomic(*output, bytes);
    for (const auto& master : plugin.header.masters) report.masters_after.emplace_back(master.key.filename());
    report.written = true;
    return report;
  } catch (const std::exception& error) {
    return std::unexpected(StripMastersError{"StripMastersFailed", error.what()});
  }
}

}

namespace fo4 {
namespace {

std::uint64_t structure_fingerprint(const Plugin& plugin) {
  const auto group_count = collect_groups(plugin).size();
  const auto record_count = collect_records(plugin).size();
  return (static_cast<std::uint64_t>(group_count) << 32) |
         static_cast<std::uint64_t>(record_count);
}

bool same_tes4(const Record& a, const Record& b) {
  const auto& x = a.header;
  const auto& y = b.header;
  return x.signature == y.signature && x.data_size == y.data_size &&
         x.flags.value() == y.flags.value() && x.form_id.value() == y.form_id.value() &&
         x.timestamp == y.timestamp && x.version_control == y.version_control &&
         x.form_version == y.form_version && x.vc_version == y.vc_version &&
         a.compressed == b.compressed && a.undecodable == b.undecodable &&
         a.uncompressed_size == b.uncompressed_size &&
         std::ranges::equal(a.subrecords, b.subrecords, [](const Subrecord& left, const Subrecord& right) {
           return left.signature == right.signature && left.data == right.data &&
                  left.extended_size == right.extended_size;
         });
}

bool original_structure_is_intact(const Plugin& plugin) {
  if (plugin.original_structure_fingerprint == 0 ||
      structure_fingerprint(plugin) != plugin.original_structure_fingerprint) {
    return false;
  }
  return std::ranges::all_of(collect_records(plugin),
                             [&](const Record* record) {
                               return !record->original_range.empty() ||
                                      (record == &plugin.tes4 && tes4_matches_hedr_repair(plugin));
                             });
}

bool participates_in_fo4_onam(Signature signature) {
  return signature == Signature::from_string("NAVM") ||
         signature == Signature::from_string("LAND") ||
         signature == Signature::from_string("REFR") ||
         signature == Signature::from_string("PGRE") ||
         signature == Signature::from_string("PMIS") ||
         signature == Signature::from_string("ACHR") ||
         signature == Signature::from_string("PARW") ||
         signature == Signature::from_string("PBEA") ||
         signature == Signature::from_string("PFLA") ||
         signature == Signature::from_string("PCON") ||
         signature == Signature::from_string("PBAR") ||
         signature == Signature::from_string("PHZD") ||
         signature == Signature::from_string("SCEN") ||
         signature == Signature::from_string("DLBR") ||
         signature == Signature::from_string("DIAL") ||
         signature == Signature::from_string("INFO");
}

void collect_onam_overrides(const Plugin& plugin,
                            const Group& group,
                            std::vector<RawFormId>& result) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (record->header.flags.is_persistent() ||
          !participates_in_fo4_onam(record->header.signature)) {
        continue;
      }
      if (record->form_key.owner().empty() || record->form_key.owner() == plugin.key) continue;
      result.push_back(record->header.form_id);
      continue;
    }
    collect_onam_overrides(plugin, std::get<Group>(child), result);
  }
}

Subrecord make_onam(std::span<const RawFormId> form_ids) {
  Subrecord result;
  result.signature = sig_onam;
  result.data.resize(form_ids.size() * sizeof(std::uint32_t));
  for (std::size_t index = 0; index < form_ids.size(); ++index) {
    const auto raw = form_ids[index].value();
    std::memcpy(result.data.data() + index * sizeof(raw), &raw, sizeof(raw));
  }
  return result;
}

}

bool tes4_matches_hedr_repair(const Plugin& plugin) {
  return plugin.tes4_after_hedr_repair && same_tes4(plugin.tes4, *plugin.tes4_after_hedr_repair);
}

void rebuild_tes4_onam(Plugin& plugin, bool preserve_intact_structure) {
  if (preserve_intact_structure && original_structure_is_intact(plugin)) return;
  assign_record_form_keys(plugin);

  std::vector<RawFormId> overrides;
  for (const auto& group : plugin.groups) {
    collect_onam_overrides(plugin, group, overrides);
  }

  std::ranges::sort(overrides);
  overrides.erase(std::unique(overrides.begin(), overrides.end()), overrides.end());

  auto stored = plugin.header.overrides;
  std::ranges::sort(stored);
  stored.erase(std::unique(stored.begin(), stored.end()), stored.end());
  if (overrides == stored) return;

  std::vector<Subrecord> subrecords;
  subrecords.reserve(plugin.tes4.subrecords.size() + (overrides.empty() ? 0u : 1u));

  std::size_t insert_at = 0;
  for (const auto& subrecord : plugin.tes4.subrecords) {
    if (subrecord.signature == sig_onam) continue;
    subrecords.push_back(subrecord);
    if (subrecord.signature == sig_mast || subrecord.signature == sig_data) {
      insert_at = subrecords.size();
    }
  }

  if (!overrides.empty()) {
    subrecords.insert(subrecords.begin() + static_cast<std::ptrdiff_t>(insert_at),
                      make_onam(overrides));
  }

  plugin.tes4.subrecords = std::move(subrecords);
  plugin.tes4.original_range.clear();
  plugin.original_range.clear();
  plugin.header.overrides = overrides;
}

}

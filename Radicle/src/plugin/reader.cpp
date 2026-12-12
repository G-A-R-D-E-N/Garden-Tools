#include "fo4/plugin_core/reader.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/binary/zlib_bound.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/placement.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin/exterior_cell.hpp"
#include "fo4/binary/raw.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <zlib.h>

namespace fo4 {
namespace {

constexpr std::uint64_t k_max_record_uncompressed_bytes = std::uint64_t{1} << 30;
constexpr std::size_t k_max_group_depth = 16;

using OwnedBytes = std::shared_ptr<const std::vector<std::byte>>;

std::vector<std::byte> inflate_record_payload(std::span<const std::byte> compressed,
                                              std::uint32_t uncompressed_size,
                                              std::size_t offset) {
  if (compressed.empty()) {
    throw parse_error(offset, "compressed record carries no zlib stream");
  }
  if (uncompressed_size > static_cast<std::uint64_t>(compressed.size()) * binary::k_zlib_max_expansion +
                              binary::k_zlib_slack_bytes) {
    throw parse_error(offset, "compressed record uncompressed size exceeds zlib expansion bound");
  }
  if (uncompressed_size > k_max_record_uncompressed_bytes) {
    throw parse_error(offset, "compressed record uncompressed size exceeds the " +
                                  std::to_string(k_max_record_uncompressed_bytes) +
                                  " byte limit");
  }

  std::vector<std::byte> out(uncompressed_size == 0 ? 1 : uncompressed_size);
  auto try_inflate = [&](int window_bits) -> std::optional<std::size_t> {
    z_stream stream{};
    if (inflateInit2(&stream, window_bits) != Z_OK) {
      return std::nullopt;
    }
    stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(compressed.data()));
    stream.avail_in = static_cast<uInt>(compressed.size());
    stream.next_out = reinterpret_cast<Bytef*>(out.data());
    stream.avail_out = static_cast<uInt>(out.size());
    const int rc = inflate(&stream, Z_FINISH);
    const auto produced = static_cast<std::size_t>(stream.total_out);
    const auto consumed = static_cast<std::size_t>(stream.total_in);
    inflateEnd(&stream);
    if (rc != Z_STREAM_END || consumed != compressed.size() || produced != uncompressed_size) {
      return std::nullopt;
    }
    return produced;
  };

  if (auto produced = try_inflate(MAX_WBITS)) {
    out.resize(*produced);
    return out;
  }
  throw parse_error(offset, "zlib inflate failed for compressed record");
}

RecordHeader read_record_header(binary::Cursor& cursor) {
  RecordHeader header;
  header.signature = cursor.read_signature();
  header.data_size = cursor.read_u32();
  header.flags = RecordFlags{cursor.read_u32()};
  header.form_id = RawFormId{cursor.read_u32()};
  header.timestamp = cursor.read_u16();
  header.version_control = cursor.read_u16();
  header.form_version = cursor.read_u16();
  header.vc_version = cursor.read_u16();
  return header;
}

GroupHeader read_group_header(binary::Cursor& cursor) {
  GroupHeader header;
  header.signature = cursor.read_signature();
  header.group_size = cursor.read_u32();
  const auto label = cursor.read_bytes(4);
  std::copy(label.begin(), label.end(), header.label.begin());
  header.group_type = cursor.read_i32();
  header.timestamp = cursor.read_u16();
  header.version_control = cursor.read_u16();
  header.form_version = cursor.read_u16();
  header.unknown = cursor.read_u16();
  return header;
}

template <class Visit>
void walk_subrecords(std::span<const std::byte> payload, std::size_t base_offset, Visit&& visit) {
  binary::Cursor cursor{payload, base_offset};
  std::optional<std::uint32_t> extended_size;
  while (!cursor.at_end()) {
    if (cursor.remaining() < k_subrecord_header_size) {
      throw parse_error(cursor.absolute_offset(), "truncated subrecord header");
    }
    const auto signature = cursor.read_signature();
    const auto stored_size = cursor.read_u16();
    std::uint32_t size = stored_size;
    bool extended = false;
    if (extended_size) {
      size = *extended_size;
      extended = true;
      extended_size.reset();
    }
    if (size > cursor.remaining()) {
      throw parse_error(cursor.absolute_offset(),
                        "subrecord " + signature.to_string() + " overruns payload");
    }
    const auto data = cursor.read_bytes(size);
    if (signature == sig_xxxx) {
      if (data.size() != 4) {
        throw parse_error(cursor.absolute_offset() - data.size(),
                          "XXXX subrecord must contain a uint32 size");
      }
      binary::Cursor size_cursor{data, cursor.absolute_offset() - 4};
      extended_size = size_cursor.read_u32();
    }
    visit(signature, data, extended);
  }
  if (extended_size) {
    throw parse_error(base_offset + payload.size(), "XXXX without a following subrecord");
  }
}

void validate_subrecords(std::span<const std::byte> payload, std::size_t base_offset) {
  walk_subrecords(payload, base_offset,
                  [](Signature, std::span<const std::byte>, bool) {});
}

std::vector<Subrecord> parse_subrecords(std::span<const std::byte> payload,
                                        std::size_t base_offset) {
  std::vector<Subrecord> subrecords;
  walk_subrecords(payload, base_offset,
                  [&subrecords](Signature signature, std::span<const std::byte> data,
                                bool extended) {
                    subrecords.push_back(Subrecord{
                        signature, std::vector<std::byte>(data.begin(), data.end()), extended});
                  });
  return subrecords;
}

std::span<const std::byte> compressed_body(std::span<const std::byte> payload,
                                           std::size_t start_abs,
                                           std::uint32_t& uncompressed_size) {
  if (payload.size() < 4) {
    throw parse_error(start_abs, "compressed record is missing uncompressed size");
  }
  binary::Cursor payload_cursor{payload, start_abs + k_record_header_size};
  uncompressed_size = payload_cursor.read_u32();
  return payload_cursor.read_bytes(payload.size() - 4);
}

Record read_record(binary::Cursor& cursor, const OwnedBytes& owner) {
  const auto start = cursor.position();
  const auto start_abs = cursor.absolute_offset();
  Record record;
  record.header = read_record_header(cursor);
  if (record.header.data_size > cursor.remaining()) {
    throw parse_error(start_abs, "record " + record.header.signature.to_string() +
                                     " overruns file");
  }
  const auto payload = cursor.read_bytes(record.header.data_size);
  record.original_range = OriginalByteRange{owner.get(), start, cursor.position() - start};
  record.compressed = record.header.flags.is_compressed();
  const auto payload_start = start_abs + k_record_header_size;
  const bool tes4 = record.header.signature == sig_tes4;
  if (!record.compressed) {
    if (tes4) {
      record.subrecords = parse_subrecords(payload, payload_start);
    } else {
      validate_subrecords(payload, payload_start);
      record.subrecords = SubrecordList{owner, start, payload.size(), false};
    }
    return record;
  }
  const auto compressed = compressed_body(payload, start_abs, record.uncompressed_size);
  if (tes4) {
    record.subrecords = parse_subrecords(
        inflate_record_payload(compressed, record.uncompressed_size, start_abs), payload_start);
    return record;
  }
  try {
    validate_subrecords(inflate_record_payload(compressed, record.uncompressed_size, start_abs),
                        payload_start);
    record.subrecords = SubrecordList{owner, start, payload.size(), true};
  } catch (const parse_error&) {
    record.undecodable = true;
  }
  return record;
}

Group read_group(binary::Cursor& cursor, const OwnedBytes& owner, std::size_t depth = 1);

GroupChild read_child(binary::Cursor& cursor, const OwnedBytes& owner, std::size_t depth) {
  if (cursor.remaining() < 4) {
    throw parse_error(cursor.absolute_offset(), "truncated group child");
  }
  const auto sig = Signature{
      static_cast<char>(std::to_integer<std::uint8_t>(cursor.peek(4)[0])),
      static_cast<char>(std::to_integer<std::uint8_t>(cursor.peek(4)[1])),
      static_cast<char>(std::to_integer<std::uint8_t>(cursor.peek(4)[2])),
      static_cast<char>(std::to_integer<std::uint8_t>(cursor.peek(4)[3])),
  };
  if (sig == sig_grup) {
    return read_group(cursor, owner, depth + 1);
  }
  return read_record(cursor, owner);
}

Group read_group(binary::Cursor& cursor, const OwnedBytes& owner, std::size_t depth) {
  if (depth > k_max_group_depth) {
    throw parse_error(cursor.absolute_offset(), "GRUP nesting exceeds depth limit");
  }
  const auto start = cursor.position();
  const auto start_abs = cursor.absolute_offset();
  Group group;
  group.header = read_group_header(cursor);
  if (group.header.signature != sig_grup) {
    throw parse_error(start_abs, "expected GRUP");
  }
  if (group.header.group_size < k_group_header_size) {
    throw parse_error(start_abs, "GRUP size smaller than header");
  }
  const auto end = start + group.header.group_size;
  if (end > cursor.size()) {
    throw parse_error(start_abs, "GRUP overruns file");
  }
  while (cursor.position() < end) {
    group.children.push_back(read_child(cursor, owner, depth));
  }
  if (cursor.position() != end) {
    throw parse_error(start_abs, "GRUP children did not consume the declared size");
  }
  return group;
}

void collect_records_in_group(const Group& group, std::vector<const Record*>& out) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      out.push_back(record);
    } else {
      collect_records_in_group(std::get<Group>(child), out);
    }
  }
}

void collect_groups_in_group(const Group& group, std::vector<const Group*>& out) {
  out.push_back(&group);
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<Group>(&child)) {
      collect_groups_in_group(*nested, out);
    }
  }
}

template <class Match>
const Record* find_first_in_group(const Group& group, const Match& match) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<Record>(&child)) {
      if (match(*record)) {
        return record;
      }
    } else if (const auto* found = find_first_in_group(std::get<Group>(child), match)) {
      return found;
    }
  }
  return nullptr;
}

template <class Match>
const Record* find_first_record(const Plugin& plugin, const Match& match) {
  if (match(plugin.tes4)) {
    return &plugin.tes4;
  }
  for (const auto& group : plugin.groups) {
    if (const auto* found = find_first_in_group(group, match)) {
      return found;
    }
  }
  return nullptr;
}

Plugin read_plugin_from_owned_bytes(
    std::shared_ptr<const std::vector<std::byte>> original_data,
    std::filesystem::path path) {
  const auto& bytes = *original_data;
  if (bytes.size() < k_record_header_size) {
    throw parse_error(0, "file too small to contain a TES4 header");
  }
  Plugin plugin;
  plugin.path = std::move(path);
  plugin.original_data = std::move(original_data);
  plugin.original_range = OriginalByteRange{&bytes, 0, bytes.size()};
  if (!plugin.path.empty()) {
    plugin.key = PluginKey::from_filename(io::utf8(plugin.path.filename()));
  }
  binary::Cursor cursor{bytes};
  plugin.tes4 = read_record(cursor, plugin.original_data);
  if (plugin.tes4.header.signature != sig_tes4) {
    throw parse_error(0, "first record is not TES4");
  }
  plugin.header = parse_tes4_header(plugin.tes4);
  while (!cursor.at_end()) {
    plugin.groups.push_back(read_group(cursor, plugin.original_data));
  }
  assign_record_form_keys(plugin);
  const auto group_count = collect_groups(plugin).size();
  const auto record_count = collect_records(plugin).size();
  plugin.original_structure_fingerprint =
      (static_cast<std::uint64_t>(group_count) << 32) |
      static_cast<std::uint64_t>(record_count);
  return plugin;
}

std::span<const std::byte> original_bytes_for_range(
    const Plugin& plugin, OriginalByteRange range) {
  if (range.empty()) {
    return {};
  }
  if (!plugin.original_data) {
    return {};
  }
  if (range.owner != plugin.original_data.get()) {
    throw std::logic_error("original byte range belongs to a different plugin backing store");
  }
  const auto& original_data = *plugin.original_data;
  if (range.offset > original_data.size() ||
      range.size > original_data.size() - range.offset) {
    throw std::out_of_range("original byte range exceeds plugin backing storage");
  }
  return std::span<const std::byte>{original_data}.subspan(range.offset, range.size);
}

}

std::vector<Subrecord>& SubrecordList::materialize() const {
  if (auto* items = items_.load()) return *items;
  auto* fresh = new std::vector<Subrecord>(decode());
  std::vector<Subrecord>* expected = nullptr;
  if (items_.compare_exchange_strong(expected, fresh)) return *fresh;
  delete fresh;
  return *expected;
}

std::vector<Subrecord> SubrecordList::decode() const {
  if (!source_) return {};
  const auto payload = std::span<const std::byte>{*source_}.subspan(
      record_offset_ + k_record_header_size, data_size_);
  const auto payload_start = record_offset_ + k_record_header_size;
  if (!compressed_) return parse_subrecords(payload, payload_start);
  std::uint32_t uncompressed_size = 0;
  const auto compressed = compressed_body(payload, record_offset_, uncompressed_size);
  return parse_subrecords(inflate_record_payload(compressed, uncompressed_size, record_offset_),
                          payload_start);
}

std::optional<std::vector<std::byte>> SubrecordList::first_nonempty_data(
    Signature signature) const {
  if (auto* items = items_.load()) {
    for (const auto& sub : *items) {
      if (sub.signature == signature && !sub.data.empty()) return sub.data;
    }
    return std::nullopt;
  }
  if (!source_) return std::nullopt;
  const auto payload_start = record_offset_ + k_record_header_size;
  auto payload = std::span<const std::byte>{*source_}.subspan(payload_start, data_size_);
  std::vector<std::byte> inflated;
  if (compressed_) {
    std::uint32_t uncompressed_size = 0;
    const auto compressed = compressed_body(payload, record_offset_, uncompressed_size);
    inflated = inflate_record_payload(compressed, uncompressed_size, record_offset_);
    payload = inflated;
  }
  std::optional<std::vector<std::byte>> found;
  walk_subrecords(payload, payload_start,
                  [&](Signature sub_signature, std::span<const std::byte> data, bool) {
                    if (found || sub_signature != signature || data.empty()) return;
                    found.emplace(data.begin(), data.end());
                  });
  return found;
}

bool SubrecordList::release() {
  if (!source_ || mutated_.load(std::memory_order_relaxed)) return false;
  auto* items = items_.exchange(nullptr);
  delete items;
  return items != nullptr;
}

void SubrecordList::own_record_bytes() {
  if (!source_) return;
  if (items_.load() != nullptr) {
    source_.reset();
    return;
  }
  const auto size = k_record_header_size + data_size_;
  const auto begin = source_->begin() + static_cast<std::ptrdiff_t>(record_offset_);
  source_ = std::make_shared<const std::vector<std::byte>>(
      begin, begin + static_cast<std::ptrdiff_t>(size));
  record_offset_ = 0;
}

Plugin read_plugin_file(const std::filesystem::path& path) {
  std::ifstream in{path, std::ios::binary};
  if (!in) {
    throw parse_error(0, "unable to open " + io::utf8(path));
  }
  in.seekg(0, std::ios::end);
  const auto size = static_cast<std::size_t>(in.tellg());
  in.seekg(0, std::ios::beg);
  auto bytes = std::make_shared<std::vector<std::byte>>(size);
  if (size > 0) {
    in.read(reinterpret_cast<char*>(bytes->data()), static_cast<std::streamsize>(size));
    if (!in) {
      throw parse_error(0, "unable to read " + io::utf8(path));
    }
  }
  return read_plugin_from_owned_bytes(std::move(bytes), path);
}

Plugin read_plugin(std::span<const std::byte> bytes, std::filesystem::path path) {
  auto owned = std::make_shared<const std::vector<std::byte>>(bytes.begin(), bytes.end());
  return read_plugin_from_owned_bytes(std::move(owned), std::move(path));
}

std::span<const std::byte> plugin_original_bytes(const Plugin& plugin) {
  if (!plugin.original_data) {
    return {};
  }
  return original_bytes_for_range(plugin, plugin.original_range);
}

std::span<const std::byte> record_original_bytes(const Plugin& plugin,
                                                 const Record& record) {
  if (!plugin.original_data) {
    return {};
  }
  return original_bytes_for_range(plugin, record.original_range);
}

std::vector<const Record*> collect_records(const Plugin& plugin) {
  std::vector<const Record*> out;
  out.push_back(&plugin.tes4);
  for (const auto& group : plugin.groups) {
    collect_records_in_group(group, out);
  }
  return out;
}

std::vector<const Record*> collect_first_records(const Plugin& plugin) {
  std::vector<const Record*> out;
  std::set<FormKey> seen;
  for (const auto* record : collect_records(plugin)) {
    if (record->header.signature == sig_tes4 || seen.insert(record->form_key).second) {
      out.push_back(record);
    }
  }
  return out;
}

std::vector<const Group*> collect_groups(const Plugin& plugin) {
  std::vector<const Group*> out;
  for (const auto& group : plugin.groups) {
    collect_groups_in_group(group, out);
  }
  return out;
}

const Record* find_record(const Plugin& plugin, RawFormId form_id) {
  return find_first_record(plugin, [form_id](const Record& record) {
    return record.header.form_id == form_id && record.header.signature != sig_tes4;
  });
}

const Record* find_record(const Plugin& plugin, const FormKey& form_key) {
  return find_first_record(plugin, [&form_key](const Record& record) {
    return record.form_key.local() == form_key.local() && record.form_key == form_key &&
           record.header.signature != sig_tes4;
  });
}

RecordIndex::RecordIndex(const Plugin& plugin) : plugin_(&plugin) {
  visit_records(plugin, [this](const Record& record) {
    if (record.header.signature != sig_tes4) {
      records_.try_emplace(record.form_key, &record);
    }
  });
}

const Record* RecordIndex::find(const FormKey& form_key) const {
  const auto found = records_.find(form_key);
  return found == records_.end() ? nullptr : found->second;
}

PluginFormIdContext plugin_form_id_context(const Plugin& plugin) {
  PluginFormIdContext context;
  context.current_plugin = plugin.key;
  context.current_kind = classify_plugin_kind(plugin.header.tes4_flags, plugin.key);
  context.masters.reserve(plugin.header.masters.size());
  for (const auto& master : plugin.header.masters) {
    context.masters.push_back(MasterDescriptor{master.key, master.kind});
  }
  return context;
}

void apply_master_kinds(Plugin& plugin, std::span<const MasterDescriptor> known) {
  for (auto& master : plugin.header.masters) {
    for (const auto& desc : known) {
      if (master.key == desc.key) {
        master.kind = desc.kind;
        break;
      }
    }
  }
}

void stamp_master_kinds(Plugin& plugin, std::span<const Plugin> loaded_masters) {
  std::vector<MasterDescriptor> known;
  known.reserve(loaded_masters.size());
  for (const auto& loaded : loaded_masters) {
    const auto kind = classify_plugin_kind(loaded.header.tes4_flags, loaded.key);
    known.push_back(MasterDescriptor{loaded.key, kind});
  }
  apply_master_kinds(plugin, known);
}

void assign_record_form_keys(Plugin& plugin) {
  const auto context = plugin_form_id_context(plugin);
  visit_records(plugin, [&](Record& record) {
    if (record.header.signature == sig_tes4) {
      return;
    }
    if (!record.form_key.owner().empty()) {
      return;
    }
    if (record.header.form_id.is_null()) {
      return;
    }
    try {
      record.form_key = resolve_plugin_form_id(record.header.form_id, context);
    } catch (const FormIdError&) {
    }
  });
}

}

namespace fo4 {
namespace {

bool is_parent_group(std::int32_t type) {
  return type == static_cast<std::int32_t>(GroupType::world_children) ||
         type == static_cast<std::int32_t>(GroupType::cell_children) ||
         type == static_cast<std::int32_t>(GroupType::topic_children);
}

void place_group(const Group& group, const PluginFormIdContext& context, FormKey parent,
                 std::map<FormKey, RecordPlacement>& out) {
  if (is_parent_group(group.header.group_type)) {
    try {
      parent = resolve_plugin_link(RawFormId{group.header.label_as_u32()}, context);
    } catch (const FormIdError&) {
      parent = FormKey{};
    }
  }
  for (const auto& child : group.children) {
    if (const auto* sub = std::get_if<Group>(&child)) {
      place_group(*sub, context, parent, out);
      continue;
    }
    const auto& record = std::get<Record>(child);
    out.try_emplace(record.form_key, RecordPlacement{parent, group.header.group_type});
  }
}

}

std::map<FormKey, RecordPlacement> record_placements(const Plugin& plugin) {
  std::map<FormKey, RecordPlacement> out;
  const auto context = plugin_form_id_context(plugin);
  for (const auto& group : plugin.groups) place_group(group, context, FormKey{}, out);
  return out;
}

}

namespace fo4 {
namespace {

using fo4::binary::checked::read_f32;
using fo4::binary::checked::read_u32;

std::uint32_t read_u32_le(const std::vector<std::byte>& data, std::size_t offset) {
  if (offset > data.size() || data.size() - offset < 4) {
    throw PlacedReferenceError("placed-reference payload is truncated");
  }
  return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset])) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 1])) << 8) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 2])) << 16) |
         (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + 3])) << 24);
}

float read_f32_le(const std::vector<std::byte>& data, std::size_t offset) {
  return std::bit_cast<float>(read_u32_le(data, offset));
}

const Subrecord* unique_subrecord(const Record& record, Signature signature) {
  const Subrecord* found = nullptr;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != signature) continue;
    if (found != nullptr) {
      throw PlacedReferenceError(
          record.header.signature.to_string() + " contains duplicate " +
          signature.to_string() + " subrecords");
    }
    found = &subrecord;
  }
  return found;
}

std::string read_zstring(const Subrecord* subrecord) {
  if (subrecord == nullptr || subrecord->data.empty()) return {};
  const auto* begin = reinterpret_cast<const char*>(subrecord->data.data());
  const auto* end = begin + subrecord->data.size();
  const auto* cursor = begin;
  while (cursor != end && *cursor != '\0') ++cursor;
  return std::string(begin, cursor);
}

PositionRotation read_transform(const Subrecord& data) {
  if (data.data.size() != 24) {
    throw PlacedReferenceError("placed reference DATA must be exactly 24 bytes");
  }
  return PositionRotation{
      .x = read_f32_le(data.data, 0),
      .y = read_f32_le(data.data, 4),
      .z = read_f32_le(data.data, 8),
      .rx = read_f32_le(data.data, 12),
      .ry = read_f32_le(data.data, 16),
      .rz = read_f32_le(data.data, 20),
  };
}

float read_scale(const Record& record) {
  const auto* scale = unique_subrecord(record, sig_xscl);
  if (scale == nullptr) return 1.0f;
  if (scale->data.size() != 4) {
    throw PlacedReferenceError("placed reference XSCL must be exactly 4 bytes");
  }
  return read_f32_le(scale->data, 0);
}

std::optional<FormKey> read_base(const Plugin& plugin, const Record& record) {
  const auto* name = unique_subrecord(record, sig_name);
  if (name == nullptr) return std::nullopt;
  if (name->data.size() != 4) {
    throw PlacedReferenceError("placed reference NAME must be exactly 4 bytes");
  }
  const RawFormId raw{read_u32_le(name->data, 0)};
  if (raw.is_null()) return std::nullopt;
  return resolve_plugin_form_id(raw, plugin_form_id_context(plugin));
}

StaticPlacementView decode_placement(const std::vector<std::byte>& data,
                                     std::size_t offset) {
  return {
      .x = read_f32(data, offset + 0),
      .y = read_f32(data, offset + 4),
      .z = read_f32(data, offset + 8),
      .rx = read_f32(data, offset + 12),
      .ry = read_f32(data, offset + 16),
      .rz = read_f32(data, offset + 20),
      .scale = read_f32(data, offset + 24),
  };
}

}

namespace placed_decode {

std::optional<PlacedReferenceView> decode_placed_reference(
    const Plugin& plugin,
    const Record& record,
    bool persistent) {
  if (!is_placed_reference_signature(record.header.signature)) return std::nullopt;
  const auto kind = record.header.signature == sig_refr ? PlacedReferenceKind::object
                    : record.header.signature == sig_achr ? PlacedReferenceKind::npc
                                                        : PlacedReferenceKind::variant;

  const auto deleted = record.header.flags.is_deleted();
  const auto* data = unique_subrecord(record, sig_data);
  if (data == nullptr && !deleted) {
    throw PlacedReferenceError(
        record.header.signature.to_string() + " is missing required DATA position/rotation");
  }

  return PlacedReferenceView{
      .record = &record,
      .kind = kind,
      .base = read_base(plugin, record),
      .editor_id = read_zstring(unique_subrecord(record, sig_edid)),
      .transform = data != nullptr ? read_transform(*data) : PositionRotation{},
      .scale = read_scale(record),
      .persistent = persistent,
      .deleted = deleted,
  };
}

std::vector<StaticCollectionPartView> decode_static_collection_parts(
    const Plugin& plugin,
    const Record& record) {
  if (record.header.signature != sig_scol) {
    throw StaticCollectionError("static collection reader requires a SCOL record");
  }

  const auto context = plugin_form_id_context(plugin);
  std::vector<StaticCollectionPartView> parts;
  StaticCollectionPartView current;
  bool open = false;

  auto flush = [&]() {
    if (!open) return;
    if (!current.static_record.owner().empty() || current.static_record.local().value() != 0) {
      parts.push_back(std::move(current));
    }
    current = StaticCollectionPartView{};
    open = false;
  };

  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == sig_onam) {
      flush();
      if (subrecord.data.size() != 4) {
        throw StaticCollectionError("SCOL part ONAM must be exactly 4 bytes");
      }
      open = true;
      current.static_record = resolve_plugin_form_id(
          RawFormId{read_u32(subrecord.data, 0)}, context);
      continue;
    }

    if (subrecord.signature != sig_data) continue;
    if (open && !current.placements.empty()) {
      throw StaticCollectionError("SCOL part contains duplicate DATA placement arrays");
    }
    open = true;
    if (subrecord.data.size() % k_static_placement_size != 0) {
      throw StaticCollectionError("SCOL part DATA size is not a multiple of 28 bytes");
    }
    current.placements.reserve(subrecord.data.size() / k_static_placement_size);
    for (std::size_t offset = 0; offset < subrecord.data.size(); offset += k_static_placement_size) {
      current.placements.push_back(decode_placement(subrecord.data, offset));
    }
  }

  flush();
  return parts;
}

}
}

namespace fo4 {
namespace {

using fo4::binary::raw::read_i32;

std::int32_t floor_div(std::int32_t value, std::int32_t divisor) {
  const auto quotient = value / divisor;
  const auto remainder = value % divisor;
  return remainder != 0 && value < 0 ? quotient - 1 : quotient;
}

void require_group_coordinate(std::int32_t value) {
  if (value < std::numeric_limits<std::int16_t>::min() ||
      value > std::numeric_limits<std::int16_t>::max()) {
    throw CellError("exterior CELL group coordinate does not fit signed 16-bit label storage");
  }
}

struct ConstWorldspaceLocation {
  const Group* top_group{nullptr};
  std::size_t record_index{0};
};

ConstWorldspaceLocation locate_worldspace(const Plugin& plugin, const FormKey& key) {
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != static_cast<std::int32_t>(GroupType::top) ||
        group.header.top_label() != sig_wrld) {
      continue;
    }
    for (std::size_t index = 0; index < group.children.size(); ++index) {
      const auto* record = std::get_if<Record>(&group.children[index]);
      if (record != nullptr && record->form_key == key &&
          record->header.signature == sig_wrld) {
        return {&group, index};
      }
    }
  }
  return {};
}

std::uint32_t worldspace_child_label(const Plugin& plugin, const FormKey& worldspace) {
  return encode_plugin_form_id(worldspace, plugin_form_id_context(plugin)).value();
}

const Group* find_unique_group(const std::vector<GroupChild>& children,
                               GroupType type,
                               std::uint32_t label) {
  const Group* found = nullptr;
  for (const auto& child : children) {
    const auto* group = std::get_if<Group>(&child);
    if (group == nullptr ||
        group->header.group_type != static_cast<std::int32_t>(type) ||
        group->header.label_as_u32() != label) {
      continue;
    }
    if (found != nullptr) {
      throw CellError("duplicate exterior CELL hierarchy group label");
    }
    found = group;
  }
  return found;
}

const Group* worldspace_children(const Plugin& plugin, const FormKey& worldspace) {
  const auto location = locate_worldspace(plugin, worldspace);
  if (location.top_group == nullptr) return nullptr;
  const auto label = worldspace_child_label(plugin, worldspace);
  return find_unique_group(
      location.top_group->children, GroupType::world_children, label);
}

}

namespace exterior_cell_lookup {

std::optional<std::pair<std::int32_t, std::int32_t>> cell_grid(
    const Record& record) {
  const Subrecord* grid = nullptr;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig_xclc) continue;
    if (grid != nullptr) {
      throw CellError("exterior CELL contains duplicate XCLC subrecords");
    }
    grid = &subrecord;
  }
  if (grid == nullptr) return std::nullopt;
  if (grid->data.size() != 8 && grid->data.size() != 12) {
    throw CellError("exterior CELL XCLC must be 8 or 12 bytes");
  }
  return std::pair{
      read_i32(grid->data, 0),
      read_i32(grid->data, 4),
  };
}

bool exterior_cell_coordinate_valid(std::int32_t coordinate) noexcept {
  return coordinate >= k_exterior_cell_min_coordinate &&
         coordinate <= k_exterior_cell_max_coordinate;
}

ExteriorCellGridLayout exterior_cell_grid_layout(std::int32_t x,
                                                 std::int32_t y) {
  if (!exterior_cell_coordinate_valid(x) || !exterior_cell_coordinate_valid(y)) {
    throw CellError("exterior CELL coordinate must be in the CK-proven -110..110 range");
  }

  return ExteriorCellGridLayout{
      .cell_x = x,
      .cell_y = y,
      .block_x = floor_div(x, k_exterior_cell_block_span),
      .block_y = floor_div(y, k_exterior_cell_block_span),
      .subblock_x = floor_div(x, k_exterior_cell_subblock_span),
      .subblock_y = floor_div(y, k_exterior_cell_subblock_span),
  };
}

std::uint32_t exterior_grid_group_label_u32(std::int32_t grid_x,
                                            std::int32_t grid_y) {
  require_group_coordinate(grid_x);
  require_group_coordinate(grid_y);
  const auto x = static_cast<std::uint16_t>(grid_x);
  const auto y = static_cast<std::uint16_t>(grid_y);
  return (static_cast<std::uint32_t>(x) << 16) |
         static_cast<std::uint32_t>(y);
}

const Record* find_exterior_cell(const Plugin& plugin,
                                 const FormKey& worldspace,
                                 std::int32_t x,
                                 std::int32_t y) {
  const auto layout = exterior_cell_grid_layout(x, y);
  const auto* world_children = worldspace_children(plugin, worldspace);
  if (world_children == nullptr) return nullptr;

  const auto block_label =
      exterior_grid_group_label_u32(layout.block_x, layout.block_y);
  const auto* block = find_unique_group(
      world_children->children, GroupType::exterior_cell_block, block_label);
  if (block == nullptr) return nullptr;

  const auto subblock_label =
      exterior_grid_group_label_u32(layout.subblock_x, layout.subblock_y);
  const auto* subblock = find_unique_group(
      block->children, GroupType::exterior_cell_subblock, subblock_label);
  if (subblock == nullptr) return nullptr;

  const Record* found = nullptr;
  for (const auto& child : subblock->children) {
    const auto* record = std::get_if<Record>(&child);
    if (record == nullptr || record->header.signature != sig_cell ||
        record->header.flags.is_persistent()) {
      continue;
    }
    if (record->undecodable) {
      throw CellError("undecodable CELL inside an exterior sub-block");
    }
    const auto grid = cell_grid(*record);
    if (!grid.has_value()) {
      throw CellError("CELL inside an exterior sub-block is missing XCLC");
    }
    if (grid->first != x || grid->second != y) continue;
    if (found != nullptr) {
      throw CellError("duplicate exterior CELL grid coordinate in one sub-block");
    }
    found = record;
  }
  return found;
}

const Record* find_persistent_exterior_cell(const Plugin& plugin, const FormKey& worldspace) {
  const auto* world_children = worldspace_children(plugin, worldspace);
  if (world_children == nullptr) return nullptr;
  for (const auto& child : world_children->children) {
    const auto* record = std::get_if<Record>(&child);
    if (record != nullptr && record->header.signature == sig_cell) return record;
  }
  return nullptr;
}

}
}

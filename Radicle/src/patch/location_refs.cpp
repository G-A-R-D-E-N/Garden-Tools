#include "fo4/patch/location_refs.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace fo4::patch {
namespace {

using binary::raw::read_i16;
using binary::raw::read_i32;
using binary::raw::read_u32;
using binary::raw::read_u8;
using binary::raw::write_i16;
using binary::raw::write_u32;
using binary::raw::write_u8;

// Constraint: an NPC_ is unique when bit 0x20 of the ACBS flags word is set.
constexpr std::uint32_t k_unique_npc = 0x20u;
constexpr float k_cell_size = 4096.0f;

Signature sig(const char* text) { return Signature::from_string(text); }

struct Persist {
  FormKey ref;
  FormKey container;
  std::int16_t y{0};
  std::int16_t x{0};
  friend bool operator==(const Persist&, const Persist&) = default;
};

struct Unique {
  FormKey npc;
  FormKey actor;
  FormKey location;
  friend bool operator==(const Unique&, const Unique&) = default;
};

struct Special {
  FormKey type;
  FormKey ref;
  FormKey container;
  std::int16_t y{0};
  std::int16_t x{0};
  friend bool operator==(const Special&, const Special&) = default;
};

struct Enable {
  FormKey ref;
  FormKey parent;
  std::uint8_t flags{0};
  friend bool operator==(const Enable&, const Enable&) = default;
};

struct CellEntry {
  FormKey world;
  std::int16_t y{0};
  std::int16_t x{0};
  friend bool operator==(const CellEntry&, const CellEntry&) = default;
};

struct Lists {
  std::vector<Persist> added_persist;
  std::vector<Persist> master_persist;
  std::vector<FormKey> removed_persist;
  std::vector<Unique> added_unique;
  std::vector<Unique> master_unique;
  std::vector<FormKey> removed_unique;
  std::vector<Special> added_special;
  std::vector<Special> master_special;
  std::vector<FormKey> removed_special;
  std::vector<FormKey> added_disabled;
  std::vector<FormKey> master_disabled;
  std::vector<Enable> added_enable;
  std::vector<Enable> master_enable;
  std::vector<CellEntry> added_cells;
  std::vector<CellEntry> master_cells;
  std::vector<CellEntry> removed_cells;
};

class Links {
public:
  Links(const env::Environment& env, const env::RecordRef& ref) : env_(env), ref_(ref) {}

  std::optional<FormKey> at(std::span<const std::byte> data, std::size_t offset) const {
    const auto raw = read_u32(data, offset);
    if (raw == 0u) return std::nullopt;
    try {
      auto key = env_.resolve_link(ref_, RawFormId{raw});
      if (key.owner().empty()) return std::nullopt;
      return key;
    } catch (const FormIdError&) {
      return std::nullopt;
    }
  }

  FormKey or_null(std::span<const std::byte> data, std::size_t offset) const {
    return at(data, offset).value_or(FormKey{});
  }

private:
  const env::Environment& env_;
  const env::RecordRef& ref_;
};

const Subrecord* first_of(const Record& record, Signature signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == signature) return &sub;
  }
  return nullptr;
}

Lists read_lists(const env::Environment& env, const env::RecordRef& ref) {
  Lists out;
  const Links links(env, ref);
  const auto each = [](const Subrecord& sub, std::size_t stride, auto&& visit) {
    for (std::size_t offset = 0; offset + stride <= sub.data.size(); offset += stride) visit(offset);
  };
  for (const auto& sub : ref.record->subrecords) {
    const std::span<const std::byte> data(sub.data);
    const auto name = sub.signature.to_string();
    if (name == "ACPR" || name == "LCPR") {
      auto& list = name == "ACPR" ? out.added_persist : out.master_persist;
      each(sub, 12, [&](std::size_t at) {
        if (const auto reference = links.at(data, at)) {
          list.push_back({*reference, links.or_null(data, at + 4), read_i16(data, at + 8), read_i16(data, at + 10)});
        }
      });
    } else if (name == "ACUN" || name == "LCUN") {
      auto& list = name == "ACUN" ? out.added_unique : out.master_unique;
      each(sub, 12, [&](std::size_t at) {
        const auto actor = links.at(data, at + 4);
        if (actor.has_value()) list.push_back({links.or_null(data, at), *actor, links.or_null(data, at + 8)});
      });
    } else if (name == "ACSR" || name == "LCSR") {
      auto& list = name == "ACSR" ? out.added_special : out.master_special;
      each(sub, 16, [&](std::size_t at) {
        const auto type = links.at(data, at);
        const auto reference = links.at(data, at + 4);
        if (type.has_value() && reference.has_value()) {
          list.push_back({*type, *reference, links.or_null(data, at + 8), read_i16(data, at + 12), read_i16(data, at + 14)});
        }
      });
    } else if (name == "ACEP" || name == "LCEP") {
      auto& list = name == "ACEP" ? out.added_enable : out.master_enable;
      each(sub, 12, [&](std::size_t at) {
        if (const auto reference = links.at(data, at)) {
          list.push_back({*reference, links.or_null(data, at + 4), read_u8(data, at + 8)});
        }
      });
    } else if (name == "ACEC" || name == "LCEC" || name == "RCEC") {
      auto& list = name == "ACEC" ? out.added_cells : name == "LCEC" ? out.master_cells : out.removed_cells;
      if (const auto world = data.size() >= 4 ? links.at(data, 0) : std::nullopt) {
        for (std::size_t at = 4; at + 4 <= data.size(); at += 4) list.push_back({*world, read_i16(data, at), read_i16(data, at + 2)});
      }
    } else if (name == "RCPR" || name == "RCUN" || name == "RCSR" || name == "ACID" || name == "LCID") {
      auto& list = name == "RCPR"   ? out.removed_persist
                   : name == "RCUN" ? out.removed_unique
                   : name == "RCSR" ? out.removed_special
                   : name == "ACID" ? out.added_disabled
                                    : out.master_disabled;
      each(sub, 4, [&](std::size_t at) {
        if (const auto key = links.at(data, at)) list.push_back(*key);
      });
    }
  }
  return out;
}

struct Placement {
  FormKey ref;
  bool gone{true};
  std::optional<FormKey> location;
  FormKey container;
  std::int16_t y{0};
  std::int16_t x{0};
  bool persistent{false};
  bool disabled{false};
  std::optional<FormKey> unique_npc;
  std::vector<FormKey> types;
  std::optional<Enable> enable;

  std::optional<Persist> persist_in(const FormKey& where) const {
    if (gone || !persistent || location != where) return std::nullopt;
    return Persist{ref, container, y, x};
  }
  std::vector<Special> specials_in(const FormKey& where) const {
    std::vector<Special> out;
    if (gone || location != where) return out;
    for (const auto& type : types) out.push_back({type, ref, container, y, x});
    return out;
  }
  std::optional<Unique> unique_in(const FormKey& where) const {
    if (gone || location != where || !unique_npc.has_value()) return std::nullopt;
    return Unique{*unique_npc, ref, where};
  }
  bool disabled_in(const FormKey& where) const {
    return !gone && persistent && disabled && location == where;
  }
  std::optional<Enable> enable_in(const FormKey& where) const {
    if (gone || !persistent || location != where || !enable.has_value()) return std::nullopt;
    return enable;
  }
};

struct PlacedCell {
  CellEntry where;
  std::optional<FormKey> location;
};

class Locator {
public:
  explicit Locator(const env::Environment& env) : env_(env) {}

  std::optional<FormKey> location_link(const env::RecordRef& owner, const Record& record, Signature signature) const {
    const auto* sub = first_of(record, signature);
    if (sub == nullptr || sub->data.size() < 4) return std::nullopt;
    const auto key = Links(env_, owner).at(sub->data, 0);
    if (!key.has_value()) return std::nullopt;
    const auto* target = env_.winner(*key);
    if (target == nullptr || target->record->header.signature != sig("LCTN")) return std::nullopt;
    return key;
  }

  std::optional<FormKey> record_location(const FormKey& key) const {
    const auto* winner = env_.winner(key);
    if (winner == nullptr) return std::nullopt;
    return location_link(*winner, *winner->record, sig("XLCN"));
  }

  std::optional<FormKey> grid_location(const FormKey& world, std::int32_t x, std::int32_t y) {
    auto [slot, inserted] = grids_.try_emplace(world);
    if (inserted) {
      for (const auto* cell : env_.worldspace_cells(world)) {
        const auto* xclc = first_of(*cell->record, sig("XCLC"));
        if (xclc == nullptr || xclc->data.size() < 8) continue;
        const std::span<const std::byte> data(xclc->data);
        const auto location = record_location(cell->record->form_key);
        if (location.has_value()) slot->second.emplace(std::pair{read_i32(data, 0), read_i32(data, 4)}, *location);
      }
    }
    const auto found = slot->second.find({x, y});
    if (found == slot->second.end()) return std::nullopt;
    return found->second;
  }

  Placement place(const env::RecordRef& ref) {
    Placement out;
    const auto& record = *ref.record;
    out.ref = record.form_key;
    if (record.header.flags.is_deleted()) return out;
    out.gone = false;
    out.persistent = record.header.flags.is_persistent();
    out.disabled = record.header.flags.test(RecordFlags::initially_disabled);
    const Links links(env_, ref);

    std::array<float, 2> position{0.0f, 0.0f};
    if (const auto* data = first_of(record, sig("DATA")); data != nullptr && data->data.size() >= 8) {
      const std::span<const std::byte> bytes(data->data);
      const auto bits_x = read_u32(bytes, 0);
      const auto bits_y = read_u32(bytes, 4);
      std::memcpy(&position[0], &bits_x, 4);
      std::memcpy(&position[1], &bits_y, 4);
    }
    const auto world = env_.world_of(ref);
    const auto cell = env_.cell_of(ref);
    std::int32_t grid_x = 0;
    std::int32_t grid_y = 0;
    if (world.has_value()) {
      grid_x = static_cast<std::int32_t>(std::floor(position[0] / k_cell_size));
      grid_y = static_cast<std::int32_t>(std::floor(position[1] / k_cell_size));
      out.container = *world;
      out.x = static_cast<std::int16_t>(grid_x);
      out.y = static_cast<std::int16_t>(grid_y);
    } else if (cell.has_value()) {
      out.container = *cell;
    }

    out.location = location_link(ref, record, sig("XLCN"));
    if (!out.location.has_value()) out.location = location_link(ref, record, sig("XLRL"));
    if (!out.location.has_value() && cell.has_value()) out.location = record_location(*cell);
    if (!out.location.has_value() && world.has_value()) out.location = grid_location(*world, grid_x, grid_y);
    if (!out.location.has_value() && world.has_value()) out.location = record_location(*world);

    if (const auto* xlrt = first_of(record, sig("XLRT"))) {
      for (std::size_t at = 0; at + 4 <= xlrt->data.size(); at += 4) {
        if (const auto type = links.at(xlrt->data, at)) out.types.push_back(*type);
      }
    }
    if (const auto* xesp = first_of(record, sig("XESP")); xesp != nullptr && xesp->data.size() >= 4) {
      if (const auto parent = links.at(xesp->data, 0)) {
        const std::uint8_t flags = xesp->data.size() >= 5 ? read_u8(xesp->data, 4) : 0;
        out.enable = Enable{out.ref, *parent, flags};
      }
    }
    if (record.header.signature == sig("ACHR")) {
      const auto* name = first_of(record, sig("NAME"));
      const auto base = name != nullptr && name->data.size() >= 4 ? links.at(name->data, 0) : std::nullopt;
      const auto* npc = base.has_value() ? env_.winner(*base) : nullptr;
      if (npc != nullptr && npc->record->header.signature == sig("NPC_")) {
        const auto* acbs = first_of(*npc->record, sig("ACBS"));
        if (acbs != nullptr && acbs->data.size() >= 4 && (read_u32(acbs->data, 0) & k_unique_npc) != 0u) {
          out.unique_npc = base;
        }
      }
    }
    return out;
  }

private:
  const env::Environment& env_;
  std::map<FormKey, std::map<std::pair<std::int32_t, std::int32_t>, FormKey>> grids_;
};

template <class Entry, class KeyOf>
std::vector<Entry> without(const std::vector<Entry>& entries, const std::set<FormKey>& refs, KeyOf key_of) {
  std::vector<Entry> out;
  for (const auto& entry : entries) {
    if (!refs.contains(key_of(entry))) out.push_back(entry);
  }
  return out;
}

void add_unique_key(std::vector<FormKey>& keys, const FormKey& key) {
  if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
}

struct Rebuilt {
  Lists lists;
  std::size_t persistent{0};
  std::size_t special{0};
  std::size_t unique{0};
  std::size_t removed{0};
  std::size_t cells{0};
};

bool has_cell(const std::vector<CellEntry>& list, const CellEntry& entry) {
  return std::find(list.begin(), list.end(), entry) != list.end();
}

void rebuild_cells(const FormKey& location, const Lists& base, const std::vector<PlacedCell>& cells, Rebuilt& out) {
  std::vector<CellEntry> touched;
  for (const auto& cell : cells) touched.push_back(cell.where);
  auto& lists = out.lists;
  lists.master_cells = base.master_cells;
  for (const auto& entry : base.added_cells) {
    if (!has_cell(touched, entry)) lists.added_cells.push_back(entry);
  }
  for (const auto& entry : base.removed_cells) {
    if (!has_cell(touched, entry)) lists.removed_cells.push_back(entry);
  }
  for (const auto& cell : cells) {
    const bool listed = has_cell(base.master_cells, cell.where);
    const bool here = cell.location == location;
    if (here && !listed) {
      lists.added_cells.push_back(cell.where);
      ++out.cells;
    } else if (!here && listed) {
      lists.removed_cells.push_back(cell.where);
      ++out.removed;
    }
  }
  const auto order = [](const CellEntry& a, const CellEntry& b) {
    return std::tie(a.world, a.y, a.x) < std::tie(b.world, b.y, b.x);
  };
  std::sort(lists.added_cells.begin(), lists.added_cells.end(), order);
  std::sort(lists.removed_cells.begin(), lists.removed_cells.end(), order);
}

Rebuilt rebuild(const FormKey& location, const Lists& base, const std::map<FormKey, Placement>& placed,
                const std::vector<PlacedCell>& cells) {
  std::set<FormKey> touched;
  for (const auto& [key, placement] : placed) touched.insert(key);
  Rebuilt out;
  auto& lists = out.lists;
  lists.master_persist = base.master_persist;
  lists.master_unique = base.master_unique;
  lists.master_special = base.master_special;
  lists.master_disabled = base.master_disabled;
  lists.master_enable = base.master_enable;
  lists.added_persist = without(base.added_persist, touched, [](const Persist& e) { return e.ref; });
  lists.removed_persist = without(base.removed_persist, touched, [](const FormKey& e) { return e; });
  lists.added_unique = without(base.added_unique, touched, [](const Unique& e) { return e.actor; });
  lists.added_special = without(base.added_special, touched, [](const Special& e) { return e.ref; });
  lists.removed_special = without(base.removed_special, touched, [](const FormKey& e) { return e; });
  lists.added_disabled = without(base.added_disabled, touched, [](const FormKey& e) { return e; });
  lists.added_enable = without(base.added_enable, touched, [](const Enable& e) { return e.ref; });

  std::set<FormKey> touched_npcs;
  for (const auto& entry : base.master_unique) {
    if (touched.contains(entry.actor)) touched_npcs.insert(entry.npc);
  }
  lists.removed_unique = without(base.removed_unique, touched_npcs, [](const FormKey& e) { return e; });

  for (const auto& [key, placement] : placed) {
    std::vector<Persist> before;
    for (const auto& entry : base.master_persist) {
      if (entry.ref == key) before.push_back(entry);
    }
    const auto now = placement.persist_in(location);
    const bool same = now.has_value() ? before.size() == 1 && before.front() == *now : before.empty();
    if (!same) {
      if (!before.empty()) {
        add_unique_key(lists.removed_persist, key);
        ++out.removed;
      }
      if (now.has_value()) {
        lists.added_persist.push_back(*now);
        ++out.persistent;
      }
    }

    std::vector<Special> special_before;
    for (const auto& entry : base.master_special) {
      if (entry.ref == key) special_before.push_back(entry);
    }
    const auto special_now = placement.specials_in(location);
    if (special_before != special_now) {
      if (!special_before.empty()) {
        add_unique_key(lists.removed_special, key);
        ++out.removed;
      }
      for (const auto& entry : special_now) lists.added_special.push_back(entry);
      out.special += special_now.size();
    }

    std::vector<Unique> unique_before;
    for (const auto& entry : base.master_unique) {
      if (entry.actor == key) unique_before.push_back(entry);
    }
    const auto unique_now = placement.unique_in(location);
    const bool unique_same =
        unique_now.has_value() ? unique_before.size() == 1 && unique_before.front() == *unique_now : unique_before.empty();
    if (!unique_same) {
      for (const auto& entry : unique_before) {
        add_unique_key(lists.removed_unique, entry.npc);
        ++out.removed;
      }
      if (unique_now.has_value()) {
        lists.added_unique.push_back(*unique_now);
        ++out.unique;
      }
    }

    const bool was_disabled =
        std::find(base.master_disabled.begin(), base.master_disabled.end(), key) != base.master_disabled.end();
    if (placement.disabled_in(location) && !was_disabled) lists.added_disabled.push_back(key);

    const auto enable_now = placement.enable_in(location);
    if (enable_now.has_value() &&
        std::find(base.master_enable.begin(), base.master_enable.end(), *enable_now) == base.master_enable.end()) {
      lists.added_enable.push_back(*enable_now);
    }
  }
  rebuild_cells(location, base, cells, out);
  return out;
}

bool lists_equal(const Lists& left, const Lists& right) {
  return left.added_persist == right.added_persist && left.removed_persist == right.removed_persist &&
         left.added_unique == right.added_unique && left.removed_unique == right.removed_unique &&
         left.added_special == right.added_special && left.removed_special == right.removed_special &&
         left.added_disabled == right.added_disabled && left.added_enable == right.added_enable &&
         left.added_cells == right.added_cells && left.removed_cells == right.removed_cells;
}

// Constraint: xEdit and the CK keep EDID first and the location data block right after it in this order.
constexpr std::array<const char*, 17> k_block_order{
    "EDID", "ACPR", "LCPR", "RCPR", "ACUN", "LCUN", "RCUN", "ACSR", "LCSR",
    "RCSR", "ACEC", "LCEC", "RCEC", "ACID", "LCID", "ACEP", "LCEP"};

std::optional<std::size_t> block_index(Signature signature) {
  const auto name = signature.to_string();
  for (std::size_t index = 0; index < k_block_order.size(); ++index) {
    if (name == k_block_order[index]) return index;
  }
  return std::nullopt;
}

void put_block(Record& record, Signature signature, std::vector<std::byte> payload) {
  std::optional<std::size_t> existing;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature != signature) continue;
    if (existing.has_value()) {
      throw LocationRefsError(record.form_key.to_string() + " holds " + signature.to_string() + " more than once");
    }
    existing = at;
  }
  if (existing.has_value()) {
    if (payload.empty()) record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(*existing));
    else record.subrecords[*existing].data = std::move(payload);
    return;
  }
  if (payload.empty()) return;
  const auto target = *block_index(signature);
  std::size_t position = 0;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    const auto index = block_index(record.subrecords[at].signature);
    if (index.has_value() && *index < target) position = at + 1;
  }
  record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(position),
                           Subrecord{signature, std::move(payload), false});
}

// Constraint: ACEC and RCEC repeat once per worldspace, so the whole run is replaced at the block position.
void put_repeated(Record& record, Signature signature, std::vector<std::vector<std::byte>> payloads) {
  for (std::size_t at = record.subrecords.size(); at > 0; --at) {
    if (record.subrecords[at - 1].signature == signature) {
      record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(at - 1));
    }
  }
  const auto target = *block_index(signature);
  std::size_t position = 0;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    const auto index = block_index(record.subrecords[at].signature);
    if (index.has_value() && *index < target) position = at + 1;
  }
  for (auto& payload : payloads) {
    record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(position),
                             Subrecord{signature, std::move(payload), false});
    ++position;
  }
}

class Encoder {
public:
  explicit Encoder(const Plugin& plugin) : context_(plugin_form_id_context(plugin)) {}

  std::uint32_t operator()(const FormKey& key) const {
    if (key.owner().empty()) return 0u;
    return encode_plugin_form_id(key, context_).value();
  }

private:
  PluginFormIdContext context_;
};

void write_lists(Record& record, const Lists& lists, const Encoder& encode) {
  {
    std::vector<std::byte> payload(lists.added_persist.size() * 12, std::byte{0});
    for (std::size_t index = 0; index < lists.added_persist.size(); ++index) {
      const auto& entry = lists.added_persist[index];
      write_u32(payload, index * 12, encode(entry.ref));
      write_u32(payload, index * 12 + 4, encode(entry.container));
      write_i16(payload, index * 12 + 8, entry.y);
      write_i16(payload, index * 12 + 10, entry.x);
    }
    put_block(record, sig("ACPR"), std::move(payload));
  }
  {
    std::vector<std::byte> payload(lists.added_unique.size() * 12, std::byte{0});
    for (std::size_t index = 0; index < lists.added_unique.size(); ++index) {
      const auto& entry = lists.added_unique[index];
      write_u32(payload, index * 12, encode(entry.npc));
      write_u32(payload, index * 12 + 4, encode(entry.actor));
      write_u32(payload, index * 12 + 8, encode(entry.location));
    }
    put_block(record, sig("ACUN"), std::move(payload));
  }
  {
    std::vector<std::byte> payload(lists.added_special.size() * 16, std::byte{0});
    for (std::size_t index = 0; index < lists.added_special.size(); ++index) {
      const auto& entry = lists.added_special[index];
      write_u32(payload, index * 16, encode(entry.type));
      write_u32(payload, index * 16 + 4, encode(entry.ref));
      write_u32(payload, index * 16 + 8, encode(entry.container));
      write_i16(payload, index * 16 + 12, entry.y);
      write_i16(payload, index * 16 + 14, entry.x);
    }
    put_block(record, sig("ACSR"), std::move(payload));
  }
  {
    std::vector<std::byte> payload(lists.added_enable.size() * 12, std::byte{0});
    for (std::size_t index = 0; index < lists.added_enable.size(); ++index) {
      const auto& entry = lists.added_enable[index];
      write_u32(payload, index * 12, encode(entry.ref));
      write_u32(payload, index * 12 + 4, encode(entry.parent));
      write_u8(payload, index * 12 + 8, entry.flags);
    }
    put_block(record, sig("ACEP"), std::move(payload));
  }
  const auto keys = [&](const std::vector<FormKey>& list, const char* name) {
    std::vector<std::byte> payload(list.size() * 4, std::byte{0});
    for (std::size_t index = 0; index < list.size(); ++index) write_u32(payload, index * 4, encode(list[index]));
    put_block(record, sig(name), std::move(payload));
  };
  keys(lists.removed_persist, "RCPR");
  keys(lists.removed_unique, "RCUN");
  keys(lists.removed_special, "RCSR");
  keys(lists.added_disabled, "ACID");
  const auto cells = [&](const std::vector<CellEntry>& list, const char* name) {
    std::vector<FormKey> worlds;
    for (const auto& entry : list) add_unique_key(worlds, entry.world);
    std::vector<std::vector<std::byte>> payloads;
    for (const auto& world : worlds) {
      std::vector<std::byte> payload(4, std::byte{0});
      write_u32(payload, 0, encode(world));
      for (const auto& entry : list) {
        if (entry.world != world) continue;
        const auto at = payload.size();
        payload.resize(at + 4);
        write_i16(payload, at, entry.y);
        write_i16(payload, at + 2, entry.x);
      }
      payloads.push_back(std::move(payload));
    }
    put_repeated(record, sig(name), std::move(payloads));
  };
  cells(lists.added_cells, "ACEC");
  cells(lists.removed_cells, "RCEC");
}

const env::RecordRef* version_before(const env::Environment& env, const FormKey& key, std::size_t target) {
  const env::RecordRef* found = nullptr;
  for (const auto& version : env.versions(key)) {
    if (version.plugin < target) found = &version;
  }
  return found;
}

const env::RecordRef* version_in(const env::Environment& env, const FormKey& key, std::size_t target) {
  for (const auto& version : env.versions(key)) {
    if (version.plugin == target) return &version;
  }
  return nullptr;
}

}  // namespace

LocationRefsResult rebuild_location_refs(const env::Environment& environment, Plugin& target) {
  if (environment.plugins().empty()) throw LocationRefsError("the load order is empty");
  const auto target_index = environment.plugins().size() - 1;
  if (environment.plugins().back().key != target.key) {
    throw LocationRefsError("the target plugin must be last in the load order");
  }

  Locator locator(environment);
  std::map<FormKey, Placement> placed;
  std::set<FormKey> cells;
  std::vector<PlacedCell> placed_cells;
  for (const auto* ref : environment.plugin_records(target_index)) {
    const auto signature = ref->record->header.signature;
    if (signature == sig("CELL")) {
      cells.insert(ref->record->form_key);
      const auto world = environment.world_of(*ref);
      const auto* xclc = first_of(*ref->record, sig("XCLC"));
      if (world.has_value() && xclc != nullptr && xclc->data.size() >= 8) {
        const std::span<const std::byte> grid(xclc->data);
        PlacedCell cell{{*world, static_cast<std::int16_t>(read_i32(grid, 4)), static_cast<std::int16_t>(read_i32(grid, 0))},
                        std::nullopt};
        if (!ref->record->header.flags.is_deleted()) cell.location = locator.location_link(*ref, *ref->record, sig("XLCN"));
        placed_cells.push_back(cell);
      }
    } else if (is_placed_reference_signature(signature)) {
      placed.emplace(ref->record->form_key, locator.place(*ref));
    }
  }
  for (const auto* ref : environment.plugin_records(target_index)) {
    if (ref->record->header.signature != sig("WRLD")) continue;
    const auto world = ref->record->form_key;
    const auto* previous = version_before(environment, world, target_index);
    const auto now = locator.location_link(*ref, *ref->record, sig("XLCN"));
    const auto before = previous != nullptr ? locator.location_link(*previous, *previous->record, sig("XLCN")) : std::nullopt;
    if (now == before) continue;
    if (const auto* top_cell = environment.worldspace_top_cell(world)) cells.insert(top_cell->record->form_key);
    for (const auto* cell : environment.worldspace_cells(world)) cells.insert(cell->record->form_key);
  }
  for (const auto& cell : cells) {
    for (const auto& child : environment.cell_children(cell)) {
      if (child.ref == nullptr || !is_placed_reference_signature(child.ref->record->header.signature)) continue;
      const auto key = child.ref->record->form_key;
      if (!placed.contains(key)) placed.emplace(key, locator.place(*child.ref));
    }
  }

  std::set<FormKey> candidates;
  for (const auto& [key, placement] : placed) {
    if (placement.location.has_value()) candidates.insert(*placement.location);
  }
  for (const auto& cell : placed_cells) {
    if (cell.location.has_value()) candidates.insert(*cell.location);
  }
  for (const auto* location : environment.winners_of(sig("LCTN"))) {
    const auto lists = read_lists(environment, *location);
    const auto mentions = [&](const FormKey& key) { return placed.contains(key); };
    bool listed = false;
    for (const auto& e : lists.master_persist) listed = listed || mentions(e.ref);
    for (const auto& e : lists.added_persist) listed = listed || mentions(e.ref);
    for (const auto& e : lists.removed_persist) listed = listed || mentions(e);
    for (const auto& e : lists.master_unique) listed = listed || mentions(e.actor);
    for (const auto& e : lists.added_unique) listed = listed || mentions(e.actor);
    for (const auto& e : lists.master_special) listed = listed || mentions(e.ref);
    for (const auto& e : lists.added_special) listed = listed || mentions(e.ref);
    for (const auto& e : lists.removed_special) listed = listed || mentions(e);
    for (const auto& e : lists.added_disabled) listed = listed || mentions(e);
    for (const auto& e : lists.added_enable) listed = listed || mentions(e.ref);
    for (const auto& cell : placed_cells) {
      listed = listed || has_cell(lists.master_cells, cell.where) || has_cell(lists.added_cells, cell.where) ||
               has_cell(lists.removed_cells, cell.where);
    }
    if (listed) candidates.insert(location->record->form_key);
  }

  LocationRefsResult result;
  for (const auto& location : candidates) {
    const auto* previous = version_before(environment, location, target_index);
    const auto* current = version_in(environment, location, target_index);
    if (previous == nullptr && current == nullptr) continue;
    Lists base = previous != nullptr ? read_lists(environment, *previous) : Lists{};
    if (current != nullptr) {
      const auto own = read_lists(environment, *current);
      base.master_persist = own.master_persist;
      base.master_unique = own.master_unique;
      base.master_special = own.master_special;
      base.master_disabled = own.master_disabled;
      base.master_enable = own.master_enable;
      base.master_cells = own.master_cells;
    }
    const auto rebuilt = rebuild(location, base, placed, placed_cells);
    const auto& start = current != nullptr ? read_lists(environment, *current) : base;
    if (lists_equal(rebuilt.lists, start)) continue;

    if (current == nullptr) {
      const auto copied = copy_record_as_override(target, environment.plugin(previous->plugin), location, false);
      if (copied != RecordCopyStatus::inserted && copied != RecordCopyStatus::replaced) {
        throw LocationRefsError("the location cannot be copied into the plugin: " + location.to_string());
      }
      ++result.counts.overrides_created;
    }
    auto* record = fo4::detail::locate_mutable_record(target, location);
    if (record == nullptr) throw LocationRefsError("the location is missing from the plugin: " + location.to_string());
    require_decodable(*record);
    Record edited = *record;
    write_lists(edited, rebuilt.lists, Encoder(target));
    *record = std::move(edited);
    fo4::detail::mark_record_modified(target, *record);

    ++result.counts.locations_written;
    result.counts.persistent += rebuilt.persistent;
    result.counts.special += rebuilt.special;
    result.counts.unique += rebuilt.unique;
    result.counts.removed += rebuilt.removed;
    result.counts.cells += rebuilt.cells;
    result.locations.push_back(location);
  }
  return result;
}

}  // namespace fo4::patch

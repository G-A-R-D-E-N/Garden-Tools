#include "fo4/hkx/animation.hpp"
#include "fo4/binary/raw.hpp"

#include "fo4/hkx/layout.hpp"
#include "hkx_read_internal.hpp"
#include "write_internal.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

using fo4::binary::raw::read_i32;
using fo4::binary::raw::read_u16;
using fo4::binary::raw::read_u32;
using fo4::binary::raw::write_u32;

constexpr std::size_t kSectionAlign = 16;
constexpr std::size_t kSectionStartAt = 0x14;
constexpr std::size_t kSectionMarksAt = 0x18;

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  const auto at = out.size();
  out.resize(at + sizeof value);
  write_u32(out, at, value);
}

// Invariant: a class-name entry is [u32 signature][0x09][NUL-terminated name], so the scan matches on 0x09 and NUL.
std::optional<std::size_t> find_class_name(const HkxSection& names, std::string_view name) {
  const auto end = detail::names_end(names);
  // Constraint: an entry's name starts five bytes past its signature, so no earlier position can be one.
  for (std::size_t at = 5; at + name.size() + 1 <= end; ++at) {
    if (names.data[at - 1] != std::byte{0x09}) continue;
    if (names.data[at + name.size()] != std::byte{0}) continue;
    bool same = true;
    for (std::size_t i = 0; i < name.size() && same; ++i) {
      same = names.data[at + i] == static_cast<std::byte>(name[i]);
    }
    if (same) return at;
  }
  return std::nullopt;
}

// Invariant: the source carries no exports or imports, which this writer cannot relocate, so marks 3 to 5 are equal.
bool has_exports_or_imports(std::span<const std::byte> source, std::size_t index) {
  const auto marks = detail::section_marks(source, index);
  if (!marks) return true;
  return marks->value[3] != marks->value[4] || marks->value[4] != marks->value[5];
}

}  // namespace

namespace detail {

std::size_t align_to(std::size_t value, std::size_t alignment) {
  return alignment <= 1 ? value : (value + alignment - 1) / alignment * alignment;
}

// Invariant: every table gap is 0xFF filler, because the engine skips filler words instead of counting entries.
void pad_filler(std::vector<std::byte>& out, std::size_t target) {
  if (target > out.size()) out.resize(target, std::byte{0xFF});
}

// Requires a class-names section; the trimmed length ends where its 0xFF filler begins.
std::size_t names_end(const HkxSection& names) {
  std::size_t end = names.data.size();
  while (end > 0 && names.data[end - 1] == std::byte{0xFF}) --end;
  return end;
}

// Requires a class-names section the caller may grow; returns the offset of the name string it now holds.
std::optional<std::size_t> ensure_class_name(HkxSection& names, std::string_view class_name, std::uint32_t signature) {
  if (const auto found = find_class_name(names, class_name)) {
    if (read_u32(names.data, *found - 5) != signature) return std::nullopt;
    return found;
  }
  if (class_name.empty() || class_name.size() > 0xFFU) return std::nullopt;
  names.data.resize(names_end(names));
  append_u32(names.data, signature);
  names.data.push_back(std::byte{0x09});
  const auto name_at = names.data.size();
  for (const char c : class_name) names.data.push_back(static_cast<std::byte>(c));
  names.data.push_back(std::byte{0});
  return name_at;
}

// Requires a source whose section table the reader accepted; the six marks are relative to the section start.
std::optional<SectionMarks> section_marks(std::span<const std::byte> source, std::size_t index) {
  const auto table_at = kPackfileHeaderSize + read_u16(source, kSectionTableOffsetAt);
  const auto header = table_at + index * kSectionHeaderSize;
  if (header + kSectionHeaderSize > source.size()) return std::nullopt;
  SectionMarks marks;
  for (std::size_t i = 0; i < marks.value.size(); ++i) {
    marks.value[i] = read_u32(source, header + kSectionMarksAt + 4 * i);
  }
  return marks;
}

// Invariant: data, local, global and virtual tables follow, each padded to 16 with 0xFF, and no exports or imports.
SectionPayload payload_of(const HkxSection& section) {
  SectionPayload payload;
  payload.bytes = section.data;
  pad_filler(payload.bytes, align_to(payload.bytes.size(), kSectionAlign));
  payload.marks.value[0] = payload.bytes.size();
  for (const auto& fixup : section.local_fixups) {
    append_u32(payload.bytes, fixup.source);
    append_u32(payload.bytes, fixup.destination);
  }
  pad_filler(payload.bytes, align_to(payload.bytes.size(), kSectionAlign));
  payload.marks.value[1] = payload.bytes.size();
  for (const auto& fixup : section.global_fixups) {
    append_u32(payload.bytes, fixup.source);
    append_u32(payload.bytes, fixup.section);
    append_u32(payload.bytes, fixup.destination);
  }
  pad_filler(payload.bytes, align_to(payload.bytes.size(), kSectionAlign));
  payload.marks.value[2] = payload.bytes.size();
  std::vector<HkxRemoteFixup> virtuals = section.virtual_fixups;
  std::sort(virtuals.begin(), virtuals.end(),
            [](const HkxRemoteFixup& a, const HkxRemoteFixup& b) { return a.source < b.source; });
  for (const auto& fixup : virtuals) {
    append_u32(payload.bytes, fixup.source);
    append_u32(payload.bytes, fixup.section);
    append_u32(payload.bytes, fixup.destination);
  }
  pad_filler(payload.bytes, align_to(payload.bytes.size(), kSectionAlign));
  payload.marks.value[3] = payload.bytes.size();
  payload.marks.value[4] = payload.bytes.size();
  payload.marks.value[5] = payload.bytes.size();
  return payload;
}

// Invariant: a written container copies each source section header and patches only its start and its six marks.
HkxStatus finish_rebuild(std::span<const std::byte> source, const HkxPackfile& packfile, std::size_t table_at,
                         HkxAppend& out) {
  for (std::size_t i = 0; i < packfile.sections.size(); ++i) {
    if (has_exports_or_imports(source, i)) return HkxStatus::UnsupportedLayout;
  }

  std::vector<SectionPayload> payloads(packfile.sections.size());
  for (std::size_t i = 0; i < packfile.sections.size(); ++i) payloads[i] = payload_of(packfile.sections[i]);

  std::vector<std::byte> bytes(source.begin(), source.begin() + static_cast<std::ptrdiff_t>(table_at));
  if (packfile.contents_section && bytes.size() >= 0x20) {
    write_u32(bytes, 0x18, *packfile.contents_section);
    write_u32(bytes, 0x1C, packfile.contents_offset);
  }
  bytes.resize(table_at + payloads.size() * kSectionHeaderSize, std::byte{0});
  for (std::size_t i = 0; i < packfile.sections.size(); ++i) {
    const auto header = table_at + i * kSectionHeaderSize;
    std::copy(source.begin() + static_cast<std::ptrdiff_t>(header),
              source.begin() + static_cast<std::ptrdiff_t>(header + kSectionHeaderSize),
              bytes.begin() + static_cast<std::ptrdiff_t>(header));
  }

  std::size_t cursor = align_to(bytes.size(), kSectionAlign);
  for (auto& payload : payloads) {
    cursor += payload.bytes.size();
    cursor = align_to(cursor, kSectionAlign);
  }
  bytes.resize(cursor, std::byte{0});

  std::size_t at = align_to(table_at + payloads.size() * kSectionHeaderSize, kSectionAlign);
  for (std::size_t i = 0; i < payloads.size(); ++i) {
    const auto header = table_at + i * kSectionHeaderSize;
    write_u32(bytes, header + kSectionStartAt, static_cast<std::uint32_t>(at));
    for (std::size_t mark = 0; mark < payloads[i].marks.value.size(); ++mark) {
      write_u32(bytes, header + kSectionMarksAt + 4 * mark, static_cast<std::uint32_t>(payloads[i].marks.value[mark]));
    }
    std::copy(payloads[i].bytes.begin(), payloads[i].bytes.end(), bytes.begin() + static_cast<std::ptrdiff_t>(at));
    at = align_to(at + payloads[i].bytes.size(), kSectionAlign);
  }

  out.bytes = std::move(bytes);
  return HkxStatus::Ok;
}

}  // namespace detail

HkxStatus rewrite_packfile(std::span<const std::byte> source, const HkxPackfile& packfile,
                           std::vector<std::byte>& out) {
  if (source.size() < detail::kPackfileHeaderSize) return HkxStatus::Truncated;
  const auto table_at = detail::kPackfileHeaderSize + read_u16(source, detail::kSectionTableOffsetAt);
  if (table_at > source.size() || (source.size() - table_at) / detail::kSectionHeaderSize < packfile.sections.size()) {
    return HkxStatus::Truncated;
  }
  HkxAppend rebuilt;
  if (const auto status = detail::finish_rebuild(source, packfile, table_at, rebuilt); status != HkxStatus::Ok) {
    return status;
  }
  out = std::move(rebuilt.bytes);
  return HkxStatus::Ok;
}

HkxStatus append_object(std::span<const std::byte> source, std::string_view class_name, std::uint32_t signature,
                        std::span<const std::byte> instance_bytes, HkxAppend& out) {
  HkxPackfile packfile;
  if (const auto status = read_packfile(source, packfile); status != HkxStatus::Ok) return status;
  const auto table_at = detail::kPackfileHeaderSize + read_u16(source, detail::kSectionTableOffsetAt);
  if (table_at > source.size() || (source.size() - table_at) / detail::kSectionHeaderSize < packfile.sections.size()) {
    return HkxStatus::Truncated;
  }
  const HkxClassLayout* layout = find_layout(class_name, signature);
  if (layout == nullptr) return HkxStatus::UnsupportedLayout;
  if (instance_bytes.size() != layout->size) return HkxStatus::BadSection;

  HkxSection& names = packfile.sections[packfile.class_names_section];
  HkxSection& data = packfile.sections[packfile.data_section];
  const auto name_at = detail::ensure_class_name(names, class_name, signature);
  if (!name_at) return HkxStatus::BadClassName;

  detail::pad_filler(data.data, detail::align_to(data.data.size(), detail::kObjectAlign));
  const auto object_at = data.data.size();
  data.data.insert(data.data.end(), instance_bytes.begin(), instance_bytes.end());
  data.virtual_fixups.push_back({static_cast<std::uint32_t>(object_at),
                                 static_cast<std::uint32_t>(packfile.class_names_section),
                                 static_cast<std::uint32_t>(*name_at)});
  out.object_index = packfile.objects.size();
  return detail::finish_rebuild(source, packfile, table_at, out);
}

namespace {

constexpr std::string_view kRootContainer = "hkRootLevelContainer";

struct Extent {
  std::size_t begin;
  std::size_t end;
  bool removable;
};

struct Pointer {
  std::size_t section;
  std::size_t source;
  std::size_t destination;
};

// Invariant: a loose region runs from a pointed destination outside every object to the next object start or pointed destination.
class Ownership {
 public:
  explicit Ownership(const HkxPackfile& packfile) : data_section_(packfile.data_section) {
    const HkxSection& data = packfile.sections[data_section_];
    const std::size_t count = packfile.objects.size();
    for (std::size_t i = 0; i < count; ++i) {
      const HkxObjectView& object = packfile.objects[i];
      const std::size_t span_end = i + 1 < count ? packfile.objects[i + 1].offset : data.data.size();
      const HkxClassLayout* layout = find_layout(object.class_name, object.signature);
      const bool fits = layout != nullptr && object.offset + layout->size <= span_end;
      extents_.push_back({object.offset, fits ? object.offset + layout->size : span_end, fits});
    }
    for (const HkxLocalFixup& fixup : data.local_fixups) {
      pointers_.push_back({data_section_, fixup.source, fixup.destination});
    }
    for (std::size_t s = 0; s < packfile.sections.size(); ++s) {
      for (const HkxRemoteFixup& fixup : packfile.sections[s].global_fixups) {
        if (fixup.section == data_section_) pointers_.push_back({s, fixup.source, fixup.destination});
      }
    }
    for (const Extent& extent : extents_) boundaries_.push_back(extent.begin);
    for (const Pointer& pointer : pointers_) boundaries_.push_back(pointer.destination);
    boundaries_.push_back(data.data.size());
    std::sort(boundaries_.begin(), boundaries_.end());
    boundaries_.erase(std::unique(boundaries_.begin(), boundaries_.end()), boundaries_.end());
    for (const Pointer& pointer : pointers_) {
      if (!object_of(pointer.destination)) loose_.push_back(pointer.destination);
    }
    std::sort(loose_.begin(), loose_.end());
    loose_.erase(std::unique(loose_.begin(), loose_.end()), loose_.end());
    dead_object_.assign(extents_.size(), false);
    dead_region_.assign(loose_.size(), false);
  }

  const Extent& extent(std::size_t object) const { return extents_[object]; }
  bool dead(std::size_t object) const { return dead_object_[object]; }
  void kill(std::size_t object) { dead_object_[object] = true; }
  std::size_t objects() const { return extents_.size(); }
  std::size_t regions() const { return loose_.size(); }
  bool region_dead(std::size_t region) const { return dead_region_[region]; }
  std::size_t region_begin(std::size_t region) const { return loose_[region]; }
  std::size_t region_end(std::size_t region) const {
    return *std::upper_bound(boundaries_.begin(), boundaries_.end(), loose_[region]);
  }

  std::optional<std::size_t> region_of(std::size_t offset) const {
    const auto after = std::upper_bound(loose_.begin(), loose_.end(), offset);
    if (after == loose_.begin()) return std::nullopt;
    const auto region = static_cast<std::size_t>((after - 1) - loose_.begin());
    if (offset >= region_end(region)) return std::nullopt;
    return region;
  }

  std::optional<std::size_t> object_of(std::size_t offset) const {
    const auto after = std::upper_bound(extents_.begin(), extents_.end(), offset,
                                        [](std::size_t value, const Extent& extent) { return value < extent.begin; });
    if (after == extents_.begin()) return std::nullopt;
    const auto index = static_cast<std::size_t>((after - 1) - extents_.begin());
    if (offset >= extents_[index].end) return std::nullopt;
    return index;
  }

  bool source_dead(const Pointer& pointer) const {
    if (pointer.section != data_section_) return false;
    return offset_dead(pointer.source);
  }

  bool offset_dead(std::size_t offset) const {
    if (const auto object = object_of(offset)) return dead_object_[*object];
    const auto after = std::upper_bound(loose_.begin(), loose_.end(), offset);
    if (after == loose_.begin()) return false;
    const auto region = static_cast<std::size_t>((after - 1) - loose_.begin());
    return offset < region_end(region) && dead_region_[region];
  }

  const std::vector<Pointer>& pointers() const { return pointers_; }

  // Constraint: only strings, pointer arrays and struct arrays held by a live object member are measured.
  std::size_t live_region_bytes(const HkxPackfile& packfile, const Pointer& pointer, const HkxObjectView& object,
                                const HkxClassLayout& layout) const {
    const HkxSection& data = packfile.sections[data_section_];
    for (const HkxMemberLayout& member : all_members(layout)) {
      if (member.offset != pointer.source - object.offset) continue;
      if (member.type == "stringptr") {
        const auto text = cstring_at(data.data, pointer.destination);
        return text ? text->size() + 1 : 0;
      }
      if (!member.type.starts_with("array of ") || pointer.source + 12 > data.data.size()) return 0;
      const std::int32_t count = read_i32(data.data, pointer.source + 8);
      std::size_t element = member.type == "array of pointer" ? 8 : 0;
      if (!member.type_class.empty()) {
        if (const HkxClassLayout* row = find_layout(member.type_class)) element = row->size;
      }
      return count > 0 ? static_cast<std::size_t>(count) * element : 0;
    }
    return 0;
  }

  // Constraint: refuses a dead pointer inside a measured live region, since the dead sub-region would be zeroed.
  std::optional<std::size_t> split_destination(const HkxPackfile& packfile) const {
    std::vector<std::size_t> dead_destinations;
    dead_destinations.reserve(loose_.size());
    for (std::size_t region = 0; region < loose_.size(); ++region) {
      if (dead_region_[region]) dead_destinations.push_back(loose_[region]);
    }
    for (const Pointer& live : pointers_) {
      if (live.section != data_section_ || source_dead(live) || object_of(live.destination)) continue;
      const auto holder = object_of(live.source);
      if (!holder) continue;
      const HkxObjectView& object = packfile.objects[*holder];
      const HkxClassLayout* layout = find_layout(object.class_name, object.signature);
      if (layout == nullptr) continue;
      const std::size_t bytes = live_region_bytes(packfile, live, object, *layout);
      if (bytes == 0) continue;
      const auto first = std::upper_bound(dead_destinations.begin(), dead_destinations.end(), live.destination);
      if (first != dead_destinations.end() && *first < live.destination + bytes) return *first;
    }
    return std::nullopt;
  }

  // Invariant: a region dies when every pointer into it comes from dead bytes; with cascade, so does an object that has referrers and no live one.
  void settle(bool cascade, std::string_view root_class, const HkxPackfile& packfile) {
    for (bool changed = true; changed;) {
      changed = false;
      std::vector<std::size_t> total_objects(extents_.size(), 0);
      std::vector<std::size_t> live_objects(extents_.size(), 0);
      std::vector<std::size_t> live_regions(loose_.size(), 0);
      for (const Pointer& pointer : pointers_) {
        const std::size_t live = source_dead(pointer) ? 0 : 1;
        if (const auto object = object_of(pointer.destination)) {
          total_objects[*object] += 1;
          live_objects[*object] += live;
        } else {
          const auto after = std::upper_bound(loose_.begin(), loose_.end(), pointer.destination);
          live_regions[static_cast<std::size_t>((after - 1) - loose_.begin())] += live;
        }
      }
      for (std::size_t r = 0; r < loose_.size(); ++r) {
        if (!dead_region_[r] && live_regions[r] == 0) {
          dead_region_[r] = true;
          changed = true;
        }
      }
      if (!cascade) continue;
      for (std::size_t i = 0; i < extents_.size(); ++i) {
        if (dead_object_[i] || !extents_[i].removable || packfile.objects[i].class_name == root_class) continue;
        if (total_objects[i] > 0 && live_objects[i] == 0) {
          dead_object_[i] = true;
          changed = true;
        }
      }
    }
  }

 private:
  std::size_t data_section_;
  std::vector<Extent> extents_;
  std::vector<Pointer> pointers_;
  std::vector<std::size_t> boundaries_;
  std::vector<std::size_t> loose_;
  std::vector<bool> dead_object_;
  std::vector<bool> dead_region_;
};

void refuse_removal(HkxRemoval& out, std::string text) { out.refusal = std::move(text); }

}  // namespace

HkxStatus remove_objects(HkxPackfile& packfile, std::span<const std::size_t> object_indices, bool cascade,
                         HkxRemoval& out) {
  out = HkxRemoval{};
  if (packfile.data_section >= packfile.sections.size() ||
      packfile.objects.size() != packfile.sections[packfile.data_section].virtual_fixups.size()) {
    refuse_removal(out, "the object list does not match the data section's object table");
    return HkxStatus::BadSection;
  }
  if (object_indices.empty()) {
    refuse_removal(out, "there are no objects to remove");
    return HkxStatus::MissingObject;
  }
  Ownership owner(packfile);
  for (const std::size_t index : object_indices) {
    if (index >= owner.objects()) {
      refuse_removal(out, "object " + std::to_string(index) + " is outside the object list");
      return HkxStatus::MissingObject;
    }
    const HkxObjectView& object = packfile.objects[index];
    // Constraint: only hkRootLevelContainer is protected here; other callers check their own roots.
    if (object.class_name == kRootContainer) {
      refuse_removal(out, "the root level container is never removed");
      return HkxStatus::UnsupportedLayout;
    }
    if (!owner.extent(index).removable) {
      refuse_removal(out, "object " + std::to_string(index) + " is a " + detail::printable_text(object.class_name) +
                              ", which the layout table does not size");
      return HkxStatus::UnsupportedLayout;
    }
    owner.kill(index);
  }
  owner.settle(cascade, kRootContainer, packfile);
  for (const std::size_t index : object_indices) {
    for (const Pointer& pointer : owner.pointers()) {
      const auto target = owner.object_of(pointer.destination);
      if (target && *target == index && !owner.source_dead(pointer)) {
        refuse_removal(out, "object " + std::to_string(index) + " (" + detail::printable_text(packfile.objects[index].class_name) +
                                ") is still pointed at from section " + std::to_string(pointer.section) + " offset " +
                                std::to_string(pointer.source));
        return HkxStatus::BadSection;
      }
    }
  }
  if (const auto split = owner.split_destination(packfile)) {
    refuse_removal(out, "a pointer from the removed bytes lands at offset " + std::to_string(*split) +
                            ", inside an array or string a live pointer still reaches, so zeroing it would cut that region short");
    return HkxStatus::BadSection;
  }

  HkxSection& data = packfile.sections[packfile.data_section];
  const auto zero = [&](std::size_t begin, std::size_t end) {
    std::fill(data.data.begin() + static_cast<std::ptrdiff_t>(begin), data.data.begin() + static_cast<std::ptrdiff_t>(end),
              std::byte{0});
  };
  for (std::size_t i = 0; i < owner.objects(); ++i) {
    if (!owner.dead(i)) continue;
    zero(owner.extent(i).begin, owner.extent(i).end);
    out.removed.push_back(i);
  }
  for (std::size_t r = 0; r < owner.regions(); ++r) {
    if (owner.region_dead(r)) zero(owner.region_begin(r), owner.region_end(r));
  }
  std::erase_if(data.virtual_fixups, [&](const HkxRemoteFixup& fixup) { return owner.offset_dead(fixup.source); });
  std::erase_if(data.local_fixups, [&](const HkxLocalFixup& fixup) { return owner.offset_dead(fixup.source); });
  std::erase_if(data.global_fixups, [&](const HkxRemoteFixup& fixup) { return owner.offset_dead(fixup.source); });
  return HkxStatus::Ok;
}

namespace {

constexpr std::string_view kStringDataClass = "hkbBehaviorGraphStringData";

// Invariant: a loose region belongs to the object that reaches it first in pointer order, through other regions if need be.
std::vector<std::optional<std::size_t>> region_holders(const Ownership& owner, std::size_t data_section) {
  std::vector<std::optional<std::size_t>> holders(owner.regions());
  for (bool changed = true; changed;) {
    changed = false;
    for (const Pointer& pointer : owner.pointers()) {
      if (pointer.section != data_section || owner.object_of(pointer.destination)) continue;
      const auto region = owner.region_of(pointer.destination);
      if (!region || holders[*region]) continue;
      std::optional<std::size_t> holder = owner.object_of(pointer.source);
      if (!holder) {
        if (const auto from = owner.region_of(pointer.source)) holder = holders[*from];
      }
      if (!holder) continue;
      holders[*region] = holder;
      changed = true;
    }
  }
  return holders;
}

// Constraint: empty when the file holds no string data object; nullopt when its list does not read.
std::optional<std::vector<std::string>> symbol_names(const HkxPackfile& packfile, std::string_view field) {
  std::vector<std::string> names;
  const HkxClassLayout* layout = find_layout(kStringDataClass);
  if (layout == nullptr) return names;
  const auto member = find_member_offset(*layout, field);
  if (!member) return std::nullopt;
  const HkxSection& data = packfile.sections[packfile.data_section];
  std::map<std::uint32_t, std::uint32_t> locals;
  for (const HkxLocalFixup& fixup : data.local_fixups) locals.emplace(fixup.source, fixup.destination);
  const auto target = [&locals](std::size_t source) -> std::optional<std::size_t> {
    const auto found = locals.find(static_cast<std::uint32_t>(source));
    if (found == locals.end()) return std::nullopt;
    return found->second;
  };
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name != kStringDataClass) continue;
    const std::size_t at = object.offset + *member;
    if (at + 12 > data.data.size()) return std::nullopt;
    const std::int32_t count = read_i32(data.data, at + 8);
    if (count <= 0) return names;
    const auto run = target(at);
    if (!run) return std::nullopt;
    for (std::int32_t element = 0; element < count; ++element) {
      const auto text_at = target(*run + 8 * static_cast<std::size_t>(element));
      if (!text_at) return std::nullopt;
      const auto text = cstring_at(data.data, *text_at);
      if (!text) return std::nullopt;
      names.emplace_back(*text);
    }
    return names;
  }
  return names;
}

struct Block {
  std::size_t from;
  std::size_t size;
  std::size_t to;
};

bool holds(const Block& block, std::size_t offset) { return offset >= block.from && offset < block.from + block.size; }

std::optional<std::size_t> moved(const std::vector<Block>& blocks, std::size_t offset) {
  for (const Block& block : blocks) {
    if (holds(block, offset)) return block.to + (offset - block.from);
  }
  return std::nullopt;
}

HkxStatus refuse_paste(HkxPaste& out, HkxStatus status, std::string text) {
  out = HkxPaste{};
  out.refusal = std::move(text);
  return status;
}

std::string aims_outside(const std::string& root_name) {
  return "a pointer in the copy of " + root_name + " aims outside it, and the file pasted into has nothing to aim it at, so nothing was pasted";
}

HkxStatus check_paste_compatibility(const HkxPackfile& source, const HkxPackfile& target, const HkxSubtree& tree,
                                    const std::string& root_name, bool same_file, HkxPaste& out) {
  if (same_file) return HkxStatus::Ok;
  if (!tree.shared.empty()) {
    std::string listed;
    for (std::size_t i = 0; i < tree.shared.size() && i < 8; ++i) listed += (i == 0 ? "#" : ", #") + std::to_string(tree.shared[i]);
    if (tree.shared.size() > 8) listed += ", and more";
    return refuse_paste(out, HkxStatus::BadSection,
                        root_name + " shares " + std::to_string(tree.shared.size()) +
                            " object(s) with the rest of the file it came from, and the file being pasted into has no such "
                            "object to point at, so nothing was pasted: " + listed + ".");
  }
  for (const std::string_view field : {std::string_view("eventNames"), std::string_view("variableNames")}) {
    const auto had = symbol_names(source, field);
    const auto has = symbol_names(target, field);
    if (!had || !has || had->size() > has->size() || !std::equal(had->begin(), had->end(), has->begin())) {
      return refuse_paste(out, HkxStatus::UnsupportedLayout,
                          "the " + std::string(field) +
                              " list of the file copied from is not the start of the one in the file pasted into, and "
                              "indices are not remapped across files, so nothing was pasted");
    }
  }
  return HkxStatus::Ok;
}

HkxStatus copy_paste_blocks(const HkxPackfile& source, HkxPackfile& target, const HkxSubtree& tree,
                            const Ownership& owner, std::vector<Block>& blocks, std::size_t& object_blocks,
                            HkxPaste& out) {
  const HkxSection& from_data = source.sections[source.data_section];
  HkxSection& names = target.sections[target.class_names_section];
  HkxSection& data = target.sections[target.data_section];
  const auto append = [&](std::size_t from, std::size_t size) {
    detail::pad_filler(data.data, detail::align_to(data.data.size(), detail::kObjectAlign));
    const std::size_t to = data.data.size();
    data.data.insert(data.data.end(), from_data.data.begin() + static_cast<std::ptrdiff_t>(from),
                     from_data.data.begin() + static_cast<std::ptrdiff_t>(from + size));
    return Block{from, size, to};
  };
  for (const std::size_t index : tree.objects) {
    const HkxObjectView& object = source.objects[index];
    if (!owner.extent(index).removable) {
      return refuse_paste(out, HkxStatus::UnsupportedLayout,
                          "#" + std::to_string(index) + " is a " + detail::printable_text(object.class_name) + ", which the layout table does not size");
    }
    const auto name_at = detail::ensure_class_name(names, object.class_name, object.signature);
    if (!name_at) {
      return refuse_paste(out, HkxStatus::BadClassName,
                          "the file pasted into names " + detail::printable_text(object.class_name) + " with another signature");
    }
    blocks.push_back(append(object.offset, owner.extent(index).end - object.offset));
    data.virtual_fixups.push_back({static_cast<std::uint32_t>(blocks.back().to),
                                   static_cast<std::uint32_t>(target.class_names_section),
                                   static_cast<std::uint32_t>(*name_at)});
  }
  object_blocks = blocks.size();
  std::vector<bool> queued(owner.regions(), false);
  for (std::size_t next = 0; next < blocks.size(); ++next) {
    const Block block = blocks[next];
    for (const Pointer& pointer : owner.pointers()) {
      if (pointer.section != source.data_section || !holds(block, pointer.source) || owner.object_of(pointer.destination)) continue;
      const auto region = owner.region_of(pointer.destination);
      if (!region || queued[*region]) continue;
      queued[*region] = true;
      const std::size_t begin = owner.region_begin(*region);
      std::size_t size = owner.region_end(*region) - begin;
      if (const auto holder = owner.object_of(pointer.source)) {
        const HkxObjectView& object = source.objects[*holder];
        if (const HkxClassLayout* layout = find_layout(object.class_name, object.signature)) {
          size = std::max(size, owner.live_region_bytes(source, pointer, object, *layout));
        }
      }
      blocks.push_back(append(begin, std::min(size, from_data.data.size() - begin)));
    }
  }
  return HkxStatus::Ok;
}

HkxStatus remap_paste_fixups(const HkxPackfile& source, HkxPackfile& target, const std::vector<Block>& blocks,
                             const std::string& root_name, bool same_file, std::size_t& pointers, HkxPaste& out) {
  const HkxSection& from_data = source.sections[source.data_section];
  HkxSection& data = target.sections[target.data_section];
  for (const HkxLocalFixup& fixup : from_data.local_fixups) {
    for (const Block& block : blocks) {
      if (!holds(block, fixup.source)) continue;
      auto destination = moved(blocks, fixup.destination);
      if (!destination && same_file) destination = fixup.destination;
      if (!destination) return refuse_paste(out, HkxStatus::BadSection, aims_outside(root_name));
      data.local_fixups.push_back({static_cast<std::uint32_t>(block.to + (fixup.source - block.from)),
                                   static_cast<std::uint32_t>(*destination)});
    }
  }
  for (const HkxRemoteFixup& fixup : from_data.global_fixups) {
    for (const Block& block : blocks) {
      if (!holds(block, fixup.source)) continue;
      const bool into_data = fixup.section == source.data_section;
      auto destination = into_data ? moved(blocks, fixup.destination) : std::optional<std::size_t>{};
      if (destination) ++pointers;
      else if (same_file) destination = fixup.destination;
      else return refuse_paste(out, HkxStatus::BadSection, aims_outside(root_name));
      data.global_fixups.push_back({static_cast<std::uint32_t>(block.to + (fixup.source - block.from)),
                                    static_cast<std::uint32_t>(into_data ? target.data_section : fixup.section),
                                    static_cast<std::uint32_t>(*destination)});
    }
  }
  return HkxStatus::Ok;
}

HkxStatus paste_into(std::span<const std::byte> from_bytes, std::size_t root, std::span<const std::byte> into_bytes,
                     bool same_file, HkxPaste& out) {
  out = HkxPaste{};
  HkxPackfile source, target;
  if (const auto s = read_packfile(from_bytes, source); s != HkxStatus::Ok) return refuse_paste(out, s, "the file copied from does not read");
  if (const auto s = read_packfile(into_bytes, target); s != HkxStatus::Ok) return refuse_paste(out, s, "the file pasted into does not read");
  const std::string root_name = "#" + std::to_string(root);
  HkxSubtree tree;
  if (const auto s = subtree_of(source, root, tree); s != HkxStatus::Ok) {
    return refuse_paste(out, s, s == HkxStatus::MissingObject ? root_name + " is outside the object list" : "the object list does not match the data section's object table");
  }
  if (const auto s = check_paste_compatibility(source, target, tree, root_name, same_file, out); s != HkxStatus::Ok) return s;
  const Ownership owner(source);
  std::vector<Block> blocks;
  std::size_t object_blocks = 0, pointers = 0;
  if (const auto s = copy_paste_blocks(source, target, tree, owner, blocks, object_blocks, out); s != HkxStatus::Ok) return s;
  if (const auto s = remap_paste_fixups(source, target, blocks, root_name, same_file, pointers, out); s != HkxStatus::Ok) return s;
  const std::size_t before = target.objects.size();
  std::vector<std::byte> written;
  if (const auto s = rewrite_packfile(into_bytes, target, written); s != HkxStatus::Ok) return refuse_paste(out, s, "the file with the copy could not be laid out");
  HkxPackfile after;
  if (read_packfile(written, after) != HkxStatus::Ok || after.objects.size() != before + object_blocks) {
    return refuse_paste(out, HkxStatus::BadSection, "the file with the copy does not read back with the copied objects");
  }
  for (std::size_t k = 0; k < object_blocks; ++k) {
    const HkxObjectView& copy = after.objects[before + k];
    const HkxObjectView& original = source.objects[tree.objects[k]];
    if (copy.offset != blocks[k].to || copy.class_name != original.class_name || copy.signature != original.signature) {
      return refuse_paste(out, HkxStatus::BadSection, "the file with the copy does not read back with the copied objects");
    }
    out.copies.push_back(before + k);
    if (tree.objects[k] == root) out.root = before + k;
  }
  out.bytes = std::move(written);
  out.pointers = pointers;
  return HkxStatus::Ok;
}

}  // namespace

HkxStatus subtree_of(const HkxPackfile& packfile, std::size_t root, HkxSubtree& out) {
  out = HkxSubtree{};
  if (packfile.data_section >= packfile.sections.size() ||
      packfile.objects.size() != packfile.sections[packfile.data_section].virtual_fixups.size()) {
    return HkxStatus::BadSection;
  }
  if (root >= packfile.objects.size()) return HkxStatus::MissingObject;
  const Ownership owner(packfile);
  const auto holders = region_holders(owner, packfile.data_section);
  const std::size_t count = owner.objects();
  std::vector<std::vector<std::size_t>> outs(count);
  std::vector<std::vector<std::size_t>> preds(count);
  for (const Pointer& pointer : owner.pointers()) {
    if (pointer.section != packfile.data_section) continue;
    const auto to = owner.object_of(pointer.destination);
    if (!to || owner.extent(*to).begin != pointer.destination) continue;
    std::optional<std::size_t> from = owner.object_of(pointer.source);
    if (!from) {
      if (const auto region = owner.region_of(pointer.source)) from = holders[*region];
    }
    if (!from || *from == *to) continue;
    outs[*from].push_back(*to);
    preds[*to].push_back(*from);
  }
  std::vector<bool> owned(count, false);
  owned[root] = true;
  const auto all_owned = [&owned](const std::vector<std::size_t>& list) {
    return std::all_of(list.begin(), list.end(), [&owned](std::size_t index) { return owned[index]; });
  };
  for (bool grew = true; grew;) {
    grew = false;
    for (std::size_t from = 0; from < count; ++from) {
      if (!owned[from]) continue;
      for (const std::size_t to : outs[from]) {
        if (owned[to] || !all_owned(preds[to])) continue;
        owned[to] = true;
        grew = true;
      }
    }
  }
  out.root = root;
  for (std::size_t i = 0; i < count; ++i) {
    if (owned[i]) out.objects.push_back(i);
  }
  for (const std::size_t from : out.objects) {
    for (const std::size_t to : outs[from]) {
      if (!owned[to]) out.shared.push_back(to);
    }
  }
  std::sort(out.shared.begin(), out.shared.end());
  out.shared.erase(std::unique(out.shared.begin(), out.shared.end()), out.shared.end());
  return HkxStatus::Ok;
}

HkxStatus paste_subtree(std::span<const std::byte> bytes, std::size_t root, HkxPaste& out) {
  return paste_into(bytes, root, bytes, true, out);
}

HkxStatus paste_subtree(std::span<const std::byte> from, std::size_t root, std::span<const std::byte> into, HkxPaste& out) {
  return paste_into(from, root, into, false, out);
}

}  // namespace fo4::hkx

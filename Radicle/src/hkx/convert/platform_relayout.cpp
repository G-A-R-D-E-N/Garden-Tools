#include "fo4/hkx/platform_layout.hpp"

#include "packfile_image.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace fo4::hkx {
namespace {

using namespace packfile_image;

const HkxPlatformClass* find_class(std::string_view name) {
  const auto classes = platform_classes();
  const auto at = std::lower_bound(classes.begin(), classes.end(), name,
                                   [](const HkxPlatformClass& entry, std::string_view wanted) { return entry.name < wanted; });
  return at != classes.end() && at->name == name ? &*at : nullptr;
}

const HkxPlatformClass& element_of(const HkxPlatformMember& member) {
  const HkxPlatformClass* found = find_class(member.element);
  if (found == nullptr) refuse("the layout table lost element class " + std::string(member.element));
  return *found;
}

struct Typed {
  const HkxPlatformClass* shape{nullptr};
  std::size_t count{0};
};

struct RelativeArray {
  std::size_t field{0};
  std::size_t bytes{0};
  std::size_t data{0};
};

class Mover {
 public:
  Mover(const Bytes& data, const std::map<std::uint32_t, std::uint32_t>& pointers, HkxPlatform source)
      : data_(data), pointers_(pointers), from_ps4_(source == HkxPlatform::Ps4) {}

  void add(std::size_t start, const HkxPlatformClass& shape, std::size_t count) {
    const std::size_t stride = source_size(shape);
    if (stride == 0 || start >= data_.size() || count > (data_.size() - start) / stride) {
      refuse(std::string(shape.name) + " data runs past the end of the data section");
    }
    const auto [at, fresh] = typed_.emplace(start, Typed{&shape, count});
    if (fresh) {
      pending_.push_back(start);
    } else if (at->second.shape != &shape || at->second.count != count) {
      refuse("two different blocks start at data offset " + std::to_string(start));
    }
  }

  void discover() {
    while (!pending_.empty()) {
      const std::size_t start = pending_.back();
      pending_.pop_back();
      const Typed block = typed_.at(start);
      for (std::size_t i = 0; i < block.count; ++i) scan(start, start + i * source_size(*block.shape), *block.shape);
    }
    std::size_t end = 0;
    for (const auto& [start, block] : typed_) {
      if (start < end) refuse("two blocks overlap at data offset " + std::to_string(start));
      end = start + block.count * source_size(*block.shape);
    }
  }

  void emit(std::uint32_t contents) {
    std::set<std::size_t> cuts{0};
    for (const auto& entry : typed_) cuts.insert(entry.first);
    const auto cut_at = [&](std::size_t at) {
      if (at < data_.size() && !inside_block(at)) cuts.insert(at);
    };
    for (const auto& entry : pointers_) cut_at(entry.second);
    cut_at(contents);

    for (auto cut = cuts.begin(); cut != cuts.end(); ++cut) {
      const std::size_t begin = *cut;
      const std::size_t next = std::next(cut) == cuts.end() ? data_.size() : *std::next(cut);
      std::size_t at = out_.size();
      while (at % 16 != begin % 16) ++at;
      out_.resize(at, std::byte{0});
      moved_.emplace(begin, at);
      const auto block = typed_.find(begin);
      if (block == typed_.end() || !block->second.shape->differs) {
        append(begin, next);
        continue;
      }
      rebuild(begin, next, at, block->second);
    }
  }

  std::uint32_t move(std::size_t old) const {
    if (old >= data_.size()) return static_cast<std::uint32_t>(out_.size());
    auto segment = moved_.upper_bound(old);
    --segment;
    const auto [begin, at] = *segment;
    const auto block = typed_.find(begin);
    if (block == typed_.end() || !block->second.shape->differs) return static_cast<std::uint32_t>(at + (old - begin));
    const HkxPlatformClass& shape = *block->second.shape;
    const std::size_t length = block->second.count * source_size(shape);
    const std::size_t inner = old - begin;
    if (inner >= length) {
      const auto tail = tails_.find(begin);
      if (tail == tails_.end()) refuse("a pointer leads into the padding after " + std::string(shape.name));
      return static_cast<std::uint32_t>(at + tail->second + (inner - length));
    }
    const std::size_t stride = source_size(shape);
    return static_cast<std::uint32_t>(at + inner / stride * target_size(shape) + move_member(shape, inner % stride));
  }

  Bytes take() { return std::move(out_); }

 private:
  std::size_t source_size(const HkxPlatformClass& shape) const { return from_ps4_ ? shape.ps4_size : shape.pc_size; }
  std::size_t target_size(const HkxPlatformClass& shape) const { return from_ps4_ ? shape.pc_size : shape.ps4_size; }
  std::size_t source_at(const HkxPlatformMember& member) const { return from_ps4_ ? member.ps4 : member.pc; }
  std::size_t target_at(const HkxPlatformMember& member) const { return from_ps4_ ? member.pc : member.ps4; }
  std::size_t source_width(const HkxPlatformMember& member) const { return from_ps4_ ? member.ps4_width : member.pc_width; }
  std::size_t target_width(const HkxPlatformMember& member) const { return from_ps4_ ? member.pc_width : member.ps4_width; }

  bool inside_block(std::size_t at) const {
    auto block = typed_.upper_bound(at);
    if (block == typed_.begin()) return false;
    --block;
    return at > block->first && at < block->first + block->second.count * source_size(*block->second.shape);
  }

  void scan(std::size_t block, std::size_t base, const HkxPlatformClass& shape) {
    for (const HkxPlatformMember& member : shape.members) {
      for (std::size_t i = 0; i < member.count; ++i) {
        const std::size_t at = base + source_at(member) + i * source_width(member);
        switch (member.kind) {
          case HkxPlatformMemberKind::Plain:
            break;
          case HkxPlatformMemberKind::Struct:
            scan(block, at, element_of(member));
            break;
          case HkxPlatformMemberKind::Array: {
            const std::size_t count = get32(data_, at + 8);
            if (count == 0) break;
            const auto target = pointers_.find(static_cast<std::uint32_t>(at));
            if (target == pointers_.end()) refuse("an array of " + std::string(member.element) + " has a count but no data");
            add(target->second, element_of(member), count);
            break;
          }
          case HkxPlatformMemberKind::RelArray:
            relative(block, at, member);
            break;
          case HkxPlatformMemberKind::Opaque:
            if (get32(data_, at + 8) != 0) {
              refuse(std::string(shape.name) + " holds an array whose element layout is not known");
            }
            break;
        }
      }
    }
  }

  void relative(std::size_t block, std::size_t field, const HkxPlatformMember& member) {
    const std::size_t count = get16(data_, field);
    if (count == 0) return;
    std::size_t stride = member.element_size;
    if (!member.element.empty()) {
      const HkxPlatformClass& element = element_of(member);
      const bool flat = std::all_of(element.members.begin(), element.members.end(), [](const HkxPlatformMember& inner) {
        return inner.kind == HkxPlatformMemberKind::Plain;
      });
      if (element.differs || !flat) refuse("a relative array of " + std::string(element.name) + " cannot be moved");
      stride = element.pc_size;
    }
    if (stride == 0) refuse("a relative array has an element layout that is not known");
    relatives_[block].push_back({field, count * stride, field + get16(data_, field + 2)});
  }

  void append(std::size_t from, std::size_t to) {
    out_.insert(out_.end(), data_.begin() + static_cast<std::ptrdiff_t>(from), data_.begin() + static_cast<std::ptrdiff_t>(to));
  }

  void rebuild(std::size_t begin, std::size_t next, std::size_t at, const Typed& block) {
    const HkxPlatformClass& shape = *block.shape;
    const std::size_t length = block.count * source_size(shape);
    const std::size_t rebuilt = block.count * target_size(shape);
    out_.resize(at + rebuilt, std::byte{0});
    for (std::size_t i = 0; i < block.count; ++i) {
      convert(shape, begin + i * source_size(shape), at + i * target_size(shape));
    }
    const auto relatives = relatives_.find(begin);
    if (relatives == relatives_.end()) {
      for (std::size_t i = begin + length; i < next; ++i) {
        if (data_[i] != std::byte{0} && data_[i] != std::byte{0xFF}) {
          refuse(std::string(shape.name) + " is followed by data no member describes");
        }
      }
      return;
    }
    std::size_t tail = rebuilt;
    while (tail % 16 != length % 16) ++tail;
    out_.resize(at + tail, std::byte{0});
    append(begin + length, next);
    tails_.emplace(begin, tail);
    for (const RelativeArray& array : relatives->second) {
      if (array.data < begin + length || array.data > next || array.bytes > next - array.data) {
        refuse("a relative array of " + std::string(shape.name) + " does not lie after its object");
      }
      const std::size_t field = move(array.field);
      const std::size_t data = at + tail + (array.data - begin - length);
      if (data < field || data - field > 0xFFFFu) refuse("a relative array offset does not fit 16 bits");
      out_[field + 2] = static_cast<std::byte>((data - field) & 0xFFu);
      out_[field + 3] = static_cast<std::byte>((data - field) >> 8);
    }
  }

  void convert(const HkxPlatformClass& shape, std::size_t from, std::size_t to) {
    std::vector<bool> covered(source_size(shape), false);
    for (const HkxPlatformMember& member : shape.members) {
      for (std::size_t i = 0; i < member.count; ++i) {
        const std::size_t source = source_at(member) + i * source_width(member);
        const std::size_t target = target_at(member) + i * target_width(member);
        std::fill_n(covered.begin() + static_cast<std::ptrdiff_t>(source), source_width(member), true);
        if (member.kind == HkxPlatformMemberKind::Struct && element_of(member).differs) {
          convert(element_of(member), from + source, to + target);
          continue;
        }
        std::copy_n(data_.begin() + static_cast<std::ptrdiff_t>(from + source), source_width(member),
                    out_.begin() + static_cast<std::ptrdiff_t>(to + target));
      }
    }
    for (std::size_t i = 0; i < covered.size(); ++i) {
      if (!covered[i] && data_[from + i] != std::byte{0}) {
        refuse(std::string(shape.name) + " holds data in padding at data offset " + std::to_string(from + i));
      }
    }
  }

  std::size_t move_member(const HkxPlatformClass& shape, std::size_t offset) const {
    if (offset == 0) return 0;
    for (const HkxPlatformMember& member : shape.members) {
      const std::size_t begin = source_at(member);
      const std::size_t width = source_width(member);
      if (offset < begin || offset >= begin + width * member.count) continue;
      const std::size_t item = (offset - begin) / width;
      const std::size_t within = (offset - begin) % width;
      const std::size_t base = target_at(member) + item * target_width(member);
      if (member.kind == HkxPlatformMemberKind::Struct) return base + move_member(element_of(member), within);
      return base + within;
    }
    refuse("a pointer sits on bytes no member of " + std::string(shape.name) + " covers");
  }

  const Bytes& data_;
  const std::map<std::uint32_t, std::uint32_t>& pointers_;
  bool from_ps4_;
  Bytes out_;
  std::map<std::size_t, Typed> typed_;
  std::map<std::size_t, std::vector<RelativeArray>> relatives_;
  std::map<std::size_t, std::size_t> moved_;
  std::map<std::size_t, std::size_t> tails_;
  std::vector<std::size_t> pending_;
};

void run(std::span<const std::byte> bytes, HkxPlatform target, HkxPackfileConversion& out) {
  Image image = read_image(bytes, true);
  if (image.rules[0] != std::byte{8}) refuse("PC and PS4 packfiles of this game use 8 byte pointers; this one does not");
  out.source_pointer_size = 8;
  out.target_pointer_size = 8;
  const auto version = probe_havok_version(bytes);
  if (!version || version->version != "hk_2014.1.0-r1") refuse("the PC and PS4 layouts are known for hk_2014.1.0-r1 only");
  out.source_version = version->version;
  out.target_version = version->version;
  const HkxPlatform source = image.rules[2] == std::byte{1} ? HkxPlatform::Ps4 : HkxPlatform::Pc;
  if (source == target) {
    out.bytes.assign(bytes.begin(), bytes.end());
    return;
  }

  std::size_t names_index = image.sections.size();
  std::size_t data_index = image.sections.size();
  for (std::size_t i = 0; i < image.sections.size(); ++i) {
    if (image.sections[i].tag == "__classnames__") names_index = i;
    if (image.sections[i].tag == "__data__") data_index = i;
  }
  if (names_index == image.sections.size() || data_index == image.sections.size()) {
    refuse("the packfile lacks a class name or data section");
  }
  for (std::size_t i = 0; i < image.sections.size(); ++i) {
    const Section& section = image.sections[i];
    if (!section.exports.empty() || !section.imports.empty()) refuse("the packfile has exports or imports");
    if (i == data_index) continue;
    if (!rows_of<2>(section.local, "local fixups").empty() || !rows_of<3>(section.global, "global fixups").empty() ||
        !rows_of<3>(section.virt, "virtual fixups").empty() || (i != names_index && !section.data.empty())) {
      refuse("section " + section.tag + " holds data or fixups outside __data__");
    }
  }

  Section& data = image.sections[data_index];
  auto local = rows_of<2>(data.local, "local fixups");
  auto global = rows_of<3>(data.global, "global fixups");
  auto virtuals = rows_of<3>(data.virt, "virtual fixups");
  const auto source_inside = [&](std::uint32_t at) {
    if (at > data.data.size() || data.data.size() - at < 8)
      refuse("a fixup leaves the data section");
  };
  const auto dest_inside = [&](std::size_t section, std::uint32_t at) {
    if (section >= image.sections.size())
      refuse("a global fixup names a section that does not exist");
    if (at >= image.sections[section].data.size())
      refuse("a fixup leaves the data section");
  };
  std::map<std::uint32_t, std::uint32_t> pointers;
  for (const auto& row : local) {
    source_inside(row[0]);
    dest_inside(data_index, row[1]);
    if (!pointers.emplace(row[0], row[1]).second) refuse("two fixups share one source");
  }
  for (const auto& row : global) {
    source_inside(row[0]);
    dest_inside(row[1], row[2]);
    const std::uint32_t destination = row[1] == data_index ? row[2] : static_cast<std::uint32_t>(data.data.size());
    if (!pointers.emplace(row[0], destination).second) refuse("two fixups share one source");
  }

  const auto names = parse_class_names(image.sections[names_index].data);
  Mover mover(data.data, pointers, source);
  std::set<std::string> classes;
  for (const auto& row : virtuals) {
    const auto record = names.find(row[2]);
    if (row[1] != names_index || record == names.end()) refuse("an object names no class");
    const HkxPlatformClass* shape = find_class(record->second.name);
    if (shape == nullptr) refuse("class " + record->second.name + " has no PC and PS4 layout in the metadata");
    if (shape->signature != record->second.signature) {
      refuse("class " + record->second.name + " has a different signature from the layout table");
    }
    mover.add(row[0], *shape, 1);
    classes.insert(record->second.name);
  }
  mover.discover();
  const std::uint32_t contents = image.contents_section == data_index ? image.contents_offset : 0;
  mover.emit(contents);

  for (auto& row : local) row = {mover.move(row[0]), mover.move(row[1])};
  for (auto& row : global) row = {mover.move(row[0]), row[1], row[1] == data_index ? mover.move(row[2]) : row[2]};
  for (auto& row : virtuals) row[0] = mover.move(row[0]);
  if (image.contents_section == data_index) image.contents_offset = mover.move(contents);
  data.local = bytes_of(local);
  data.global = bytes_of(global);
  data.virt = bytes_of(virtuals);
  data.data = mover.take();
  image.rules[2] = target == HkxPlatform::Ps4 ? std::byte{1} : std::byte{0};

  out.object_count = virtuals.size();
  out.relaid_out = true;
  out.relayout_classes.assign(classes.begin(), classes.end());
  out.bytes = write_image(image);
  if (target == HkxPlatform::Pc) {
    HkxPackfile check;
    if (read_packfile(out.bytes, check) != HkxStatus::Ok || check.objects.size() != out.object_count) {
      refuse("the converted file does not read back");
    }
  }
}

}

bool is_ps4_packfile(std::span<const std::byte> bytes) noexcept {
  constexpr std::array<std::byte, 8> magic{std::byte{0x57}, std::byte{0xE0}, std::byte{0xE0}, std::byte{0x57},
                                           std::byte{0x10}, std::byte{0xC0}, std::byte{0xC0}, std::byte{0x10}};
  return bytes.size() > 0x13 && std::equal(magic.begin(), magic.end(), bytes.begin()) && bytes[0x12] == std::byte{1};
}

HkxPackfileConversion convert_packfile_platform(std::span<const std::byte> bytes, HkxPlatform target) {
  HkxPackfileConversion out;
  out.evidence =
      "PC and PS4 layouts derived from HavokClassTypes.json: PS4 reuses a base class's tail padding (header layout rule byte "
      "0x12), PC does not. Not compared with a file written for a PS4.";
  try {
    run(bytes, target, out);
  } catch (const Refused& refused) {
    out.status = HkxPackfileConvertStatus::ConversionRefused;
    out.reason = refused.reason;
    out.relaid_out = false;
    out.bytes.clear();
  }
  return out;
}

}

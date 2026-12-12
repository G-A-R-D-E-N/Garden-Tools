#include "fo4/hkx/tagfile.hpp"

#include "fo4/core/error.hpp"

#include <array>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>

namespace fo4::hkx {
namespace {

constexpr std::array<std::uint8_t, 8> k_magic{0x1E, 0x0D, 0xB0, 0xCA, 0xCE, 0xFA, 0x11, 0xD0};
constexpr std::int64_t k_tag_file_info = 1, k_tag_class = 2, k_tag_object = 3, k_tag_remembered = 4, k_tag_end = 7;
constexpr std::int64_t k_version = 5;
constexpr std::int64_t k_void = 0, k_byte = 1, k_int = 2, k_real = 3, k_vec4 = 4, k_vec16 = 7, k_object = 8,
                       k_struct = 9, k_string = 10;
constexpr std::int64_t k_array = 0x10, k_tuple = 0x20, k_base = 0x0F;
constexpr int k_max_depth = 16;

[[noreturn]] void bad(const std::string& why) { throw fo4::parse_error(0, "Havok tagfile: " + why); }

struct Member {
  std::string name;
  std::int64_t kind{0};
  std::size_t tuple{0};
  std::string class_name;
};

struct Class {
  std::string name;
  std::vector<Member> members;
};

// Invariant: a struct or object keeps names[i] for items[i]; an array keeps items only.
struct Value {
  std::int64_t integer{0};
  float real{0.0f};
  std::vector<std::string> names;
  std::vector<Value> items;

  const Value* find(std::string_view name) const {
    for (std::size_t i = 0; i < names.size(); ++i) {
      if (names[i] == name) return &items[i];
    }
    return nullptr;
  }
};

struct Object {
  std::string class_name;
  Value value;
};

class Reader {
 public:
  explicit Reader(std::span<const std::byte> bytes) : bytes_(bytes), budget_(bytes.size() * 8) {}

  std::vector<Object> read() {
    if (std::memcmp(take(k_magic.size()).data(), k_magic.data(), k_magic.size()) != 0) bad("the magic does not match");
    if (integer() != k_tag_file_info) bad("the file info tag is missing");
    const auto version = integer();
    if (version != k_version) bad("version " + std::to_string(version) + " is not read");
    string();
    take(4);
    std::vector<Object> objects;
    for (auto tag = integer(); tag != k_tag_end; tag = integer()) {
      if (tag == k_tag_class) {
        declare();
      } else if (tag == k_tag_object || tag == k_tag_remembered) {
        const auto index = integer();
        if (index < 0 || static_cast<std::size_t>(index) >= classes_.size()) bad("an object names an unknown class");
        const auto& cls = classes_[static_cast<std::size_t>(index)];
        objects.push_back({cls.name, body(cls, 0)});
      } else {
        bad("unknown tag " + std::to_string(tag));
      }
    }
    if (at_ != bytes_.size()) bad("bytes follow the end tag");
    return objects;
  }

 private:
  std::span<const std::byte> take(std::size_t size) {
    if (size > bytes_.size() - at_) bad("the data ends early");
    const auto out = bytes_.subspan(at_, size);
    at_ += size;
    return out;
  }

  std::uint8_t byte() { return static_cast<std::uint8_t>(take(1)[0]); }

  float real() {
    float out = 0.0f;
    std::memcpy(&out, take(sizeof out).data(), sizeof out);
    return out;
  }

  std::int64_t integer() {
    auto next = byte();
    const bool negative = (next & 1) != 0;
    std::uint64_t value = (next >> 1) & 0x3F;
    for (int shift = 6; (next & 0x80) != 0; shift += 7) {
      if (shift > 55) bad("an integer is too long");
      next = byte();
      value |= static_cast<std::uint64_t>(next & 0x7F) << shift;
    }
    return negative ? -static_cast<std::int64_t>(value) : static_cast<std::int64_t>(value);
  }

  std::size_t count() {
    const auto value = integer();
    if (value < 0 || static_cast<std::uint64_t>(value) > bytes_.size()) bad("a count is out of range");
    return static_cast<std::size_t>(value);
  }

  void spend(std::size_t values) {
    if (values > budget_) bad("it holds more values than its size allows");
    budget_ -= values;
  }

  std::string string() {
    const auto length = integer();
    if (length <= 0) {
      const auto index = static_cast<std::uint64_t>(-length);
      if (index >= strings_.size()) bad("a string reference is out of range");
      return strings_[static_cast<std::size_t>(index)];
    }
    const auto raw = take(static_cast<std::size_t>(length));
    strings_.emplace_back(reinterpret_cast<const char*>(raw.data()), raw.size());
    return strings_.back();
  }

  void declare() {
    Class cls;
    cls.name = string();
    integer();
    const auto parent = integer();
    if (parent < 0 || static_cast<std::size_t>(parent) >= classes_.size()) bad("a class has an unknown parent");
    cls.members = classes_[static_cast<std::size_t>(parent)].members;
    for (auto left = count(); left > 0; --left) {
      Member member;
      member.name = string();
      member.kind = integer();
      if ((member.kind & k_tuple) != 0) member.tuple = count();
      const auto base = member.kind & k_base;
      if (base == k_object || base == k_struct) member.class_name = string();
      spend(1);
      cls.members.push_back(std::move(member));
    }
    spend(cls.members.size());
    classes_.push_back(std::move(cls));
  }

  const Class& named(const std::string& name) const {
    for (const auto& cls : classes_) {
      if (cls.name == name) return cls;
    }
    bad("class " + name + " is not declared");
  }

  std::vector<bool> presence(std::size_t size) {
    const auto raw = take((size + 7) / 8);
    std::vector<bool> out(size);
    for (std::size_t i = 0; i < size; ++i) out[i] = ((static_cast<unsigned>(raw[i / 8]) >> (i % 8)) & 1u) != 0;
    return out;
  }

  Value body(const Class& cls, int depth) {
    if (depth > k_max_depth) bad("structs nest too deep");
    const auto present = presence(cls.members.size());
    Value out;
    for (std::size_t i = 0; i < cls.members.size(); ++i) {
      if (!present[i]) continue;
      out.names.push_back(cls.members[i].name);
      out.items.push_back(value(cls.members[i], depth));
    }
    return out;
  }

  Value value(const Member& member, int depth) {
    const auto base = member.kind & k_base;
    Value out;
    if (base == k_void) return out;
    if ((member.kind & k_array) != 0) {
      out.items = array(member, count(), depth);
    } else if ((member.kind & k_tuple) != 0) {
      spend(member.tuple);
      for (std::size_t i = 0; i < member.tuple; ++i) out.items.push_back(single(member, depth));
    } else {
      out = single(member, depth);
    }
    return out;
  }

  Value single(const Member& member, int depth) {
    const auto base = member.kind & k_base;
    spend(1);
    Value out;
    if (base == k_byte) {
      out.integer = byte();
    } else if (base == k_int || base == k_object) {
      out.integer = integer();
    } else if (base == k_real) {
      out.real = real();
    } else if (base >= k_vec4 && base <= k_vec16) {
      take(static_cast<std::size_t>(base - k_vec4 + 1) * 16);
    } else if (base == k_struct) {
      out = body(named(member.class_name), depth + 1);
    } else if (base == k_string) {
      string();
    } else {
      bad("unknown member type " + std::to_string(member.kind));
    }
    return out;
  }

  std::vector<Value> array(const Member& member, std::size_t size, int depth) {
    const auto base = member.kind & k_base;
    spend(size);
    std::vector<Value> out(size);
    if (base == k_int) {
      integer();
      for (auto& item : out) item.integer = integer();
    } else if (base == k_vec4) {
      const auto components = integer();
      if (components != 3 && components != 4) bad("a vector array has an unknown width");
      for (std::size_t i = 0; i < size; ++i) take(static_cast<std::size_t>(components) * 4);
    } else if (base == k_struct) {
      if (depth >= k_max_depth) bad("structs nest too deep");
      const auto& cls = named(member.class_name);
      const auto present = presence(cls.members.size());
      for (std::size_t i = 0; i < cls.members.size(); ++i) {
        if (!present[i]) continue;
        const auto& column = cls.members[i];
        std::vector<Value> values;
        if ((column.kind & (k_array | k_tuple)) != 0) {
          for (std::size_t row = 0; row < size; ++row) values.push_back(value(column, depth + 1));
        } else if ((column.kind & k_base) == k_void) {
          values.resize(size);
        } else {
          values = array(column, size, depth + 1);
        }
        for (std::size_t row = 0; row < size; ++row) {
          out[row].names.push_back(column.name);
          out[row].items.push_back(std::move(values[row]));
        }
      }
    } else {
      for (auto& item : out) item = single(member, depth);
    }
    return out;
  }

  std::span<const std::byte> bytes_;
  std::size_t at_{0};
  std::size_t budget_;
  std::vector<std::string> strings_{"", ""};
  std::vector<Class> classes_{Class{}};
};

const Object* first_of(const std::vector<Object>& objects, std::string_view class_name) {
  for (const auto& object : objects) {
    if (object.class_name == class_name) return &object;
  }
  return nullptr;
}

}  // namespace

HkxTerrainCollision read_terrain_collision(std::span<const std::byte> bytes) {
  const auto objects = Reader(bytes).read();
  const auto* shape = first_of(objects, "hknpCompressedHeightFieldShape");
  if (!shape) bad("it holds no compressed height field");
  const auto& fields = shape->value;

  constexpr auto side = k_terrain_collision_side;
  const auto* width = fields.find("intSizeX");
  const auto* depth = fields.find("intSizeZ");
  const auto* storage = fields.find("storage");
  if (!width || !depth || width->integer != side - 1 || depth->integer != side - 1 || !storage ||
      storage->items.size() != side * side) {
    bad("the height field is not 33 by 33");
  }
  const auto* offset = fields.find("offset");
  const auto* scale = fields.find("scale");
  const float low = offset ? offset->real : 0.0f;
  const float step = scale ? scale->real : 0.0f;

  const auto* tags = fields.find("shapeTags");
  if (tags && tags->items.empty()) tags = nullptr;
  if (tags && tags->items.size() != side * side) bad("the material tags do not match the heights");
  const auto* properties = first_of(objects, "hknpBSMaterialProperties");
  const auto* materials = properties ? properties->value.find("MaterialA") : nullptr;

  HkxTerrainCollision out;
  out.heights.reserve(side * side);
  if (tags) out.materials.reserve(side * side);
  for (std::size_t row = side; row-- > 0;) {
    for (std::size_t column = 0; column < side; ++column) {
      const auto at = row * side + column;
      out.heights.push_back(low + static_cast<float>(storage->items[at].integer) * step);
      if (!tags) continue;
      const auto tag = tags->items[at].integer;
      std::uint32_t crc = 0;
      if (tag != 0xFFFF) {
        if (!materials || tag < 0 || static_cast<std::size_t>(tag) >= materials->items.size()) {
          bad("a material tag has no material");
        }
        const auto* found = materials->items[static_cast<std::size_t>(tag)].find("uiMaterialCRC");
        crc = found ? static_cast<std::uint32_t>(found->integer) : 0u;
      }
      out.materials.push_back(crc);
    }
  }
  return out;
}

}  // namespace fo4::hkx

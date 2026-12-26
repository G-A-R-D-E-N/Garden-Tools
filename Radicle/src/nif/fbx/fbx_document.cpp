#include "fbx_document.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace fo4::nif::fbx_detail {
namespace {

constexpr std::string_view k_magic{"Kaydara FBX Binary  \x00\x1a\x00", 23};
constexpr std::uint32_t k_min_version = 7100;
constexpr std::uint32_t k_wide_version = 7500;
constexpr std::size_t k_max_depth = 64;
constexpr std::size_t k_max_elements = 2'000'000;
constexpr std::uint64_t k_max_array_bytes = 512ULL * 1024ULL * 1024ULL;

constexpr std::array<std::uint8_t, 16> k_foot_id{0xfa, 0xbc, 0xab, 0x09, 0xd0, 0xc8, 0xd4, 0x66,
                                                 0xb1, 0x76, 0xfb, 0x83, 0x1c, 0xf7, 0x26, 0x7e};
constexpr std::array<std::uint8_t, 16> k_foot_magic{0xf8, 0x5a, 0x8c, 0x6a, 0xde, 0xf5, 0xd9, 0x7e,
                                                    0xec, 0xe9, 0x0c, 0xe3, 0x75, 0x8f, 0x29, 0x0b};

static_assert(std::endian::native == std::endian::little);

[[noreturn]] void fail(const std::string& what) { throw std::runtime_error("FBX file is damaged: " + what); }

class Reader {
public:
  explicit Reader(std::span<const std::byte> data) : data_(data) {}

  std::size_t position() const { return position_; }
  std::size_t size() const { return data_.size(); }

  std::span<const std::byte> take(std::uint64_t count) {
    if (count > data_.size() - position_) fail("a record runs past the end of the file");
    const auto out = data_.subspan(position_, static_cast<std::size_t>(count));
    position_ += static_cast<std::size_t>(count);
    return out;
  }

  template <class T> T number() {
    T value{};
    std::memcpy(&value, take(sizeof(T)).data(), sizeof(T));
    return value;
  }

private:
  std::span<const std::byte> data_;
  std::size_t position_{0};
};

class Parser {
public:
  Parser(std::span<const std::byte> data, bool wide) : reader_(data), wide_(wide) {}

  Reader& reader() { return reader_; }

  bool record(Element& out, std::size_t limit, std::size_t depth) {
    const std::size_t start = reader_.position();
    const std::uint64_t end = offset();
    const std::uint64_t count = offset();
    const std::uint64_t length = offset();
    const auto name_length = reader_.number<std::uint8_t>();
    if (end == 0) return false;
    if (depth > k_max_depth) fail("records are nested too deeply");
    if (++elements_ > k_max_elements) fail("there are too many records");
    if (end <= start || end > limit) fail("a record has an end offset outside its parent");
    const auto name = reader_.take(name_length);
    out.id.assign(reinterpret_cast<const char*>(name.data()), name.size());
    const std::size_t props_start = reader_.position();
    if (length > end || props_start > end - length || count > length) fail("a property list is too long");
    out.props.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(count, 64)));
    for (std::uint64_t i = 0; i < count; ++i) out.props.push_back(value());
    if (reader_.position() != props_start + length) fail("a property list has the wrong length");
    if (reader_.position() == end) return true;
    while (reader_.position() < end) {
      Element child;
      if (!record(child, static_cast<std::size_t>(end), depth + 1)) break;
      out.children.push_back(std::move(child));
    }
    if (reader_.position() != end) fail("a record does not end where it says");
    return true;
  }

private:
  std::uint64_t offset() {
    return wide_ ? reader_.number<std::uint64_t>() : std::uint64_t{reader_.number<std::uint32_t>()};
  }

  std::vector<std::byte> blob() {
    const auto length = reader_.number<std::uint32_t>();
    const auto bytes = reader_.take(length);
    return {bytes.begin(), bytes.end()};
  }

  template <class T> std::vector<T> array() {
    const auto length = reader_.number<std::uint32_t>();
    const auto encoding = reader_.number<std::uint32_t>();
    const auto packed_length = reader_.number<std::uint32_t>();
    const std::uint64_t bytes = std::uint64_t{length} * sizeof(T);
    if (bytes > k_max_array_bytes - array_bytes_) fail("arrays are larger than the import budget");
    array_bytes_ += bytes;
    const auto packed = reader_.take(packed_length);
    if (encoding == 0) {
      if (packed_length != bytes) fail("an array has the wrong length");
      std::vector<T> out(length);
      if (length != 0) std::memcpy(out.data(), packed.data(), packed.size());
      return out;
    }
    if (encoding != 1) fail("an array uses an unknown encoding");
    if (bytes / 1032 > packed.size()) fail("a compressed array is shorter than its size allows");
    std::vector<T> out(length);
    std::uint8_t empty = 0;
    uLongf inflated = static_cast<uLongf>(bytes);
    auto* target = length == 0 ? &empty : reinterpret_cast<Bytef*>(out.data());
    if (uncompress(target, &inflated, reinterpret_cast<const Bytef*>(packed.data()),
                   static_cast<uLong>(packed.size())) != Z_OK ||
        inflated != bytes) {
      fail("a compressed array does not inflate to its size");
    }
    return out;
  }

  Value value() {
    const auto type = static_cast<char>(reader_.number<std::uint8_t>());
    switch (type) {
      case 'Z': return reader_.number<std::int8_t>();
      case 'Y': return reader_.number<std::int16_t>();
      case 'B': return reader_.number<std::uint8_t>() != 0;
      case 'C': return static_cast<char>(reader_.number<std::uint8_t>());
      case 'I': return reader_.number<std::int32_t>();
      case 'F': return reader_.number<float>();
      case 'D': return reader_.number<double>();
      case 'L': return reader_.number<std::int64_t>();
      case 'R': return Raw{blob()};
      case 'S': {
        const auto bytes = blob();
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      }
      case 'b': return Bools{array<std::uint8_t>()};
      case 'c': return array<std::int8_t>();
      case 'i': return array<std::int32_t>();
      case 'l': return array<std::int64_t>();
      case 'f': return array<float>();
      case 'd': return array<double>();
      default: fail("a property has an unknown type");
    }
  }

  Reader reader_;
  bool wide_;
  std::size_t elements_{0};
  std::uint64_t array_bytes_{0};
};

class Writer {
public:
  void raw(const void* data, std::size_t count) {
    const auto* first = static_cast<const std::byte*>(data);
    out_.insert(out_.end(), first, first + count);
  }
  template <class T> void number(T scalar) { raw(&scalar, sizeof(T)); }
  void zeros(std::size_t count) { out_.insert(out_.end(), count, std::byte{0}); }
  void patch(std::size_t at, std::size_t amount) {
    if (amount > std::numeric_limits<std::uint32_t>::max()) {
      throw std::runtime_error("the scene is too large for an FBX 7.4 file");
    }
    const auto narrow = static_cast<std::uint32_t>(amount);
    std::memcpy(out_.data() + at, &narrow, sizeof(narrow));
  }
  std::size_t size() const { return out_.size(); }
  std::vector<std::byte> release() { return std::move(out_); }

  template <class T> void array(char type, const std::vector<T>& values) {
    number(type);
    number(static_cast<std::uint32_t>(values.size()));
    number(std::uint32_t{0});
    number(static_cast<std::uint32_t>(values.size() * sizeof(T)));
    if (!values.empty()) raw(values.data(), values.size() * sizeof(T));
  }

  void value(const Value& item) {
    std::visit(
        [this](const auto& held) {
          using T = std::decay_t<decltype(held)>;
          if constexpr (std::is_same_v<T, bool>) {
            number('B');
            number(static_cast<std::uint8_t>(held ? 1 : 0));
          } else if constexpr (std::is_same_v<T, char>) {
            number('C');
            number(held);
          } else if constexpr (std::is_same_v<T, std::int8_t>) {
            number('Z');
            number(held);
          } else if constexpr (std::is_same_v<T, std::int16_t>) {
            number('Y');
            number(held);
          } else if constexpr (std::is_same_v<T, std::int32_t>) {
            number('I');
            number(held);
          } else if constexpr (std::is_same_v<T, std::int64_t>) {
            number('L');
            number(held);
          } else if constexpr (std::is_same_v<T, float>) {
            number('F');
            number(held);
          } else if constexpr (std::is_same_v<T, double>) {
            number('D');
            number(held);
          } else if constexpr (std::is_same_v<T, std::string>) {
            number('S');
            number(static_cast<std::uint32_t>(held.size()));
            raw(held.data(), held.size());
          } else if constexpr (std::is_same_v<T, Raw>) {
            number('R');
            number(static_cast<std::uint32_t>(held.bytes.size()));
            raw(held.bytes.data(), held.bytes.size());
          } else if constexpr (std::is_same_v<T, Bools>) {
            array('b', held.values);
          } else if constexpr (std::is_same_v<T, std::vector<std::int8_t>>) {
            array('c', held);
          } else if constexpr (std::is_same_v<T, std::vector<std::int32_t>>) {
            array('i', held);
          } else if constexpr (std::is_same_v<T, std::vector<std::int64_t>>) {
            array('l', held);
          } else if constexpr (std::is_same_v<T, std::vector<float>>) {
            array('f', held);
          } else {
            array('d', held);
          }
        },
        item);
  }

  void element(const Element& node, bool last) {
    const std::size_t header = size();
    zeros(12);
    number(static_cast<std::uint8_t>(node.id.size()));
    raw(node.id.data(), node.id.size());
    const std::size_t props_start = size();
    for (const auto& prop : node.props) value(prop);
    const std::size_t props_length = size() - props_start;
    const bool always = node.id == "AnimationStack" || node.id == "AnimationLayer";
    if (!node.children.empty()) {
      list(node.children);
    } else if ((node.props.empty() && !last) || always) {
      zeros(13);
    }
    patch(header, size());
    patch(header + 4, node.props.size());
    patch(header + 8, props_length);
  }

  void list(const std::vector<Element>& elements) {
    for (std::size_t i = 0; i < elements.size(); ++i) element(elements[i], i + 1 == elements.size());
    zeros(13);
  }

private:
  std::vector<std::byte> out_;
};

}

const Element* Element::child(std::string_view name) const {
  const auto found = std::find_if(children.begin(), children.end(), [&](const Element& e) { return e.id == name; });
  return found == children.end() ? nullptr : &*found;
}

Document parse_document(std::span<const std::byte> bytes) {
  const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  if (!text.starts_with(k_magic)) {
    if (text.substr(0, 4096).find("FBXHeaderExtension") != std::string_view::npos) {
      throw std::runtime_error("ASCII FBX is not supported; save it as a binary FBX");
    }
    throw std::runtime_error("this is not a binary FBX file");
  }
  std::uint32_t version = 0;
  if (bytes.size() < k_magic.size() + sizeof(version)) fail("the header is cut short");
  std::memcpy(&version, bytes.data() + k_magic.size(), sizeof(version));
  if (version < k_min_version) {
    throw std::runtime_error("FBX version " + std::to_string(version) + " is not supported; save it as FBX 7.4 or later");
  }
  Parser parser(bytes, version >= k_wide_version);
  parser.reader().take(k_magic.size() + sizeof(version));
  Document document;
  document.version = version;
  while (parser.reader().position() < parser.reader().size()) {
    Element element;
    if (!parser.record(element, parser.reader().size(), 1)) break;
    document.root.children.push_back(std::move(element));
  }
  return document;
}

std::vector<std::byte> write_document(const Element& root, std::uint32_t version) {
  if (version >= k_wide_version) throw std::invalid_argument("write_document writes FBX below 7.5 only");
  Writer writer;
  writer.raw(k_magic.data(), k_magic.size());
  writer.number(version);
  writer.list(root.children);
  writer.raw(k_foot_id.data(), k_foot_id.size());
  writer.zeros(4);
  std::size_t padding = ((writer.size() + 15U) & ~std::size_t{15}) - writer.size();
  if (padding == 0) padding = 16;
  writer.zeros(padding);
  writer.number(version);
  writer.zeros(120);
  writer.raw(k_foot_magic.data(), k_foot_magic.size());
  return writer.release();
}

}

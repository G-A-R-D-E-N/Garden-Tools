#include "fo4/core/exe_settings.hpp"

#include <bit>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace fo4::core {
namespace {

constexpr std::uint32_t kExecutable = 0x20000000;
constexpr std::size_t kMaxText = 4096;
// PE/COFF limit for the Windows loader; from_rva walks every section on each lookup.
constexpr std::uint16_t kMaxSections = 96;

struct Section {
  std::uint32_t rva;
  std::uint32_t size;
  std::uint32_t offset;
  bool executable;
};

struct Image {
  std::span<const std::byte> bytes;
  std::uint64_t base{};
  std::vector<Section> sections;

  template <class T>
  std::optional<T> at_offset(std::size_t offset) const {
    if (offset > bytes.size() || bytes.size() - offset < sizeof(T)) return std::nullopt;
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
  }

  std::span<const std::byte> from_rva(std::uint64_t rva) const {
    for (const auto& section : sections) {
      if (rva >= section.rva && rva - section.rva < section.size) {
        const auto skip = static_cast<std::size_t>(rva - section.rva);
        return bytes.subspan(section.offset + skip, section.size - skip);
      }
    }
    return {};
  }

  std::span<const std::byte> from_address(std::uint64_t address) const {
    return address < base ? std::span<const std::byte>{} : from_rva(address - base);
  }

  template <class T>
  std::optional<T> at_address(std::uint64_t address) const {
    const auto view = from_address(address);
    if (view.size() < sizeof(T)) return std::nullopt;
    T value;
    std::memcpy(&value, view.data(), sizeof(T));
    return value;
  }
};

std::optional<std::string_view> c_string(std::span<const std::byte> view) {
  if (view.empty()) return std::nullopt;
  const auto* begin = reinterpret_cast<const char*>(view.data());
  const auto limit = view.size() < kMaxText ? view.size() : kMaxText;
  const auto* end = static_cast<const char*>(std::memchr(begin, 0, limit));
  if (end == nullptr) return std::nullopt;
  return std::string_view(begin, static_cast<std::size_t>(end - begin));
}

std::optional<Image> read_headers(std::span<const std::byte> bytes) {
  Image image{.bytes = bytes, .base = 0, .sections = {}};
  if (image.at_offset<std::uint16_t>(0) != std::uint16_t{0x5a4d}) return std::nullopt;
  const auto pe = image.at_offset<std::uint32_t>(0x3c);
  if (!pe || image.at_offset<std::uint32_t>(*pe) != std::uint32_t{0x4550}) return std::nullopt;
  const auto count = image.at_offset<std::uint16_t>(std::size_t{*pe} + 6);
  const auto optional_size = image.at_offset<std::uint16_t>(std::size_t{*pe} + 20);
  const std::size_t optional = std::size_t{*pe} + 24;
  const auto base = image.at_offset<std::uint64_t>(optional + 24);
  if (!count || *count > kMaxSections || !optional_size || !base || image.at_offset<std::uint16_t>(optional) != std::uint16_t{0x20b}) {
    return std::nullopt;
  }
  image.base = *base;
  for (std::size_t i = 0; i < *count; ++i) {
    const std::size_t header = optional + *optional_size + i * 40;
    const auto virtual_size = image.at_offset<std::uint32_t>(header + 8);
    const auto rva = image.at_offset<std::uint32_t>(header + 12);
    const auto raw_size = image.at_offset<std::uint32_t>(header + 16);
    const auto raw_offset = image.at_offset<std::uint32_t>(header + 20);
    const auto flags = image.at_offset<std::uint32_t>(header + 36);
    if (!virtual_size || !rva || !raw_size || !raw_offset || !flags) return std::nullopt;
    const auto size = *virtual_size != 0 && *virtual_size < *raw_size ? *virtual_size : *raw_size;
    if (*raw_offset > bytes.size() || bytes.size() - *raw_offset < size) return std::nullopt;
    image.sections.push_back({*rva, size, *raw_offset, (*flags & kExecutable) != 0});
  }
  return image;
}

bool is_setting_vtable(const Image& image, std::uint64_t vtable) {
  const auto locator = image.at_address<std::uint64_t>(vtable - 8);
  if (!locator || *locator < image.base) return false;
  const auto signature = image.at_address<std::uint32_t>(*locator);
  const auto type_rva = image.at_address<std::uint32_t>(*locator + 12);
  const auto self_rva = image.at_address<std::uint32_t>(*locator + 20);
  if (signature != std::uint32_t{1} || !type_rva || !self_rva || *self_rva != *locator - image.base) return false;
  const auto name = c_string(image.from_rva(std::uint64_t{*type_rva} + 16));
  return name && (*name == ".?AVSetting@@" ||
                  (name->starts_with(".?AV?$SettingT@V") && name->ends_with("SettingCollection@@@@")));
}

std::optional<ExeSettingType> type_of(char prefix) {
  switch (prefix) {
    case 'b': return ExeSettingType::boolean;
    case 'c': return ExeSettingType::character;
    case 'h': return ExeSettingType::unsigned_character;
    case 'i': return ExeSettingType::integer;
    case 'u': return ExeSettingType::unsigned_integer;
    case 'f': return ExeSettingType::floating;
    case 's':
    case 'S': return ExeSettingType::string;
    case 'r': return ExeSettingType::rgb;
    case 'a': return ExeSettingType::rgba;
    default: return std::nullopt;
  }
}

std::optional<ExeSetting> decode(const Image& image, ExeSettingType type, std::uint64_t value) {
  const auto low = static_cast<std::uint32_t>(value);
  const auto byte = static_cast<std::uint8_t>(value);
  ExeSetting setting{.type = type, .number = 0.0, .text = {}};
  switch (type) {
    case ExeSettingType::boolean: setting.number = byte != 0; break;
    case ExeSettingType::character: setting.number = static_cast<std::int8_t>(byte); break;
    case ExeSettingType::unsigned_character: setting.number = byte; break;
    case ExeSettingType::integer: setting.number = static_cast<std::int32_t>(low); break;
    case ExeSettingType::floating: setting.number = std::bit_cast<float>(low); break;
    case ExeSettingType::string: {
      if (value == 0) break;
      const auto text = c_string(image.from_address(value));
      if (!text) return std::nullopt;
      setting.text = *text;
      break;
    }
    default: setting.number = low; break;
  }
  return setting;
}

std::string folded(std::string_view name) {
  std::string key(name);
  for (auto& c : key) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return key;
}

}  // namespace

std::optional<ExeSettings> ExeSettings::parse(std::span<const std::byte> bytes) {
  const auto image = read_headers(bytes);
  if (!image) return std::nullopt;
  ExeSettings result;
  std::unordered_map<std::uint64_t, bool> vtables;
  std::size_t scanned = 0;
  for (const auto& section : image->sections) {
    if (section.executable) continue;
    // Constraint: overlapping section headers must not multiply the scan past the file size.
    scanned += section.size;
    if (scanned > bytes.size()) return std::nullopt;
    for (std::size_t at = (8 - section.rva % 8) % 8; at + 24 <= section.size; at += 8) {
      std::uint64_t object[3];
      std::memcpy(object, bytes.data() + section.offset + at, sizeof(object));
      const auto [vtable, value, name_address] = object;
      if (vtable < image->base || name_address < image->base) continue;
      auto cached = vtables.find(vtable);
      if (cached == vtables.end()) cached = vtables.emplace(vtable, is_setting_vtable(*image, vtable)).first;
      if (!cached->second) continue;
      const auto name = c_string(image->from_address(name_address));
      if (!name || name->empty()) continue;
      const auto type = type_of(name->front());
      if (!type) continue;
      auto setting = decode(*image, *type, value);
      const auto [entry, inserted] = result.settings_.try_emplace(folded(*name), setting);
      if (!inserted && entry->second != setting) entry->second.reset();
    }
  }
  if (result.settings_.empty()) return std::nullopt;
  return result;
}

const ExeSetting* ExeSettings::find(std::string_view name) const {
  const auto entry = settings_.find(folded(name));
  return entry == settings_.end() || !entry->second ? nullptr : &*entry->second;
}

}  // namespace fo4::core

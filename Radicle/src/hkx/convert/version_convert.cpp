#include "fo4/hkx/version_convert.hpp"

#include "fo4/hkx/layout.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <set>

namespace fo4::hkx {
namespace {

constexpr std::uint32_t kPackfileMagic0 = 0x57E0E057u;
constexpr std::uint32_t kPackfileMagic1 = 0x10C0C010u;
constexpr std::uint32_t kTagChunkSizeMask = 0x3FFFFFFFu;

std::uint32_t read_le32(std::span<const std::byte> bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (i * 8u);
  }
  return value;
}

std::uint32_t read_be32(std::span<const std::byte> bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value = (value << 8u) | static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i]));
  }
  return value;
}

bool tag_equals(std::span<const std::byte> bytes, std::size_t at, std::string_view tag) {
  if (at + tag.size() > bytes.size()) return false;
  return std::memcmp(bytes.data() + at, tag.data(), tag.size()) == 0;
}

std::optional<std::uint32_t> parse_uint(std::string_view text) {
  if (text.empty() || text.size() > 5) return std::nullopt;
  std::uint32_t value = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return std::nullopt;
    value = value * 10u + static_cast<std::uint32_t>(ch - '0');
  }
  return value;
}

std::optional<HkxParsedVersion> parse_sdkv_digits(std::string_view token) {
  if (token.size() != 8) return std::nullopt;
  const auto year = parse_uint(token.substr(0, 4));
  const auto major = parse_uint(token.substr(4, 2));
  const auto minor = parse_uint(token.substr(6, 2));
  if (!year || !major || !minor || *year < 2000u || *major > 99u || *minor > 99u) return std::nullopt;
  HkxParsedVersion out;
  out.year = static_cast<std::uint16_t>(*year);
  out.major = static_cast<std::uint8_t>(*major);
  out.minor = static_cast<std::uint8_t>(*minor);
  out.raw = std::string(token);
  return out;
}

void probe_tagfile_sdkv(std::span<const std::byte> bytes, HkxContainerProbe& out) {
  const std::uint32_t root_size = read_be32(bytes, 0) & kTagChunkSizeMask;
  const std::size_t limit = root_size >= 8 ? std::min<std::size_t>(bytes.size(), root_size) : bytes.size();
  std::size_t at = 8;
  while (at + 8 <= limit) {
    const std::uint32_t chunk_size = read_be32(bytes, at) & kTagChunkSizeMask;
    if (chunk_size < 8 || chunk_size > limit - at) break;
    if (tag_equals(bytes, at + 4, "SDKV") && chunk_size >= 16) {
      std::string token;
      token.reserve(8);
      for (std::size_t i = 0; i < 8; ++i) {
        token.push_back(static_cast<char>(std::to_integer<unsigned char>(bytes[at + 8 + i])));
      }
      out.version = std::move(token);
      out.version_offset = at + 8;
      out.parsed = parse_havok_version(out.version);
      return;
    }
    at += chunk_size;
  }
}

void check_references(const HkxValue& value, std::uint64_t owner, const std::string& member,
                      const HkxSemanticDocument& document, std::vector<HkxConversionDiagnostic>& diagnostics) {
  switch (value.kind) {
    case HkxValue::Kind::Reference:
      if (value.target && !document.objects.contains(*value.target)) {
        diagnostics.push_back({HkxDiagnosticLevel::Error, owner, member,
                               "dangling reference to missing object " + std::to_string(*value.target)});
      }
      return;
    case HkxValue::Kind::Array:
      for (std::size_t i = 0; i < value.items.size(); ++i) {
        check_references(value.items[i], owner, member + "[" + std::to_string(i) + "]", document, diagnostics);
      }
      return;
    case HkxValue::Kind::Struct:
      for (std::size_t i = 0; i < value.items.size(); ++i) {
        const std::string name = i < value.names.size() ? value.names[i] : std::string{};
        check_references(value.items[i], owner, member + "." + name, document, diagnostics);
      }
      return;
    default:
      return;
  }
}

void sort_unique(std::vector<std::string>& items) {
  std::sort(items.begin(), items.end());
  items.erase(std::unique(items.begin(), items.end()), items.end());
}

bool collect_embedded_classes(const HkxClassLayout& layout, std::vector<std::string>& out) {
  for (const HkxMemberLayout& member : all_members(layout)) {
    if (!member.written) continue;
    const bool is_struct_member = member.kind == HkxFieldKind::Struct;
    const bool is_struct_array =
        (member.kind == HkxFieldKind::Array || member.kind == HkxFieldKind::RelArray) &&
        member.element == HkxFieldKind::Struct;
    const bool is_fixed_struct_array = member.type.starts_with("struct ");
    if (!is_struct_member && !is_struct_array && !is_fixed_struct_array) continue;
    if (member.type_class.empty()) return false;
    out.emplace_back(member.type_class);
  }
  sort_unique(out);
  return true;
}

void prune_incompatible_embedded(const std::map<std::string, std::vector<std::string>>& dependencies,
                                 HkxConversionMap& map) {
  auto embedded_compatible = [&](const std::string& class_name) {
    const auto found = dependencies.find(class_name);
    if (found == dependencies.end()) return false;
    return std::all_of(found->second.begin(), found->second.end(),
                       [&](const std::string& dep) { return map.identity.contains(dep); });
  };

  bool changed = true;
  while (changed) {
    changed = false;
    for (auto it = map.identity.begin(); it != map.identity.end();) {
      if (!embedded_compatible(*it)) {
        it = map.identity.erase(it);
        changed = true;
      } else {
        ++it;
      }
    }
  }
  for (auto it = map.rules.begin(); it != map.rules.end();) {
    if (!embedded_compatible(it->first)) {
      it = map.rules.erase(it);
    } else {
      ++it;
    }
  }
}

}  // namespace

std::optional<HkxParsedVersion> parse_havok_version(std::string_view token) {
  if (const auto sdkv = parse_sdkv_digits(token)) return sdkv;
  if (!token.starts_with("hk_")) return std::nullopt;
  const std::string_view rest = token.substr(3);
  const std::size_t dash = rest.find('-');
  const std::string_view core = dash == std::string_view::npos ? rest : rest.substr(0, dash);
  const std::string_view release = dash == std::string_view::npos ? std::string_view{} : rest.substr(dash + 1);
  if (dash != std::string_view::npos && release.empty()) return std::nullopt;

  const std::size_t dot1 = core.find('.');
  if (dot1 == std::string_view::npos) return std::nullopt;
  const std::size_t dot2 = core.find('.', dot1 + 1);
  if (dot2 == std::string_view::npos || core.find('.', dot2 + 1) != std::string_view::npos) return std::nullopt;

  const auto year = parse_uint(core.substr(0, dot1));
  const auto major = parse_uint(core.substr(dot1 + 1, dot2 - dot1 - 1));
  const auto minor = parse_uint(core.substr(dot2 + 1));
  if (!year || !major || !minor || *year < 2000u || *major > 255u || *minor > 255u) return std::nullopt;

  HkxParsedVersion out;
  out.year = static_cast<std::uint16_t>(*year);
  out.major = static_cast<std::uint8_t>(*major);
  out.minor = static_cast<std::uint8_t>(*minor);
  out.release = std::string(release);
  out.raw = std::string(token);
  return out;
}

HkxContainerProbe probe_hkx_container(std::span<const std::byte> bytes) {
  HkxContainerProbe out;
  if (bytes.size() >= 8 && read_le32(bytes, 0) == kPackfileMagic0 && read_le32(bytes, 4) == kPackfileMagic1) {
    out.container = HkxContainerKind::Packfile;
    if (bytes.size() >= 0x10) out.file_version = static_cast<std::int32_t>(read_le32(bytes, 0x0C));
    if (bytes.size() >= 0x11) out.pointer_size = std::to_integer<std::uint8_t>(bytes[0x10]);
    if (const auto version = probe_havok_version(bytes)) {
      out.version = version->version;
      out.version_offset = version->offset;
      out.parsed = parse_havok_version(out.version);
    }
    return out;
  }
  if (tag_equals(bytes, 4, "TAG0")) {
    out.container = HkxContainerKind::Tagfile;
    probe_tagfile_sdkv(bytes, out);
    return out;
  }
  return out;
}

std::string_view version_pair_support_name(HkxVersionPairSupport support) {
  switch (support) {
    case HkxVersionPairSupport::VerifiedIdentity:
      return "verified-identity";
    case HkxVersionPairSupport::VerifiedMigration:
      return "verified-migration";
    case HkxVersionPairSupport::FixtureGated:
      return "fixture-gated";
    case HkxVersionPairSupport::Unsupported:
      return "unsupported";
  }
  return "unknown";
}

std::span<const HkxVersionPairInfo> known_version_pairs() {
  static constexpr std::array<HkxVersionPairInfo, 4> kPairs{{
      {"hk_2014.1.0-r1", "hk_2014.1.0-r1", HkxContainerKind::Packfile, HkxContainerKind::Packfile,
       HkxVersionPairSupport::VerifiedIdentity,
       "same-version Fallout 4 identity pass verified byte-for-byte against vanilla fixtures"},
      {"20150100", "hk_2014.1.0-r1", HkxContainerKind::Tagfile, HkxContainerKind::Packfile,
       HkxVersionPairSupport::FixtureGated,
       "Fallout 76 TAG0 SDKV 20150100 to Fallout 4 packfile; real-file schema fixtures tracked in #1731"},
      {"hk_2015.1.0-r1", "hk_2014.1.0-r1", HkxContainerKind::Tagfile, HkxContainerKind::Packfile,
       HkxVersionPairSupport::FixtureGated,
       "normalized Havok 2015.1.0 tagfile alias to Fallout 4 packfile; real-file schema fixtures tracked in #1731"},
      {"hk_2010.2.0-r1", "hk_2014.1.0-r1", HkxContainerKind::Packfile, HkxContainerKind::Packfile,
       HkxVersionPairSupport::FixtureGated,
       "Skyrim 2010.2.0 packfile to Fallout 4 packfile; requires fixture-verified class migration rules"},
  }};
  return kPairs;
}

const HkxVersionPairInfo* find_version_pair(std::string_view source_version, std::string_view target_version) {
  const auto pairs = known_version_pairs();
  const auto found = std::find_if(pairs.begin(), pairs.end(), [&](const HkxVersionPairInfo& pair) {
    return pair.source_version == source_version && pair.target_version == target_version;
  });
  return found == pairs.end() ? nullptr : &*found;
}

const HkxConversionMap* find_conversion_map(std::span<const HkxConversionMap> maps, std::string_view source_version,
                                            std::string_view target_version) {
  const auto found = std::find_if(maps.begin(), maps.end(), [&](const HkxConversionMap& map) {
    return map.source_version == source_version && map.target_version == target_version;
  });
  return found == maps.end() ? nullptr : &*found;
}

HkxClassMigrationPlan plan_class_migration(const HkxClassSchema& source_schema, std::string_view target_class) {
  HkxClassMigrationPlan plan;
  plan.source_class = source_schema.name;
  plan.target_class = target_class.empty() ? source_schema.name : std::string(target_class);
  const HkxClassLayout* layout = find_layout(plan.target_class);
  if (layout == nullptr) return plan;
  plan.layout_found = true;

  std::map<std::string_view, std::string_view> target_members;
  for (const HkxMemberLayout& member : all_members(*layout)) {
    if (member.written) target_members.emplace(member.name, member.type);
  }

  std::set<std::string_view> seen;
  for (const HkxClassSchemaMember& member : source_schema.members) {
    seen.insert(member.name);
    const auto found = target_members.find(member.name);
    if (found == target_members.end()) {
      plan.dropped_members.push_back(member.name);
    } else if (member.type.empty() || found->second.empty() || member.type != found->second) {
      plan.type_changed_members.push_back(member.name);
    } else {
      plan.exact_members.push_back(member.name);
    }
  }

  for (const auto& entry : target_members) {
    if (!seen.contains(entry.first)) plan.missing_target_members.emplace_back(entry.first);
  }

  sort_unique(plan.exact_members);
  sort_unique(plan.dropped_members);
  sort_unique(plan.missing_target_members);
  sort_unique(plan.type_changed_members);
  return plan;
}

HkxConversionMap derive_conversion_map(std::string source_version, std::string target_version, std::string evidence,
                                       std::span<const HkxClassSchema> source_schemas) {
  HkxConversionMap map;
  map.source_version = std::move(source_version);
  map.target_version = std::move(target_version);
  map.evidence = std::move(evidence);

  std::map<std::string, std::vector<std::string>> dependencies;
  for (const HkxClassSchema& schema : source_schemas) {
    const HkxClassMigrationPlan plan = plan_class_migration(schema);
    if (!plan.layout_found || !plan.type_changed_members.empty() || !plan.missing_target_members.empty()) continue;
    const HkxClassLayout* layout = find_layout(plan.target_class);
    std::vector<std::string> embedded;
    if (layout == nullptr || !collect_embedded_classes(*layout, embedded)) continue;
    dependencies.emplace(schema.name, std::move(embedded));
    if (plan.dropped_members.empty()) {
      map.identity.insert(schema.name);
      continue;
    }
    HkxTypeRule rule;
    rule.target_type = plan.target_class;
    for (const std::string& dropped : plan.dropped_members) rule.dropped.insert(dropped);
    map.rules.emplace(schema.name, std::move(rule));
  }
  prune_incompatible_embedded(dependencies, map);
  return map;
}

std::vector<HkxConversionDiagnostic> validate_converted_document(const HkxSemanticDocument& document) {
  std::vector<HkxConversionDiagnostic> diagnostics;
  for (const auto& [id, object] : document.objects) {
    if (find_layout(object.type_name) == nullptr) {
      diagnostics.push_back(
          {HkxDiagnosticLevel::Error, id, "", "target type " + object.type_name + " has no verified layout"});
    }
    for (const auto& [member, value] : object.members) {
      check_references(value, id, member, document, diagnostics);
    }
  }
  if (document.root && !document.objects.contains(*document.root)) {
    diagnostics.push_back({HkxDiagnosticLevel::Error, *document.root, "",
                           "document root " + std::to_string(*document.root) + " does not exist in converted objects"});
  }
  return diagnostics;
}

}  // namespace fo4::hkx

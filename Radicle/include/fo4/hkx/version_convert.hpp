#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/hkx/packfile.hpp"

namespace fo4::hkx {

enum class HkxContainerKind : std::uint8_t {
  Unknown = 0,
  Packfile,
  Tagfile,
};

struct HkxParsedVersion {
  std::uint16_t year{0};
  std::uint8_t major{0};
  std::uint8_t minor{0};
  std::string release;
  std::string raw;
};

// Parses packfile version strings ("hk_2014.1.0-r1") and TAG0 SDKV 8-digit tokens ("20150100").
std::optional<HkxParsedVersion> parse_havok_version(std::string_view token);

struct HkxContainerProbe {
  HkxContainerKind container{HkxContainerKind::Unknown};
  std::string version;
  std::optional<HkxParsedVersion> parsed;
  std::size_t version_offset{0};
  std::uint8_t pointer_size{0};
  std::int32_t file_version{0};
};

// Bounded header probe for binary packfiles (hk_*) and TAG0 tagfiles (SDKV); never reads past bytes.size().
HkxContainerProbe probe_hkx_container(std::span<const std::byte> bytes);

enum class HkxVersionPairSupport : std::uint8_t {
  VerifiedIdentity = 0,
  VerifiedMigration,
  FixtureGated,
  Unsupported,
};

std::string_view version_pair_support_name(HkxVersionPairSupport support);

struct HkxVersionPairInfo {
  std::string_view source_version;
  std::string_view target_version;
  HkxContainerKind source_container{HkxContainerKind::Unknown};
  HkxContainerKind target_container{HkxContainerKind::Unknown};
  HkxVersionPairSupport support{HkxVersionPairSupport::Unsupported};
  std::string_view evidence;
};

std::span<const HkxVersionPairInfo> known_version_pairs();
const HkxVersionPairInfo* find_version_pair(std::string_view source_version, std::string_view target_version);
const HkxConversionMap* find_conversion_map(std::span<const HkxConversionMap> maps, std::string_view source_version,
                                            std::string_view target_version);

struct HkxClassSchemaMember {
  std::string name;
  std::string type;
  std::uint32_t offset{0};
};

struct HkxClassSchema {
  std::string name;
  std::uint32_t signature{0};
  std::uint32_t size{0};
  std::vector<HkxClassSchemaMember> members;
};

// Invariant: member lists are sorted deterministically; layout_found is false when target_class is absent from Fallout 4's layout table.
struct HkxClassMigrationPlan {
  std::string source_class;
  std::string target_class;
  bool layout_found{false};
  std::vector<std::string> exact_members;
  std::vector<std::string> dropped_members;
  std::vector<std::string> missing_target_members;
  std::vector<std::string> type_changed_members;
};

// Compares a self-describing source class schema against Fallout 4's verified class layout table.
HkxClassMigrationPlan plan_class_migration(const HkxClassSchema& source_schema, std::string_view target_class = {});

// Deterministically builds a conversion map from self-describing source schemas against Fallout 4's verified layouts.
// Classes without a verified target layout, with incompatible member types, or with missing target members are omitted
// so conversion fails closed.
HkxConversionMap derive_conversion_map(std::string source_version, std::string target_version, std::string evidence,
                                       std::span<const HkxClassSchema> source_schemas);

// Validates that every object has a verified Fallout 4 layout, root exists if set, and no non-null Reference (including in Arrays/Structs) dangles.
std::vector<HkxConversionDiagnostic> validate_converted_document(const HkxSemanticDocument& document);

}  // namespace fo4::hkx

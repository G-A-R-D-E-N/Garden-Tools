#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::hkx {

// Invariant: names is parallel to items for a Struct and empty for every other kind.
struct HkxValue {
  enum class Kind : std::uint8_t { Null, Bool, Integer, Real, String, Reference, Array, Struct };
  Kind kind{Kind::Null};
  bool boolean{false};
  std::int64_t integer{0};
  double real{0.0};
  std::string text;
  // Invariant: an empty target is a null pointer.
  std::optional<std::uint64_t> target;
  std::vector<std::string> names;
  std::vector<HkxValue> items;
};

struct HkxSemanticObject {
  std::uint64_t id{0};
  std::string type_name;
  std::map<std::string, HkxValue> members;
};

struct HkxSemanticDocument {
  std::optional<std::uint64_t> root;
  std::map<std::uint64_t, HkxSemanticObject> objects;
};

enum class HkxDiagnosticLevel : std::uint8_t { Info, Warning, Error };

struct HkxConversionDiagnostic {
  HkxDiagnosticLevel level{HkxDiagnosticLevel::Info};
  std::uint64_t object_id{0};
  std::string member;
  std::string message;
};

struct HkxTypeRule {
  // Invariant: receives the source object and the converted object (after renames, drops, enums and defaults).
  // Returns true when it modifies the converted object; any Error diagnostic added to diagnostics refuses the conversion.
  using SpecialConverter = std::function<bool(const HkxSemanticObject& source,
                                              HkxSemanticObject& converted,
                                              std::vector<HkxConversionDiagnostic>& diagnostics)>;

  std::string target_type;
  std::map<std::string, std::string> renamed;
  std::set<std::string> dropped;
  std::map<std::string, HkxValue> defaults;
  std::map<std::string, std::map<std::int64_t, std::int64_t>> enums;
  SpecialConverter special_converter;
};

// Invariant: a map without evidence is never applied; evidence names the fixture or record the mappings were checked against.
struct HkxConversionMap {
  std::string source_version;
  std::string target_version;
  std::string evidence;
  std::map<std::string, HkxTypeRule> rules;
  std::set<std::string> identity;
};

struct HkxConversionReport {
  std::size_t exact_objects{0};
  std::size_t patched_objects{0};
  std::size_t defaulted_fields{0};
  std::size_t dropped_fields{0};
  std::size_t dropped_references{0};
  std::size_t enum_mapped_fields{0};
  std::size_t unsupported_enum_values{0};
  std::size_t unsupported_objects{0};
};

// Invariant: document is empty unless the status is Ok; diagnostics and report are filled for every status.
struct HkxConversionResult {
  HkxSemanticDocument document;
  HkxConversionReport report;
  std::vector<HkxConversionDiagnostic> diagnostics;
};

enum class HkxConvertStatus : std::uint8_t { Ok, UnverifiedMapping, InvalidMap, Refused };

// Constraint: any Error diagnostic refuses the whole conversion, so a partial document is never returned.
// Requires target types that have a verified layout in the generated table.
HkxConvertStatus convert_document(const HkxSemanticDocument& source, const HkxConversionMap& map,
                                  HkxConversionResult& out);

std::string_view convert_status_name(HkxConvertStatus status);

// Invariant: the text depends only on the map versions, the status, the report and the diagnostics, in that order.
std::string render_conversion_report(const HkxConversionMap& map, HkxConvertStatus status,
                                     const HkxConversionResult& result);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxStatus : std::uint8_t {
  Ok = 0,
  Truncated,
  BadMagic,
  UnsupportedLayout,
  MissingSection,
  BadSection,
  FixupOutOfRange,
  DuplicateFixup,
  BadClassName,
  MissingObject,
};

struct HkxLocalFixup {
  std::uint32_t source;
  std::uint32_t destination;
};

struct HkxRemoteFixup {
  std::uint32_t source;
  std::uint32_t section;
  std::uint32_t destination;
};

struct HkxSection {
  std::string tag;
  // Requires the section start: alignment rounds against the file offset, not the section data.
  std::size_t file_offset{0};
  std::vector<std::byte> data;
  std::vector<HkxLocalFixup> local_fixups;
  std::vector<HkxRemoteFixup> global_fixups;
  std::vector<HkxRemoteFixup> virtual_fixups;
  // Invariant: the source order of the virtual table as stored in the file, before read_packfile sorts it; true when it was ascending.
  bool virtual_fixups_ascending{true};
};

struct HkxObjectView {
  std::uint32_t offset;
  std::uint32_t signature;
  std::string_view class_name;
  std::span<const std::byte> data;
};

struct HkxPackfile {
  HkxPackfile() = default;
  HkxPackfile(const HkxPackfile&) = delete;
  HkxPackfile& operator=(const HkxPackfile&) = delete;
  HkxPackfile(HkxPackfile&&) = default;
  HkxPackfile& operator=(HkxPackfile&&) = default;

  std::int32_t user_tag{0};
  std::int32_t file_version{0};
  std::uint8_t pointer_size{0};
  std::vector<HkxSection> sections;
  std::size_t class_names_section{0};
  std::size_t data_section{0};
  std::optional<std::uint32_t> contents_section;
  std::uint32_t contents_offset{0};
  std::vector<HkxObjectView> objects;
};

// Constraint: reads little-endian, 8-byte-pointer, layout rules 8 1 0 1, file version 11 only; anything else is UnsupportedLayout.
HkxStatus read_packfile(std::span<const std::byte> bytes, HkxPackfile& out);

// Invariant: empty when the header is one read_packfile accepts; else one sentence naming the refused field or a TAG0 tagfile.
std::string describe_packfile_refusal(std::span<const std::byte> bytes);

std::optional<std::string_view> cstring_at(std::span<const std::byte> bytes, std::size_t at);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: values are the C ABI's radicle_hkx_scalar_info.kind and are never renumbered, new kinds are appended.
enum class HkxScalarKind : std::uint8_t {
  Bool = 0,
  Int8,
  Uint8,
  Int16,
  Uint16,
  Int32,
  Uint32,
  Real,
};

enum class HkxScalarStatus : std::uint8_t {
  Ok = 0,
  BadPackfile,
  NoObject,
  NoLayout,
  NoMember,
  NotScalar,
  BadValue,
  OutOfRange,
  VerifyFailed,
};

// Invariant: this is the one spelling of a status, so a consumer's refusal text and the log cannot disagree.
const char* hkx_scalar_status_name(HkxScalarStatus status);

// Invariant: offset is relative to the object's start, as in HkxObjectField; value is plain text (true, false, an integer, or a real printed with std::to_chars, nine significant digits) that set_scalar_member accepts back; enum_name is empty unless the member has an enum or flags table that names the value.
struct HkxScalarMember {
  std::string name;
  std::string type;
  std::string value;
  std::string enum_name;
  HkxScalarKind kind{HkxScalarKind::Bool};
  bool is_enum{false};
  bool is_flags{false};
  std::uint32_t offset{0};
  std::uint32_t size{0};
};

// Requires a packfile read_packfile accepts and an index into HkxPackfile::objects (the behaviour node index is HkxGraphNode::object). Constraint: lists the written members of fixed-size scalar type (bool, int8 to uint32, real, enum or flags of those) that no fixup covers, in offset order with inherited members first; a bool whose byte is not 0 or 1 is left out. `why` is set whenever the status is not Ok.
HkxScalarStatus list_scalar_members(std::span<const std::byte> source, std::size_t object_index,
                                    std::vector<HkxScalarMember>& out, std::string& why);

// Requires the grammar of list_scalar_members' value: bool takes true, false, 1 or 0; an integer member a decimal integer; a flags member a decimal integer or names of its table joined by | (the enum_name form), OR-ed together; an enum a name of its table or a decimal integer that the table names or that is already stored (any in-range integer when the table is empty); a real finite decimal text. A name is always stored as its number in the member's own width, and a name the table lacks is refused with BadValue.
// Constraint: a real that is NaN or infinite is listed but never accepted, so a file that stores one cannot be written back unchanged through this call; every other member's own listed value writes back byte-identical. The packfile is patched in place, so out has the source's size and differs from it only inside the member's bytes (checked before out is assigned); out is empty on any refusal. The result is not validated as a behaviour graph and has not been loaded by the game.
HkxScalarStatus set_scalar_member(std::span<const std::byte> source, std::size_t object_index,
                                  std::string_view member, std::string_view value, std::vector<std::byte>& out,
                                  std::string& why);

}  // namespace fo4::hkx

namespace fo4::hkx {

inline constexpr std::size_t k_terrain_collision_side = 33;

// Invariant: heights are game units, side x side, row 0 south and column 0 west; materials is empty or one hknpBSMaterial CRC per height (0 is none).
struct HkxTerrainCollision {
  std::vector<float> heights;
  std::vector<std::uint32_t> materials;
};

// Requires one LAND MPCD payload (a Havok binary tagfile, version 5); throws fo4::parse_error on anything else.
HkxTerrainCollision read_terrain_collision(std::span<const std::byte> bytes);

}  // namespace fo4::hkx

namespace fo4::hkx {

enum class HkxMemberKind : std::uint8_t {
  None,
  Bool,
  Int8,
  Int16,
  Int32,
  Int64,
  Uint8,
  Uint16,
  Uint32,
  Uint64,
  Real,
  Vector4,
  Quaternion,
  QsTransform,
  Transform,
  StringPtr,
  Pointer,
  Array,
  Struct
};

// Invariant: element is None unless kind is Array; struct_class names the class of a Struct or of an Array of Struct.
struct HkxMemberType {
  std::string_view name;
  std::uint32_t offset;
  HkxMemberKind kind;
  HkxMemberKind element;
  std::string_view struct_class;
};

// Invariant: source is never empty; members lists parent members too, in offset order, and only members a file stores.
struct HkxDecodeClass {
  std::string_view name;
  std::uint32_t signature;
  std::uint32_t size;
  std::span<const HkxMemberType> members;
  std::string_view source;
};

std::span<const HkxDecodeClass> decode_classes();
const HkxDecodeClass* find_decode_class(std::string_view class_name);

// Invariant: zero for None and Struct, whose size is the class size.
std::uint32_t kind_size(HkxMemberKind kind);

// Requires a Struct member to name a class in the decode table; nullopt otherwise.
std::optional<std::uint32_t> member_size(const HkxMemberType& member);

struct HkxDecodeOptions {
  // Constraint: an unlisted class stays opaque and untouched instead of refusing the file.
  bool opaque_unlisted{false};
};

struct HkxBlock {
  std::uint64_t object{0};
  std::string class_name;
  std::string member;
  std::string reason;
};

enum class HkxDecodeStatus : std::uint8_t { Ok, Unreadable, Refused };

// Invariant: document is empty unless the status is Ok; block names the object, class and member that refused.
struct HkxDecodeResult {
  HkxDecodeStatus status{HkxDecodeStatus::Ok};
  HkxStatus packfile_status{HkxStatus::Ok};
  HkxSemanticDocument document;
  std::vector<std::string> opaque_classes;
  HkxBlock block;
};

// Requires a little-endian 8-byte-pointer packfile; object ids are data-section offsets.
HkxDecodeResult decode_document(std::span<const std::byte> bytes, const HkxDecodeOptions& options = {});

// Invariant: bytes is empty unless the status is Ok; every byte not owned by a changed scalar equals the source.
struct HkxEmitResult {
  HkxDecodeStatus status{HkxDecodeStatus::Ok};
  HkxStatus packfile_status{HkxStatus::Ok};
  std::vector<std::byte> bytes;
  HkxBlock block;
};

// Constraint: only scalar leaves change; array length, string text, reference targets, the object set and type names must equal the source.
HkxEmitResult emit_document(std::span<const std::byte> source, const HkxSemanticDocument& edited,
                            const HkxDecodeOptions& options = {});

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: object is -1 when the variant pointer does not land on the start of an indexed object.
struct HkxSceneVariant {
  std::string name;
  std::string declared_class;
  std::string class_name;
  std::int32_t object{-1};
  std::uint32_t signature{0};
  bool layout_known{false};
};

// Invariant: a scene-level class carries no decoded member, because none of these layouts is verified.
struct HkxSceneClass {
  std::string class_name;
  std::size_t object{0};
  std::uint32_t signature{0};
  std::size_t size{0};
  bool layout_known{false};
};

struct HkxSceneStructure {
  std::size_t object_count{0};
  bool has_root{false};
  std::vector<HkxSceneVariant> variants;
  std::vector<HkxSceneClass> scene_objects;
  std::vector<std::string> unknown_classes;
  std::vector<std::string> diagnostics;
};

bool is_scene_class(std::string_view class_name);

// Requires a reader-accepted packfile; the variant table is read only through the generated root-container layouts.
HkxStatus read_scene_structure(const HkxPackfile& packfile, HkxSceneStructure& out);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct HkxHeaderVersion {
  std::string version;
  std::size_t offset{0};
};

// Constraint: scans only the first 96 bytes; a token cut by the window edge reads as no version.
std::optional<HkxHeaderVersion> probe_havok_version(std::span<const std::byte> bytes);

enum class HkxPackfileConvertStatus : std::uint8_t {
  Ok,
  Unreadable,
  UnknownVersion,
  UnsupportedPair,
  DecodeRefused,
  ConversionRefused,
  EmitRefused
};

std::string_view packfile_convert_status_name(HkxPackfileConvertStatus status);

struct HkxFieldChange {
  std::uint64_t object{0};
  std::string class_name;
  std::string member;
  std::string before;
  std::string after;
};

// Invariant: bytes is empty unless the status is Ok; changes holds at most kMaxChanges rows and changed_total counts all of them.
struct HkxPackfileConversion {
  static constexpr std::size_t kMaxChanges = 200;

  HkxPackfileConvertStatus status{HkxPackfileConvertStatus::Ok};
  std::string reason;
  std::string source_version;
  std::string target_version;
  std::string evidence;
  bool same_version{false};
  std::size_t object_count{0};
  HkxConversionReport report;
  std::vector<HkxConversionDiagnostic> diagnostics;
  std::size_t changed_total{0};
  std::vector<HkxFieldChange> changes;
  std::vector<std::string> opaque_classes;
  HkxBlock block;
  std::uint8_t source_pointer_size{0};
  std::uint8_t target_pointer_size{0};
  bool relaid_out{false};
  bool derived_table_consistency_checked{false};
  bool narrow_layout_measured{false};
  bool round_trip_checked{false};
  bool fields_compared{false};
  std::size_t relayout_blocks{0};
  std::vector<std::string> relayout_classes;
  std::vector<std::byte> bytes;
};

// Invariant: every map names its evidence; the only built-in map is the hk_2014.1.0-r1 same-version identity map.
const std::vector<HkxConversionMap>& verified_conversion_maps();

// Constraint: a map whose target version differs from the packfile's is refused after conversion because emit_document cannot restamp or re-lay.
HkxPackfileConversion convert_packfile(std::span<const std::byte> bytes, std::string_view target_version,
                                       std::span<const HkxConversionMap> maps);

HkxPackfileConversion convert_packfile(std::span<const std::byte> bytes, std::string_view target_version);

// Constraint: only hk_2014.1.0-r1 files re-lay out and only the classes of relayout_packfile; the result is refused unless the 8-byte form decodes to the same document (objects renumbered by their moves) after a 4-byte round trip, and a 4-byte source is checked by block, fixup and class counts only (fields_compared is false, its field values are not decoded). The round trip still uses the generated table in both directions, but verify_narrow_layout_crosscheck reads narrowed scalars at hand-oracle 4-byte offsets and refuses when the generated table disagrees with relayout_layout_oracle.cpp, so a wrong generated offset or payload placement fails before the round trip even when widening would agree; HkxRelayoutLayout.ClassLayoutsMatchHandWrittenHavok2014Layouts pins oracle against generated; a wrong derivation rule shared with the oracle would not; derived_table_consistency_checked means that cross-check and round trip passed and round_trip_checked equals narrow_layout_measured; narrow_layout_measured stays false until a real 32-bit file is compared (issue 1731). A refusal is ConversionRefused (Unreadable when the container cannot be read) with the reason, never bytes.
HkxPackfileConversion convert_packfile_pointer_size(std::span<const std::byte> bytes, std::uint8_t target_pointer_size);

}  // namespace fo4::hkx

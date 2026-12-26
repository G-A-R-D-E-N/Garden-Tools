#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "fo4/hkx/packfile.hpp"

namespace fo4::hkx {

// Invariant: Other covers every member the game does not write and every type no reader walks (pointers, fixed arrays, ulong, matrix4, variant, simple arrays); enums and flags take their storage kind; Struct, Array of structs and RelArray of structs name their class in type_class.
enum class HkxFieldKind : std::uint8_t {
  Other = 0,
  Bool,
  Int8,
  Uint8,
  Int16,
  Uint16,
  Int32,
  Uint32,
  Int64,
  Uint64,
  Real,
  String,
  Struct,
  Array,
  Vector4,
  Quaternion,
  QsTransform,
  Transform,
  Matrix3,
  Half,
  RelArray,
};

struct HkxEnumValue {
  std::string_view name;
  std::int64_t value;
};

// Invariant: values are ordered by (value, name), so the first name of an aliased value is stable; owner is the class that declares the enum in HavokClassTypes.json.
struct HkxEnumLayout {
  std::string_view name;
  std::string_view owner;
  std::span<const HkxEnumValue> values;
};

// Invariant: element is Other unless kind is Array or RelArray; type_class is empty unless kind is Struct or the array holds structs; enumeration is null unless the member is a written enum or flags member whose table the class types name; type is the member type text of HavokClassLayouts.json ("real", "enum of int8", "array of pointer"), empty when the table has none; written is false for a runtime-only member a file never stores, and kind is then Other.
struct HkxMemberLayout {
  std::string_view name;
  std::uint32_t offset;
  HkxFieldKind kind;
  HkxFieldKind element;
  std::string_view type_class;
  std::string_view type;
  bool written;
  const HkxEnumLayout* enumeration;
};

// Invariant: members are the class's own members at absolute offsets; parent names the base class in this table, empty when it has none here.
struct HkxClassLayout {
  std::string_view name;
  std::uint32_t signature;
  std::uint32_t size;
  std::span<const HkxMemberLayout> members;
  std::string_view parent;
};

std::span<const HkxClassLayout> class_layouts();
const HkxClassLayout* find_layout(std::string_view class_name, std::uint32_t signature);
const HkxClassLayout* find_layout(std::string_view class_name);
std::optional<std::uint32_t> find_member_offset(const HkxClassLayout& layout, std::string_view member_name);

// Invariant: empty when nothing is named; a flags value is named only when every set bit is, joined by "|"; an enum value takes the first name of that value.
std::string enum_value_name(const HkxEnumLayout& table, bool flags, std::int64_t value);

// Invariant: base-class members come first, so the list is in offset order; the walk stops at a parent the table lacks.
std::vector<HkxMemberLayout> all_members(const HkxClassLayout& layout);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: bytes is empty unless ok; reason names the first refusal and is empty when ok; classes lists the converted class names, sorted and unique.
struct HkxRelayoutResult {
  bool ok{false};
  std::string reason;
  std::uint8_t source_pointer_size{0};
  std::uint8_t target_pointer_size{0};
  bool unchanged{false};
  std::size_t object_count{0};
  std::size_t block_count{0};
  std::size_t local_fixups{0};
  std::size_t global_fixups{0};
  std::size_t virtual_fixups{0};
  std::size_t source_data_size{0};
  std::size_t target_data_size{0};
  std::vector<std::string> classes;
  // Invariant: one (source offset, target offset) pair per virtual fixup in table order; empty when the width is unchanged or the file is refused.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> object_moves;
  std::vector<std::byte> bytes;
};

// Constraint: a header-only read; nullopt unless the file has the packfile magic, version 11 and canonical rules for a 4 or 8 byte pointer.
std::optional<std::uint8_t> packfile_pointer_size(std::span<const std::byte> bytes);

// Constraint: only the classes of decode_classes() convert; any other class in a virtual fixup is refused, never guessed. A same-width request returns the bytes unchanged after the signature check.
HkxRelayoutResult relayout_packfile(std::span<const std::byte> bytes, std::uint8_t target_pointer_size);

// Invariant: the instance size of a verified class at that pointer width (4 or 8); nullopt for any other class or width.
std::optional<std::uint32_t> relayout_class_size(std::string_view class_name, std::uint8_t pointer_size);

// Constraint: compares scalar members of each narrowed object at the decode-table 8-byte offsets in the source against the hand oracle 4-byte offsets in the result, and refuses when the generated table disagrees with that oracle; empty when they match.
std::string verify_narrow_layout_crosscheck(std::span<const std::byte> wide, std::span<const std::byte> narrow,
                                            std::span<const std::pair<std::uint32_t, std::uint32_t>> object_moves);

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: one field shows at most this many bytes, so a 4 KiB object cannot flood a reply.
inline constexpr std::uint32_t kObjectHexLimit = 16;

// Invariant: hex is always filled; value is empty when the member is not decoded, and reason then says why; a struct or array whose parts were only partly decoded keeps the decoded parts in value (an undecoded part prints as ?) and reason names the first part that was not.
struct HkxObjectField {
  std::string name;
  std::uint32_t offset{0};
  std::uint32_t size{0};
  std::string hex;
  std::string type;
  std::string value;
  std::string reason;
};

// Constraint: target_object is -1 whenever the destination is not the start of an object this reader indexes.
struct HkxObjectReference {
  std::uint32_t source{0};
  std::string member;
  std::uint32_t target_section{0};
  std::uint32_t target_offset{0};
  std::int32_t target_object{-1};
  std::string target_class;
};

// Invariant: an object whose class has no generated layout still reports its offset, signature and bytes.
struct HkxObjectDetail {
  std::size_t index{0};
  std::uint32_t offset{0};
  std::uint32_t signature{0};
  std::string class_name;
  std::uint32_t layout_size{0};
  std::size_t size{0};
  bool layout_known{false};
  std::vector<HkxObjectField> fields;
  std::vector<HkxObjectReference> references;
};

struct HkxObjectQuery {
  // Requires a prefix of the class name; an empty prefix keeps every class.
  std::string class_prefix;
  bool known_layout_only{false};
  // Requires an index into HkxPackfile::objects; when set, only that object is reported.
  std::optional<std::size_t> object_index;
  std::size_t limit{64};
  // Invariant: false leaves every field's value and reason empty, for callers that need only member labels and references.
  bool decode_values{true};
};

struct HkxObjectReport {
  std::size_t object_count{0};
  std::size_t matched{0};
  std::vector<std::string> classes;
  std::vector<HkxObjectDetail> objects;
  std::vector<std::string> diagnostics;
};

HkxStatus inspect_objects(const HkxPackfile& packfile, const HkxObjectQuery& query, HkxObjectReport& out);

// Requires the packfile to outlive the decoder and to hold a data section; decodes only the member types whose width the layout tables or commonlibf4-nomad state (structs through their class size), and leaves every other member to its hex.
class HkxFieldDecoder {
 public:
  explicit HkxFieldDecoder(const HkxPackfile& packfile);

  // Requires a data-section object; lists inherited members first and skips none, so a member that is not decoded still has its hex.
  std::vector<HkxObjectField> fields(const HkxObjectView& object, const HkxClassLayout& layout) const;

  // Invariant: the same rows as fields() with value and reason left empty; needs no packfile, so a caller that wants only labels pays no decode.
  static std::vector<HkxObjectField> labels(const HkxObjectView& object, const HkxClassLayout& layout);

  // Invariant: at most three non-empty string members (the node name, the clip animation), each capped, as `name="Idle" animationName="walk.hkx"`; empty when there is none.
  std::string summary(const HkxObjectView& object, const HkxClassLayout& layout) const;

 private:
  const HkxPackfile& packfile_;
  const HkxSection& data_;
  std::unordered_map<std::uint32_t, HkxRemoteFixup> global_;
};

}  // namespace fo4::hkx

namespace fo4::hkx {

// Invariant: target_object is the object STARTING at the destination, or -1; inner marks a destination inside an object's span.
struct HkxObjectLink {
  std::int32_t source_object{-1};
  std::uint32_t source_offset{0};
  std::string member;
  std::uint32_t target_section{0};
  std::uint32_t target_offset{0};
  std::int32_t target_object{-1};
  std::string target_class;
  bool inner{false};
};

// Invariant: detail.references stays empty; outgoing carries the reference sites.
struct HkxObjectLookup {
  HkxObjectDetail detail;
  std::vector<HkxObjectLink> outgoing;
  std::vector<HkxObjectLink> incoming;
};

// Requires an object index; MissingObject when the index is past the object list.
HkxStatus lookup_object(const HkxPackfile& packfile, std::size_t index, HkxObjectLookup& out);

struct HkxTreeQuery {
  // Invariant: depth is clamped to 256 so a hostile file cannot exhaust the stack.
  std::size_t max_depth{32};
  std::size_t max_nodes{2000};
};

struct HkxTreeNode {
  std::size_t object{0};
  std::int32_t parent{-1};
  std::size_t depth{0};
  std::string member;
  // Invariant: empty when the class has no layout or no decoded string member; see HkxFieldDecoder::summary.
  std::string summary;
  bool repeated{false};
  bool cut{false};
};

struct HkxObjectTree {
  std::size_t object_count{0};
  std::size_t unreachable{0};
  bool truncated{false};
  std::vector<std::size_t> roots;
  std::vector<HkxTreeNode> nodes;
};

HkxStatus build_object_tree(const HkxPackfile& packfile, const HkxTreeQuery& query, HkxObjectTree& out);

struct HkxSectionDiagnostic {
  std::string tag;
  std::size_t size{0};
  std::size_t local_fixups{0};
  std::size_t global_fixups{0};
  std::size_t virtual_fixups{0};
};

enum class HkxClassLayoutStatus : std::uint8_t { Match = 0, SignatureMismatch, NoLayout };

struct HkxClassDiagnostic {
  std::string name;
  std::uint32_t signature{0};
  std::size_t count{0};
  HkxClassLayoutStatus status{HkxClassLayoutStatus::NoLayout};
  std::uint32_t layout_size{0};
  std::size_t shortest_span{0};
};

struct HkxPackfileDiagnostics {
  std::int32_t file_version{0};
  std::int32_t user_tag{0};
  std::uint8_t pointer_size{0};
  std::size_t object_count{0};
  std::size_t object_links{0};
  std::size_t inner_links{0};
  std::size_t external_links{0};
  std::size_t stray_links{0};
  std::size_t unreferenced_objects{0};
  std::vector<HkxSectionDiagnostic> sections;
  std::vector<HkxClassDiagnostic> classes;
  std::vector<std::string> issues;
};

HkxStatus diagnose_packfile(const HkxPackfile& packfile, HkxPackfileDiagnostics& out);

}  // namespace fo4::hkx

#include "fo4/schema/record_flags.hpp"
#include <cstddef>
#include <initializer_list>
#include <string_view>
#include "fo4/schema/vmad.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include <exception>
#include <span>

namespace fo4::schema {
namespace {

template <std::size_t N>
constexpr std::span<const FlagRow> span_of(const FlagRow (&rows)[N]) {
  return std::span<const FlagRow>(rows, N);
}

// Constraint: rows and names are the wbFlagsList argument of each wbRecord in xEdit Core/wbDefinitionsFO4.pas @93cc0bc5 (every record that names header flags), plus the Deleted (5) and Ignored (12) rows wbFlagsList (Core/wbInterface.pas:5476-5495) adds to every list; rows must stay in ascending bit order and signatures in ascending order.
constexpr FlagRow k_header_common[] = {
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_aact[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {15, "Restricted"},
};

constexpr FlagRow k_header_acti[] = {
    {2, "Never Fades"},
    {4, "Non Occluder"},
    {5, "Deleted"},
    {6, "Unknown 6"},
    {7, "Heading Marker"},
    {8, "Must Update Anims"},
    {9, "Hidden From Local Map"},
    {10, "Headtrack Marker"},
    {11, "Used as Platform"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
    {17, "Dangerous"},
    {20, "Ignore Object Interaction"},
    {23, "Is Marker"},
    {25, "Obstacle"},
    {26, "Navmesh - Filter"},
    {27, "Navmesh - Bounding Box"},
    {29, "Child Can Use"},
    {30, "Navmesh - Ground"},
};

constexpr FlagRow k_header_alch[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {29, "Medicine"},
};

constexpr FlagRow k_header_ammo[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_anio[] = {
    {5, "Deleted"},
    {9, "Unknown 9"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_arma[] = {
    {5, "Deleted"},
    {6, "No Underarmor Scaling"},
    {9, "Has Sculpt Data"},
    {12, "Ignored"},
    {30, "Hi-Res 1st Person Only"},
};

constexpr FlagRow k_header_armo[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {6, "Shield"},
    {10, "Unknown 10"},
    {12, "Ignored"},
    {15, "Unknown 15"},
};

constexpr FlagRow k_header_cell[] = {
    {5, "Deleted"},
    {7, "No Pre Vis"},
    {10, "Persistent"},
    {12, "Ignored"},
    {14, "Partial Form"},
    {17, "Off Limits"},
    {18, "Compressed"},
    {19, "Can't Wait"},
};

constexpr FlagRow k_header_clfm[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_cont[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
    {25, "Obstacle"},
    {26, "Navmesh - Filter"},
    {27, "Navmesh - Bounding Box"},
    {30, "Navmesh - Ground"},
};

constexpr FlagRow k_header_csty[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {19, "Allow Dual Wielding"},
};

constexpr FlagRow k_header_dial[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {14, "Partial Form"},
};

constexpr FlagRow k_header_door[] = {
    {4, "Non Occluder"},
    {5, "Deleted"},
    {12, "Ignored"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
    {23, "Is Marker"},
};

constexpr FlagRow k_header_eyes[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_furn[] = {
    {2, "Has Container"},
    {4, "Unknown 4"},
    {5, "Deleted"},
    {7, "Is Perch"},
    {12, "Ignored"},
    {13, "Unknown 13"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
    {23, "Is Marker"},
    {25, "Power Armor"},
    {28, "Must Exit To Talk"},
    {29, "Child Can Use"},
};

constexpr FlagRow k_header_glob[] = {
    {5, "Deleted"},
    {6, "Constant"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_hdpt[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_idlm[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {29, "Child Can Use"},
};

constexpr FlagRow k_header_info[] = {
    {5, "Deleted"},
    {6, "Info Group"},
    {7, "Exclude From Export"},
    {12, "Ignored"},
    {13, "Actor Changed"},
};

constexpr FlagRow k_header_keym[] = {
    {5, "Deleted"},
    {11, "Calc Value From Components"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
};

constexpr FlagRow k_header_kywd[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {15, "Restricted"},
};

constexpr FlagRow k_header_land[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {18, "Compressed"},
};

constexpr FlagRow k_header_lctn[] = {
    {5, "Deleted"},
    {11, "Interior Cells Use Ref Location for world map player marker"},
    {12, "Ignored"},
    {14, "Unknown 14"},
};

constexpr FlagRow k_header_ligh[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {16, "Random Anim Start"},
    {17, "Unknown 17"},
    {25, "Obstacle"},
    {28, "Portal-strict"},
};

constexpr FlagRow k_header_lscr[] = {
    {5, "Deleted"},
    {10, "Displays In Main Menu"},
    {12, "Ignored"},
    {15, "No Rotation"},
};

constexpr FlagRow k_header_misc[] = {
    {5, "Deleted"},
    {11, "Calc From Components"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
};

constexpr FlagRow k_header_mstt[] = {
    {5, "Deleted"},
    {8, "Must Update Anims"},
    {9, "Hidden From Local Map"},
    {11, "Used As Platform"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
    {19, "Has Currents"},
    {25, "Obstacle"},
    {26, "Navmesh - Filter"},
    {27, "Navmesh - Bounding Box"},
    {30, "Navmesh - Ground"},
};

constexpr FlagRow k_header_mswp[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {16, "Custom Swap"},
};

constexpr FlagRow k_header_navm[] = {
    {5, "Deleted"},
    {11, "Initially Disabled"},
    {12, "Ignored"},
    {18, "Compressed"},
    {26, "AutoGen"},
    {31, "Navmesh Gen Cell"},
};

constexpr FlagRow k_header_npc_[] = {
    {5, "Deleted"},
    {10, "Unknown 10"},
    {12, "Ignored"},
    {18, "Compressed"},
    {19, "Unknown 19"},
    {29, "Bleedout Override"},
};

constexpr FlagRow k_header_omod[] = {
    {4, "Legendary Mod"},
    {5, "Deleted"},
    {7, "Mod Collection"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_perk[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_pkin[] = {
    {5, "Deleted"},
    {9, "Prefab"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_qust[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {14, "Partial Form"},
};

constexpr FlagRow k_header_race[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {19, "Unknown 19"},
};

constexpr FlagRow k_header_regn[] = {
    {5, "Deleted"},
    {6, "Border Region"},
    {12, "Ignored"},
};

constexpr FlagRow k_header_scol[] = {
    {4, "Non Occluder"},
    {5, "Deleted"},
    {9, "Hidden From Local Map"},
    {10, "Loadscreen"},
    {11, "Used as Platform"},
    {12, "Ignored"},
    {15, "Has Distant LOD"},
    {25, "Obstacle"},
    {26, "Navmesh - Filter"},
    {27, "Navmesh - Bounding Box"},
    {30, "Navmesh - Ground"},
};

constexpr FlagRow k_header_stat[] = {
    {2, "Heading Marker"},
    {4, "Non Occluder"},
    {5, "Deleted"},
    {6, "Has Tree LOD"},
    {7, "Add-On LOD Object"},
    {9, "Hidden From Local Map"},
    {10, "Headtrack Marker"},
    {11, "Used as Platform"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
    {15, "Has Distant LOD"},
    {17, "Uses HD LOD Texture"},
    {19, "Has Currents"},
    {23, "Is Marker"},
    {25, "Obstacle"},
    {26, "NavMesh - Filter"},
    {27, "NavMesh - Bounding Box"},
    {28, "Show In World Map (Sky Cell Only)"},
    {30, "NavMesh - Ground"},
};

constexpr FlagRow k_header_tact[] = {
    {5, "Deleted"},
    {9, "Hidden From Local Map"},
    {12, "Ignored"},
    {16, "Random Anim Start"},
    {17, "Radio Station"},
};

constexpr FlagRow k_header_term[] = {
    {4, "Non Occluder"},
    {5, "Deleted"},
    {12, "Ignored"},
    {13, "Pack-In Use Only"},
    {15, "Has Distant LOD"},
    {16, "Random Anim Start"},
};

constexpr FlagRow k_header_tree[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {15, "Has Distant LOD"},
};

constexpr FlagRow k_header_trns[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {16, "Around Origin"},
};

constexpr FlagRow k_header_weap[] = {
    {2, "Non-Playable"},
    {5, "Deleted"},
    {12, "Ignored"},
    {30, "High-Res 1st Person Only"},
};

constexpr FlagRow k_header_wrld[] = {
    {5, "Deleted"},
    {12, "Ignored"},
    {14, "Partial Form"},
    {19, "Can't Wait"},
};

constexpr FlagRow k_header_wthr[] = {
    {5, "Deleted"},
    {9, "Unknown 9"},
    {12, "Ignored"},
};

// Constraint: rows and names are xEdit Core/wbDefinitionsFO4.pas @93cc0bc5 lines 11347-11446 (REFR), 4483-4491 (ACHR) and 3200-3210 with 5944-5951 (projectile types), in ascending bit order.
constexpr FlagRow k_default[] = {
    {4, "Ground Piece"},
    {8, "LOD Respects Enable State"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {26, "Filter (Collision Geometry)"},
    {27, "Bounding Box (Collision Geometry)"},
    {28, "Reflected By Auto Water"},
    {30, "Ground"},
    {31, "Multibound"},
};

constexpr FlagRow k_static_like[] = {
    {4, "Ground Piece"},
    {8, "LOD Respects Enable State"},
    {9, "Hidden From Local Map"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {15, "Visible when distant"},
    {16, "Is Full LOD"},
    {26, "Filter (Collision Geometry)"},
    {27, "Bounding Box (Collision Geometry)"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_container_like[] = {
    {4, "Ground Piece"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {25, "No AI Acquire"},
    {26, "Filter (Collision Geometry)"},
    {27, "Bounding Box (Collision Geometry)"},
    {29, "Don't Havok Settle"},
    {30, "Ground"},
    {31, "Multibound"},
};

constexpr FlagRow k_door[] = {
    {2, "Minimal Use Door"},
    {6, "Hidden From Local Map"},
    {8, "Inaccessible"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {26, "Filter (Collision Geometry)"},
    {27, "Bounding Box (Collision Geometry)"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_light[] = {
    {8, "Doesn't Light Water"},
    {9, "Casts Shadows"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Never Fades"},
    {17, "Doesn't Light Landscape"},
    {25, "No AI Acquire"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_movable_static[] = {
    {4, "Ground Piece"},
    {9, "Motion Blur"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {26, "Filter (Collision Geometry)"},
    {27, "Bounding Box (Collision Geometry)"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_addon_node[] = {
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_item_like[] = {
    {4, "Ground Piece"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {16, "Is Full LOD"},
    {25, "No AI Acquire"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
    {31, "Multibound"},
};

constexpr FlagRow k_placed_npc[] = {
    {9, "Starts Dead"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {13, "Starts Unconscious"},
    {25, "No AI Acquire"},
    {29, "Don't Havok Settle"},
};

constexpr FlagRow k_placed_projectile[] = {
    {7, "Turn Off Fire"},
    {10, "Persistent"},
    {11, "Initially Disabled"},
    {28, "Reflected By Auto Water"},
    {29, "Don't Havok Settle"},
    {30, "No Respawn"},
};

bool is_one_of(std::string_view signature, std::initializer_list<std::string_view> group) {
  for (const auto candidate : group) {
    if (signature == candidate) return true;
  }
  return false;
}

// Constraint: the dispatch must match wbREFRRecordFlagsDecider (wbDefinitionsFO4.pas:2515-2561); a base in no group selects the default table.
std::span<const FlagRow> placed_table_for(std::string_view placed, std::string_view base) {
  if (placed == "ACHR") return span_of(k_placed_npc);
  if (is_one_of(placed, {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"})) return span_of(k_placed_projectile);
  if (is_one_of(base, {"ACTI", "STAT", "SCOL", "TREE"})) return span_of(k_static_like);
  if (is_one_of(base, {"CONT", "TERM"})) return span_of(k_container_like);
  if (base == "DOOR") return span_of(k_door);
  if (base == "LIGH") return span_of(k_light);
  if (base == "MSTT") return span_of(k_movable_static);
  if (base == "ADDN") return span_of(k_addon_node);
  if (is_one_of(base, {"ALCH", "BOOK", "SCRL", "AMMO", "ARMO", "INGR", "KEYM", "MISC", "FURN", "WEAP"})) {
    return span_of(k_item_like);
  }
  return span_of(k_default);
}

struct HeaderTable {
  std::string_view signature;
  std::span<const FlagRow> rows;
};

}  // namespace

std::span<const FlagRow> record_header_flag_rows(std::string_view signature) {
  static const HeaderTable k_tables[] = {
      {"AACT", span_of(k_header_aact)},
      {"ACTI", span_of(k_header_acti)},
      {"ALCH", span_of(k_header_alch)},
      {"AMMO", span_of(k_header_ammo)},
      {"ANIO", span_of(k_header_anio)},
      {"ARMA", span_of(k_header_arma)},
      {"ARMO", span_of(k_header_armo)},
      {"CELL", span_of(k_header_cell)},
      {"CLFM", span_of(k_header_clfm)},
      {"CONT", span_of(k_header_cont)},
      {"CSTY", span_of(k_header_csty)},
      {"DIAL", span_of(k_header_dial)},
      {"DOOR", span_of(k_header_door)},
      {"EYES", span_of(k_header_eyes)},
      {"FURN", span_of(k_header_furn)},
      {"GLOB", span_of(k_header_glob)},
      {"HDPT", span_of(k_header_hdpt)},
      {"IDLM", span_of(k_header_idlm)},
      {"INFO", span_of(k_header_info)},
      {"KEYM", span_of(k_header_keym)},
      {"KYWD", span_of(k_header_kywd)},
      {"LAND", span_of(k_header_land)},
      {"LCTN", span_of(k_header_lctn)},
      {"LIGH", span_of(k_header_ligh)},
      {"LSCR", span_of(k_header_lscr)},
      {"MISC", span_of(k_header_misc)},
      {"MSTT", span_of(k_header_mstt)},
      {"MSWP", span_of(k_header_mswp)},
      {"NAVM", span_of(k_header_navm)},
      {"NPC_", span_of(k_header_npc_)},
      {"OMOD", span_of(k_header_omod)},
      {"PERK", span_of(k_header_perk)},
      {"PKIN", span_of(k_header_pkin)},
      {"QUST", span_of(k_header_qust)},
      {"RACE", span_of(k_header_race)},
      {"REGN", span_of(k_header_regn)},
      {"SCOL", span_of(k_header_scol)},
      {"STAT", span_of(k_header_stat)},
      {"TACT", span_of(k_header_tact)},
      {"TERM", span_of(k_header_term)},
      {"TREE", span_of(k_header_tree)},
      {"TRNS", span_of(k_header_trns)},
      {"WEAP", span_of(k_header_weap)},
      {"WRLD", span_of(k_header_wrld)},
      {"WTHR", span_of(k_header_wthr)},
  };
  for (const auto& table : k_tables) {
    if (table.signature == signature) return table.rows;
  }
  return span_of(k_header_common);
}
std::span<const FlagRow> placed_ref_flag_rows(std::string_view placed_signature, std::string_view base_signature) {
  return placed_table_for(placed_signature, base_signature);
}

}  // namespace fo4::schema

namespace fo4 {
namespace {

struct VmadRecordExtrasSpan {
  std::span<const std::byte> extras;
  std::int16_t object_format{0};
};

std::optional<VmadRecordExtrasSpan> find_vmad_extras(const Record& record) {
  const auto* vmad = find_subrecord(record, sig_vmad);
  if (vmad == nullptr) return std::nullopt;
  const std::span<const std::byte> data{vmad->data};
  VmadScripts scripts;
  try {
    scripts = read_vmad_scripts(data);
  } catch (const std::exception&) {
    return std::nullopt;
  }
  if (scripts.unsupported || scripts.trailing_bytes == 0 || scripts.trailing_bytes > data.size()) {
    return std::nullopt;
  }
  return VmadRecordExtrasSpan{
      data.subspan(data.size() - scripts.trailing_bytes),
      scripts.object_format,
  };
}

}  // namespace

std::string_view vmad_property_type_name(std::uint8_t type) noexcept {
  switch (type) {
    case 1: return "Object";
    case 2: return "String";
    case 3: return "Int";
    case 4: return "Float";
    case 5: return "Bool";
    case 7: return "Struct";
    case 11: return "ObjectArray";
    case 12: return "StringArray";
    case 13: return "IntArray";
    case 14: return "FloatArray";
    case 15: return "BoolArray";
    case 17: return "StructArray";
    default: return "Other";
  }
}

std::optional<VmadScripts> read_record_vmad_scripts(const Record& record) {
  const auto* vmad = find_subrecord(record, sig_vmad);
  if (vmad == nullptr) return std::nullopt;
  return read_vmad_scripts(std::span<const std::byte>{vmad->data});
}

std::optional<InfoVmadExtras> read_record_info_vmad_extras(const Record& record) {
  const auto extras = find_vmad_extras(record);
  if (!extras) return std::nullopt;
  auto info = read_info_vmad_extras(extras->extras, extras->object_format);
  if (info.unsupported) return std::nullopt;
  return info;
}

std::optional<SceneVmadExtras> read_record_scene_vmad_extras(const Record& record) {
  const auto extras = find_vmad_extras(record);
  if (!extras) return std::nullopt;
  auto scene = read_scene_vmad_extras(extras->extras, extras->object_format);
  if (scene.unsupported) return std::nullopt;
  return scene;
}

std::optional<IndexedVmadExtras> read_record_term_vmad_extras(const Record& record) {
  const auto extras = find_vmad_extras(record);
  if (!extras) return std::nullopt;
  auto indexed = read_term_vmad_extras(extras->extras, extras->object_format);
  if (indexed.unsupported) return std::nullopt;
  return indexed;
}

std::optional<IndexedVmadExtras> read_record_perk_vmad_extras(const Record& record) {
  const auto extras = find_vmad_extras(record);
  if (!extras) return std::nullopt;
  auto indexed = read_perk_vmad_extras(extras->extras, extras->object_format);
  if (indexed.unsupported) return std::nullopt;
  return indexed;
}

std::optional<PackVmadExtras> read_record_pack_vmad_extras(const Record& record) {
  const auto extras = find_vmad_extras(record);
  if (!extras) return std::nullopt;
  auto pack = read_pack_vmad_extras(extras->extras, extras->object_format);
  if (pack.unsupported) return std::nullopt;
  return pack;
}

}  // namespace fo4

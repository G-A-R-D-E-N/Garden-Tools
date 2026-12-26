
#include "c_api_env_internal.hpp"
#include "c_api_vocab_rows.hpp"

#include "fo4/c_api_conflict.h"
#include "fo4/graph/record_reports.hpp"

#include <atomic>
#include <stdexcept>

// --- c_api_vocab.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_vocab_detail;

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate a vocabulary name"};

struct EngineActorValueRow {
  const char* editor_id;
  std::uint32_t local_id;
};

// Constraint: each id is the form Fallout4.esm script properties of that name are bound to; no plugin records it.
constexpr EngineActorValueRow k_engine_actor_values[] = {
    {"PowerGenerated", 0x32E},
    {"PowerRequired", 0x330},
    {"Food", 0x331},
    {"Water", 0x332},
};

struct RecordClassRow {
  std::uint32_t signature;
  const char* name;
};

struct TraitRow {
  std::uint32_t signature;
  std::uint32_t traits;
};

// Invariant: a signature is its four ASCII bytes packed little-endian, the same key a host computes.
constexpr std::uint32_t pack(const char (&s)[5]) {
  return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 8 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 16 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[3])) << 24;
}

// Constraint: identifiers must match Garden-Engine opencw RecordVocabulary.cs verbatim, including marker type 65 and gaps 66-99.
constexpr RecordClassRow k_record_classes[] = {
    {pack("AACT"), "ActionRecord"},
    {pack("ACHR"), "PlacedNpc"},
    {pack("ACTI"), "Activator"},
    {pack("ADDN"), "AddonNode"},
    {pack("AECH"), "AudioEffectChain"},
    {pack("ALCH"), "Ingestible"},
    {pack("AMDL"), "AimModel"},
    {pack("AMMO"), "Ammunition"},
    {pack("ANIO"), "AnimatedObject"},
    {pack("AORU"), "AttractionRule"},
    {pack("ARMA"), "ArmorAddon"},
    {pack("ARMO"), "Armor"},
    {pack("ARTO"), "ArtObject"},
    {pack("ASPC"), "AcousticSpace"},
    {pack("ASTP"), "AssociationType"},
    {pack("AVIF"), "ActorValueInformation"},
    {pack("BNDS"), "BendableSpline"},
    {pack("BOOK"), "Book"},
    {pack("BPTD"), "BodyPartData"},
    {pack("CAMS"), "CameraShot"},
    {pack("CELL"), "Cell"},
    {pack("CLAS"), "Class"},
    {pack("CLFM"), "ColorRecord"},
    {pack("CLMT"), "Climate"},
    {pack("CMPO"), "Component"},
    {pack("COBJ"), "ConstructibleObject"},
    {pack("COLL"), "CollisionLayer"},
    {pack("CONT"), "Container"},
    {pack("CPTH"), "CameraPath"},
    {pack("CSTY"), "CombatStyle"},
    {pack("DEBR"), "Debris"},
    {pack("DFOB"), "DefaultObject"},
    {pack("DIAL"), "DialogTopic"},
    {pack("DLBR"), "DialogBranch"},
    {pack("DLVW"), "DialogView"},
    {pack("DOBJ"), "DefaultObjectManager"},
    {pack("DOOR"), "Door"},
    {pack("DUAL"), "DualCastData"},
    {pack("ECZN"), "EncounterZone"},
    {pack("EFSH"), "EffectShader"},
    {pack("ENCH"), "ObjectEffect"},
    {pack("EQUP"), "EquipType"},
    {pack("EXPL"), "Explosion"},
    {pack("FACT"), "Faction"},
    {pack("FLOR"), "Flora"},
    {pack("FLST"), "FormList"},
    {pack("FSTP"), "Footstep"},
    {pack("FSTS"), "FootstepSet"},
    {pack("FURN"), "Furniture"},
    {pack("GDRY"), "GodRays"},
    {pack("GRAS"), "Grass"},
    {pack("HAZD"), "Hazard"},
    {pack("HDPT"), "HeadPart"},
    {pack("IDLE"), "IdleAnimation"},
    {pack("IDLM"), "IdleMarker"},
    {pack("IMAD"), "ImageSpaceAdapter"},
    {pack("IMGS"), "ImageSpace"},
    {pack("INFO"), "DialogResponses"},
    {pack("INGR"), "Ingredient"},
    {pack("INNR"), "InstanceNamingRules"},
    {pack("IPCT"), "Impact"},
    {pack("IPDS"), "ImpactDataSet"},
    {pack("KEYM"), "Key"},
    {pack("KSSM"), "SoundKeywordMapping"},
    {pack("KYWD"), "Keyword"},
    {pack("LAND"), "Landscape"},
    {pack("LAYR"), "Layer"},
    {pack("LCRT"), "LocationReferenceType"},
    {pack("LCTN"), "Location"},
    {pack("LENS"), "LensFlare"},
    {pack("LGTM"), "LightingTemplate"},
    {pack("LIGH"), "Light"},
    {pack("LSCR"), "LoadScreen"},
    {pack("LTEX"), "LandscapeTexture"},
    {pack("LVLI"), "LeveledItem"},
    {pack("LVLN"), "LeveledNpc"},
    {pack("MATO"), "MaterialObject"},
    {pack("MATT"), "MaterialType"},
    {pack("MESG"), "Message"},
    {pack("MGEF"), "MagicEffect"},
    {pack("MISC"), "MiscItem"},
    {pack("MOVT"), "MovementType"},
    {pack("MSTT"), "MovableStatic"},
    {pack("MSWP"), "MaterialSwap"},
    {pack("MUSC"), "MusicType"},
    {pack("MUST"), "MusicTrack"},
    {pack("NAVI"), "NavigationMeshInfoMap"},
    {pack("NAVM"), "NavigationMesh"},
    {pack("NOCM"), "NavigationMeshObstacleManager"},
    {pack("NOTE"), "Holotape"},
    {pack("NPC_"), "Npc"},
    {pack("OTFT"), "Outfit"},
    {pack("OVIS"), "ObjectVisibilityManager"},
    {pack("PACK"), "Package"},
    {pack("PARW"), "PlacedArrow"},
    {pack("PBAR"), "PlacedBarrier"},
    {pack("PBEA"), "PlacedBeam"},
    {pack("PCON"), "PlacedCone"},
    {pack("PERK"), "Perk"},
    {pack("PFLA"), "PlacedFlame"},
    {pack("PGRE"), "PlacedTrap"},
    {pack("PHZD"), "PlacedHazard"},
    {pack("PKIN"), "PackIn"},
    {pack("PMIS"), "PlacedMissile"},
    {pack("PROJ"), "Projectile"},
    {pack("QUST"), "Quest"},
    {pack("RACE"), "Race"},
    {pack("REFR"), "PlacedObject"},
    {pack("REGN"), "Region"},
    {pack("RELA"), "Relationship"},
    {pack("REVB"), "ReverbParameters"},
    {pack("RFCT"), "VisualEffect"},
    {pack("RFGP"), "ReferenceGroup"},
    {pack("SCCO"), "SceneCollection"},
    {pack("SCEN"), "Scene"},
    {pack("SCOL"), "StaticCollection"},
    {pack("SCSN"), "AudioCategorySnapshot"},
    {pack("SMBN"), "StoryManagerBranchNode"},
    {pack("SMEN"), "StoryManagerEventNode"},
    {pack("SMQN"), "StoryManagerQuestNode"},
    {pack("SNCT"), "SoundCategory"},
    {pack("SNDR"), "SoundDescriptor"},
    {pack("SOPM"), "SoundOutputModel"},
    {pack("SOUN"), "SoundMarker"},
    {pack("SPEL"), "Spell"},
    {pack("SPGD"), "ShaderParticleGeometry"},
    {pack("STAG"), "AnimationSoundTagSet"},
    {pack("STAT"), "Static"},
    {pack("TACT"), "TalkingActivator"},
    {pack("TERM"), "Terminal"},
    {pack("TREE"), "Tree"},
    {pack("TRNS"), "Transform"},
    {pack("TXST"), "TextureSet"},
    {pack("VTYP"), "VoiceType"},
    {pack("WATR"), "Water"},
    {pack("WEAP"), "Weapon"},
    {pack("WRLD"), "Worldspace"},
    {pack("WTHR"), "Weather"},
    {pack("ZOOM"), "Zoom"},
};

constexpr const char* k_levels[] = {
    "Easy",
    "Medium",
    "Hard",
    "VeryHard",
};

constexpr const char* k_primitive_types[] = {
    "None",
    "Box",
    "Sphere",
    "Plane",
    "Line",
    "Ellipsoid",
};

constexpr const char* k_marker_types[] = {
    "Cave",
    "City",
    "DiamondCity",
    "Encampment",
    "FactoryOrIndustrialSite",
    "GovtBuildingOrMonument",
    "MetroStation",
    "MilitaryBase",
    "NaturalLandmark",
    "OfficeOrCivicBuilding",
    "RuinsTown",
    "RuinsUrban",
    "Sanctuary",
    "Settlement",
    "SewerOrUtilityTunnels",
    "Vault",
    "Airfield",
    "BunkerHill",
    "Camper",
    "Car",
    "Church",
    "CountryClub",
    "CustomHouse",
    "DriveIn",
    "ElevatedHighway",
    "FaneuilHall",
    "Farm",
    "FillingStation",
    "Forested",
    "Goodneighbor",
    "Graveyard",
    "Hospital",
    "IndustrialDome",
    "IndustrialStacks",
    "Institute",
    "IrishPride",
    "Junkyard",
    "Observatory",
    "Pier",
    "PondOrLake",
    "Quarry",
    "RadioactiveArea",
    "RadioTower",
    "Salem",
    "School",
    "Shipwreck",
    "Submarine",
    "SwanPond",
    "SynthHead",
    "Town",
    "BrotherhoodofSteel",
    "BrownstoneTownhouse",
    "Bunker",
    "Castle",
    "Skyscraper",
    "Libertalia",
    "LowRiseBuilding",
    "Minutemen",
    "PoliceStation",
    "Prydwen",
    "RailroadFaction",
    "Railroad",
    "Satellite",
    "Sentinel",
    "USSConstitution",
    "MechanistLairRaidersettlementVassalsettlementPotentialVassalsettlement",
};

constexpr ValueRow k_script_property_types[] = {
    {1, "Object"},
    {2, "String"},
    {3, "Int"},
    {4, "Float"},
    {5, "Bool"},
    {6, "Variable"},
    {7, "Struct"},
    {11, "ArrayOfObject"},
    {12, "ArrayOfString"},
    {13, "ArrayOfInt"},
    {14, "ArrayOfFloat"},
    {15, "ArrayOfBool"},
    {16, "ArrayOfVariable"},
    {17, "ArrayOfStruct"},
};

constexpr TraitRow k_traits[] = {
    {pack("AACT"), 1},
    {pack("ACTI"), 1},
    {pack("ALCH"), 1},
    {pack("AMMO"), 1},
    {pack("ARMO"), 1},
    {pack("AVIF"), 1},
    {pack("BOOK"), 1},
    {pack("CELL"), 1},
    {pack("CLAS"), 1},
    {pack("CLFM"), 1},
    {pack("CMPO"), 1},
    {pack("CONT"), 1},
    {pack("DIAL"), 1},
    {pack("DOOR"), 1},
    {pack("ENCH"), 1},
    {pack("EXPL"), 1},
    {pack("FACT"), 1},
    {pack("FLST"), 1},
    {pack("FURN"), 1},
    {pack("HAZD"), 1},
    {pack("HDPT"), 1},
    {pack("INGR"), 1},
    {pack("INNR"), 1},
    {pack("KYWD"), 1},
    {pack("LCTN"), 1},
    {pack("LIGH"), 1},
    {pack("MATT"), 1},
    {pack("MESG"), 1},
    {pack("MGEF"), 1},
    {pack("MISC"), 1},
    {pack("MOVT"), 1},
    {pack("MSTT"), 1},
    {pack("NOTE"), 1},
    {pack("NPC_"), 1},
    {pack("OMOD"), 1},
    {pack("PARW"), 2},
    {pack("PBAR"), 2},
    {pack("PBEA"), 2},
    {pack("PCON"), 2},
    {pack("PERK"), 1},
    {pack("PFLA"), 2},
    {pack("PGRE"), 2},
    {pack("PHZD"), 2},
    {pack("PMIS"), 2},
    {pack("PROJ"), 1},
    {pack("QUST"), 1},
    {pack("RACE"), 1},
    {pack("RFGP"), 1},
    {pack("SCOL"), 1},
    {pack("SNCT"), 1},
    {pack("SPEL"), 1},
    {pack("STAT"), 1},
    {pack("TACT"), 1},
    {pack("TERM"), 1},
    {pack("TREE"), 1},
    {pack("WATR"), 1},
    {pack("WEAP"), 1},
    {pack("WRLD"), 1},
};

template <std::size_t N>
const char* index_name(const char* const (&names)[N], std::uint32_t value) {
  return value < N ? names[value] : nullptr;
}

const char* vocab_name(std::uint32_t table, std::uint32_t value, bool& known_table) {
  known_table = true;
  switch (table) {
    case RADICLE_VOCAB_RECORD_CLASS:
      for (const auto& row : k_record_classes) {
        if (row.signature == value) return row.name;
      }
      return nullptr;
    case RADICLE_VOCAB_LEVEL: return index_name(k_levels, value);
    case RADICLE_VOCAB_PRIMITIVE_TYPE: return index_name(k_primitive_types, value);
    case RADICLE_VOCAB_MARKER_TYPE: return index_name(k_marker_types, value);
    case RADICLE_VOCAB_SCRIPT_PROPERTY_TYPE: return find_value(k_script_property_types, value);
    // Constraint: only value 1 has an identifier; the engine writes every other value as its number.
    case RADICLE_VOCAB_ACTIVATE_PARENT_FLAGS: return value == 1 ? "ParentActivateOnly" : nullptr;
    case RADICLE_VOCAB_OMOD_WEAPON_PROPERTY:
    case RADICLE_VOCAB_OMOD_ARMOR_PROPERTY:
    case RADICLE_VOCAB_OMOD_NPC_PROPERTY:
    case RADICLE_VOCAB_OMOD_FUNCTION_TYPE: return omod_vocab_name(table, value);
    default: known_table = false; return nullptr;
  }
}

}  // namespace

extern "C" radicle_status radicle_vocab_name(std::uint32_t table,
                                             std::uint32_t value,
                                             std::uint8_t** out_bytes,
                                             std::size_t* out_size) {
  clear_error();
  if (!out_bytes || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  bool known_table = false;
  const char* name = vocab_name(table, value, known_table);
  if (!known_table) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown vocabulary table");
  if (name == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "no vocabulary name for this value");
  return radicle_c_detail::copy_out_bytes(std::string_view{name}, out_bytes, out_size, k_copy_messages);
}

extern "C" radicle_status radicle_vocab_signature_traits(std::uint32_t signature, std::uint32_t* out_traits) {
  clear_error();
  if (!out_traits) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_traits is required");
  *out_traits = 0;
  for (const auto& row : k_traits) {
    if (row.signature == signature) *out_traits = row.traits;
  }
  return RADICLE_STATUS_OK;
}

// --- c_api_env.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

template <class Hit>
radicle_status copy_reference_hits(const radicle_env& env,
                                   const std::vector<Hit>& hits,
                                   fo4::FormKey Hit::*key,
                                   radicle_reference_hit** out_hits,
                                   size_t* out_count) {
  radicle_c_detail::zero_outs(out_hits, out_count);
  if (hits.empty()) return RADICLE_STATUS_OK;
  std::vector<radicle_reference_hit> mapped;
  mapped.reserve(hits.size());
  for (const auto& hit : hits) {
    radicle_reference_hit out{};
    out.record = to_c_key(env, hit.*key);
    out.plugin_index = hit.load_order;
    const auto signature = hit.subrecord.view();
    std::memcpy(out.subrecord, signature.data(), 4);
    out.subrecord[4] = '\0';
    out.offset = hit.offset;
    mapped.push_back(out);
  }
  auto* array = static_cast<radicle_reference_hit*>(
      std::malloc(mapped.size() * sizeof(radicle_reference_hit)));
  if (array == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate reference hit array");
  std::memcpy(array, mapped.data(), mapped.size() * sizeof(radicle_reference_hit));
  *out_hits = array;
  *out_count = mapped.size();
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_env_load_cancellable(const char* const* paths, size_t count, int32_t* cancel, radicle_env** out_env) {
  clear_error();
  if (out_env == nullptr || (paths == nullptr && count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "paths and out_env are required");
  }
  *out_env = nullptr;
  for (size_t i = 0; i < count; ++i) {
    if (paths[i] == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin paths must not be NULL");
  }
  try {
    std::vector<std::filesystem::path> ordered;
    ordered.reserve(count);
    for (size_t i = 0; i < count; ++i) ordered.push_back(utf8_path(paths[i]));
    auto env = std::make_unique<radicle_env>();
    env->value = fo4::env::Environment::load(ordered, [cancel] {
      return cancel != nullptr &&
             std::atomic_ref<std::int32_t>(*cancel).load(std::memory_order_relaxed) != 0;
    });
    env->record_paths();
    *out_env = env.release();
    return RADICLE_STATUS_OK;
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const fo4::env::EnvironmentCancelled&) {
    return fail(RADICLE_STATUS_CANCELLED, "environment load cancelled");
  } catch (const fo4::env::EnvironmentError& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while loading environment");
  }
}

radicle_status radicle_env_load(const char* const* paths, size_t count, radicle_env** out_env) {
  try {
    return radicle_env_load_cancellable(paths, count, nullptr, out_env);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while loading environment");
  }
}

void radicle_env_destroy(radicle_env* env) {
  clear_error();
  delete env;
}

size_t radicle_env_plugin_count(const radicle_env* env) {
  clear_error();
  return env == nullptr ? 0 : env->value.plugins().size();
}

radicle_status radicle_env_get_plugin_info(const radicle_env* env, size_t index, radicle_env_plugin_info* out_info) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_info)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_info are required");
  const auto& plugins = env->value.plugins();
  if (index >= plugins.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin index is out of range");
  const auto& info = plugins[index];
  out_info->filename = info.key.filename().data();
  out_info->path = env->paths[index].c_str();
  out_info->kind = info.kind == fo4::PluginKind::light ? RADICLE_PLUGIN_LIGHT : RADICLE_PLUGIN_FULL;
  out_info->master_flag = info.master_flag ? 1 : 0;
  out_info->localized = info.localized ? 1 : 0;
  out_info->master_count = info.masters.size();
  out_info->unresolved_master_count = info.unresolved_masters.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_env_plugin_master(const radicle_env* env,  size_t plugin_index,  size_t master_index, 
    const char** out_filename,  int32_t* out_resolved) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_filename, out_resolved))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_filename and out_resolved are required");
  const auto& plugins = env->value.plugins();
  if (plugin_index >= plugins.size() || master_index >= plugins[plugin_index].masters.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin or master index is out of range");
  }
  const auto& info = plugins[plugin_index];
  const auto& master = info.masters[master_index];
  bool resolved = true;
  for (const auto& missing : info.unresolved_masters) {
    if (missing == master) resolved = false;
  }
  *out_filename = master.filename().data();
  *out_resolved = resolved ? 1 : 0;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_env_find_plugin(const radicle_env* env, const char* filename, size_t* out_index) {
  clear_error();
  if (!radicle_c_detail::all_present(env, filename, out_index))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, filename and out_index are required");
  const auto index = env->value.find_plugin(filename);
  if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded");
  *out_index = *index;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_env_winner(const radicle_env* env, radicle_form_key key, const radicle_record** out_record) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_record)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_record are required");
  *out_record = nullptr;
  return guarded("unknown exception while resolving record", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto* ref = env->value.winner(*form_key);
    if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "record is not in the load order");
    *out_record = to_handle(ref);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_versions(const radicle_env* env,  radicle_form_key key, 
    const radicle_record*** out_records,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_records, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_records and out_count are required");
  radicle_c_detail::zero_outs(out_records, out_count);
  return guarded("unknown exception while listing record versions", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    std::vector<const fo4::env::RecordRef*> refs;
    for (const auto& ref : env->value.versions(*form_key)) refs.push_back(&ref);
    return copy_records(refs, out_records, out_count);
  });
}

radicle_status radicle_env_find_editor_id(const radicle_env* env,  const char* editor_id,  const char* signature, 
    const radicle_record** out_record) {
  clear_error();
  if (!radicle_c_detail::all_present(env, editor_id, out_record))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, editor_id and out_record are required");
  *out_record = nullptr;
  return guarded("unknown exception while resolving EditorID", [&] {
    std::optional<fo4::Signature> filter;
    if (signature != nullptr) {
      filter = to_signature(signature);
      if (!filter) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature must be four characters");
    }
    const auto stored = fo4::text::utf8_to_windows1252(editor_id);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "EditorID is not valid UTF-8 text representable in Windows-1252");
    const auto* ref = env->value.find_by_editor_id(*stored, filter);
    if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "EditorID is not in the load order");
    *out_record = to_handle(ref);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_engine_actor_value_find(const char* editor_id, radicle_form_key* out_key) {
  clear_error();
  if (!radicle_c_detail::all_present(editor_id, out_key))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "editor_id and out_key are required");
  *out_key = radicle_form_key{};
  return guarded("unknown exception while resolving an engine actor value", [&] {
    for (const auto& row : k_engine_actor_values) {
      if (!fo4::text::equals_folded(row.editor_id, editor_id)) continue;
      *out_key = radicle_form_key{"Fallout4.esm", row.local_id};
      return RADICLE_STATUS_OK;
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "no engine actor value has that EditorID");
  });
}

radicle_status radicle_env_winners_of(const radicle_env* env,  const char* signature, 
    const radicle_record*** out_records,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_records, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_records and out_count are required");
  radicle_c_detail::zero_outs(out_records, out_count);
  return guarded("unknown exception while enumerating records", [&] {
    const auto filter = to_signature(signature);
    if (!filter) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "signature must be four characters");
    return copy_records(env->value.winners_of(*filter), out_records, out_count);
  });
}

void radicle_free_record_array(const radicle_record** records) {
  clear_error();
  std::free(static_cast<void*>(records));
}

radicle_status radicle_env_referenced_by(const radicle_env* env,  radicle_form_key key, 
    radicle_reference_hit** out_hits,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_hits, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_hits and out_count are required");
  radicle_c_detail::zero_outs(out_hits, out_count);
  return guarded("unknown exception while listing references", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    return copy_reference_hits(*env, reference_graph(*env).referenced_by(*form_key),
                               &fo4::ReferencedByHit::source, out_hits, out_count);
  });
}

radicle_status radicle_env_references_from(const radicle_env* env,  radicle_form_key key, 
    radicle_reference_hit** out_hits,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_hits, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_hits and out_count are required");
  radicle_c_detail::zero_outs(out_hits, out_count);
  return guarded("unknown exception while listing outgoing references", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    return copy_reference_hits(*env, reference_graph(*env).references_from(*form_key),
                               &fo4::OutgoingReferenceHit::target, out_hits, out_count);
  });
}

radicle_status radicle_env_record_use_info(const radicle_env* env,  radicle_form_key key,  char*** out_strings,
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while building the use info", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    return copy_strings(std::vector<std::string>{fo4::record_use_info_json(env->value, reference_graph(*env), *form_key)}, out_strings, out_count);
  });
}

radicle_status radicle_env_record_dependencies(const radicle_env* env,  radicle_form_key key,  char*** out_strings,
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while building the dependencies", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    try {
      return copy_strings(std::vector<std::string>{fo4::record_dependencies_json(env->value, reference_graph(*env), *form_key)}, out_strings, out_count);
    } catch (const std::out_of_range& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

radicle_status radicle_env_record_history(const radicle_env* env,  radicle_form_key key,  char*** out_strings,
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_strings, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_strings and out_count are required");
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while building the record history", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    try {
      return copy_strings(std::vector<std::string>{fo4::record_history_json(env->value, *form_key)}, out_strings, out_count);
    } catch (const std::out_of_range& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

void radicle_free_reference_hits(radicle_reference_hit* hits) {
  clear_error();
  std::free(static_cast<void*>(hits));
}

radicle_status radicle_record_get_info(const radicle_env* env,  const radicle_record* record, 
    radicle_record_info* out_info) {
  clear_error();
  if (!radicle_c_detail::all_present(env, record, out_info))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_info are required");
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while reading record metadata", [&] {
    const auto meta = env->value.metadata(*to_ref(record));
    // Invariant: views point into immutable plugin data and are NUL-terminated.
    const auto& owner = to_ref(record)->record->form_key.owner();
    *out_info = radicle_record_info{};
    out_info->owner_plugin = owner.filename().data();
    out_info->local_id = meta.form_key.local().value();
    const auto signature = meta.signature.view();
    std::memcpy(out_info->signature, signature.data(), 4);
    out_info->signature[4] = '\0';
    out_info->plugin_index = meta.plugin;
    out_info->record_flags = meta.flags.value();
    out_info->deleted = meta.deleted ? 1 : 0;
    out_info->editor_id = stored_text(*env, meta.editor_id);
    switch (meta.name.kind) {
      case fo4::env::NameKind::absent:
        out_info->name_kind = RADICLE_NAME_ABSENT;
        break;
      case fo4::env::NameKind::inline_text:
        out_info->name_kind = RADICLE_NAME_INLINE;
        out_info->name_text = stored_text(*env, meta.name.text);
        break;
      case fo4::env::NameKind::string_id:
        out_info->name_kind = RADICLE_NAME_STRING_ID;
        out_info->name_string_id = meta.name.string_id;
        break;
      case fo4::env::NameKind::malformed:
        out_info->name_kind = RADICLE_NAME_MALFORMED;
        break;
    }
    out_info->model_path = stored_text(*env, meta.model);
    if (meta.bounds) {
      out_info->has_bounds = 1;
      for (int i = 0; i < 3; ++i) {
        out_info->bounds_min[i] = meta.bounds->min[static_cast<size_t>(i)];
        out_info->bounds_max[i] = meta.bounds->max[static_cast<size_t>(i)];
      }
    }
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_record_get_short_name(const radicle_env* env,  const radicle_record* record, 
    radicle_record_text* out_text) {
  clear_error();
  if (!radicle_c_detail::all_present(env, record, out_text))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_text are required");
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while reading record short name", [&] {
    const auto* ref = to_ref(record);
    const auto name = fo4::env::decode_record_short_name(env->value.plugin(ref->plugin), *ref->record);
    *out_text = radicle_record_text{};
    switch (name.kind) {
      case fo4::env::NameKind::absent:
        out_text->kind = RADICLE_NAME_ABSENT;
        break;
      case fo4::env::NameKind::inline_text:
        out_text->kind = RADICLE_NAME_INLINE;
        out_text->text = stored_text(*env, name.text);
        break;
      case fo4::env::NameKind::string_id:
        out_text->kind = RADICLE_NAME_STRING_ID;
        out_text->string_id = name.string_id;
        break;
      case fo4::env::NameKind::malformed:
        out_text->kind = RADICLE_NAME_MALFORMED;
        break;
    }
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_version.cpp ---
extern "C" uint32_t radicle_abi_version(void) {
  return RADICLE_ABI_VERSION;
}

extern "C" uint32_t radicle_abi_major(void) {
  return RADICLE_ABI_MAJOR;
}

extern "C" uint32_t radicle_abi_minor(void) {
  return RADICLE_ABI_MINOR;
}

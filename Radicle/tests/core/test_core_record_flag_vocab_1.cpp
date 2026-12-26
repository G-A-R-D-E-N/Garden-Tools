#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

namespace sec_test_record_flag_vocab {
namespace {
// Invariant: these names must stay the identifiers the engine writes today, not xEdit labels such as "Diamond City"; a split marker 65 or a numeric fallback turned into a name is the regression they detect.
std::string vocab_name(std::uint32_t table, std::uint32_t value, radicle_status* status = nullptr) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  const radicle_status result = radicle_vocab_name(table, value, &bytes, &size);
  if (status != nullptr) *status = result;
  std::string text;
  if (result == RADICLE_STATUS_OK) text.assign(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}
constexpr std::uint32_t pack_signature(const char (&s)[5]) {
  return static_cast<std::uint32_t>(static_cast<unsigned char>(s[0])) |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[1])) << 8 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[2])) << 16 |
         static_cast<std::uint32_t>(static_cast<unsigned char>(s[3])) << 24;
}
bool vocab_missing(std::uint32_t table, std::uint32_t value) {
  radicle_status status = RADICLE_STATUS_OK;
  EXPECT_TRUE(vocab_name(table, value, &status).empty());
  return status == RADICLE_STATUS_NOT_FOUND;
}
std::uint32_t traits_of(std::uint32_t signature) {
  std::uint32_t traits = 99;
  EXPECT_EQ(radicle_vocab_signature_traits(signature, &traits), RADICLE_STATUS_OK);
  return traits;
}
}  // namespace
TEST(RecordFlagTables, RecordClassIsKeyedByTheSignatureBytesPackedLittleEndian) {
  EXPECT_EQ(pack_signature("REFR"), 0x52464552u);
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("REFR")), "PlacedObject");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("ACHR")), "PlacedNpc");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("NPC_")), "Npc");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("NOTE")), "Holotape");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("ALCH")), "Ingestible");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("PGRE")), "PlacedTrap");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_RECORD_CLASS, pack_signature("ZOOM")), "Zoom");
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_RECORD_CLASS, pack_signature("XXXX")));
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_RECORD_CLASS, 0));
}
TEST(RecordFlagTables, OmodHasNoClassNameButIsNamedSoTheEnginesOutputIsUnchanged) {
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_RECORD_CLASS, pack_signature("OMOD")));
  EXPECT_EQ(traits_of(pack_signature("OMOD")), static_cast<std::uint32_t>(RADICLE_VOCAB_TRAIT_NAMED));
}
TEST(RecordFlagTables, MarkerTypesAreIdentifiersWithOneMergedEntryAtSixtyFive) {
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 0), "Cave");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 2), "DiamondCity");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 4), "FactoryOrIndustrialSite");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 5), "GovtBuildingOrMonument");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 60), "RailroadFaction");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 61), "Railroad");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 64), "USSConstitution");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_MARKER_TYPE, 65),
            "MechanistLairRaidersettlementVassalsettlementPotentialVassalsettlement");
  for (std::uint32_t value = 0; value <= 65; ++value) {
    EXPECT_FALSE(vocab_name(RADICLE_VOCAB_MARKER_TYPE, value).empty()) << value;
  }
  for (std::uint32_t value = 66; value <= 99; ++value) {
    EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_MARKER_TYPE, value)) << value;
  }
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_MARKER_TYPE, 0xFFFFFFFFu));
}
TEST(RecordFlagTables, SmallValueTablesAnswerOnlyTheirListedValues) {
  const char* levels[] = {"Easy", "Medium", "Hard", "VeryHard"};
  for (std::uint32_t i = 0; i < 4; ++i) EXPECT_EQ(vocab_name(RADICLE_VOCAB_LEVEL, i), levels[i]);
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_LEVEL, 4));
  const char* primitives[] = {"None", "Box", "Sphere", "Plane", "Line", "Ellipsoid"};
  for (std::uint32_t i = 0; i < 6; ++i) EXPECT_EQ(vocab_name(RADICLE_VOCAB_PRIMITIVE_TYPE, i), primitives[i]);
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_PRIMITIVE_TYPE, 6));
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_ACTIVATE_PARENT_FLAGS, 1), "ParentActivateOnly");
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_ACTIVATE_PARENT_FLAGS, 0));
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_ACTIVATE_PARENT_FLAGS, 2));
}
TEST(RecordFlagTables, ScriptPropertyTypesHaveTheFourteenListedValues) {
  const std::pair<std::uint32_t, const char*> listed[] = {
      {1, "Object"},         {2, "String"},          {3, "Int"},           {4, "Float"},
      {5, "Bool"},           {6, "Variable"},        {7, "Struct"},        {11, "ArrayOfObject"},
      {12, "ArrayOfString"}, {13, "ArrayOfInt"},     {14, "ArrayOfFloat"}, {15, "ArrayOfBool"},
      {16, "ArrayOfVariable"}, {17, "ArrayOfStruct"},
  };
  std::uint32_t named = 0;
  for (std::uint32_t value = 0; value < 64; ++value) {
    radicle_status status = RADICLE_STATUS_OK;
    vocab_name(RADICLE_VOCAB_SCRIPT_PROPERTY_TYPE, value, &status);
    if (status == RADICLE_STATUS_OK) ++named;
    else EXPECT_EQ(status, RADICLE_STATUS_NOT_FOUND) << value;
  }
  EXPECT_EQ(named, 14u);
  for (const auto& [value, name] : listed) EXPECT_EQ(vocab_name(RADICLE_VOCAB_SCRIPT_PROPERTY_TYPE, value), name);
}
TEST(RecordFlagTables, OmodPropertyIdsAreNamedPerFormType) {
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_WEAPON_PROPERTY, 29), "Value");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_WEAPON_PROPERTY, 30), "Weight");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_WEAPON_PROPERTY, 94), "ActorValues");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_ARMOR_PROPERTY, 4), "Weight");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_ARMOR_PROPERTY, 5), "Value");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_NPC_PROPERTY, 0), "Keywords");
  EXPECT_EQ(vocab_name(RADICLE_VOCAB_OMOD_NPC_PROPERTY, 5), "MaterialSwaps");
  for (std::uint32_t gap : {5u, 11u, 13u, 14u, 95u}) {
    EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_WEAPON_PROPERTY, gap)) << gap;
  }
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_ARMOR_PROPERTY, 8));
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_ARMOR_PROPERTY, 14));
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_NPC_PROPERTY, 6));
}
TEST(RecordFlagTables, OmodFunctionTypeNamesDependOnTheValueType) {
  const auto op = [](std::uint32_t value_type, std::uint32_t function_type) {
    return vocab_name(RADICLE_VOCAB_OMOD_FUNCTION_TYPE, value_type << 8 | function_type);
  };
  EXPECT_EQ(op(1, 0), "Set");
  EXPECT_EQ(op(1, 1), "MulAdd");
  EXPECT_EQ(op(1, 2), "Add");
  EXPECT_EQ(op(2, 1), "And");
  EXPECT_EQ(op(2, 2), "Or");
  EXPECT_EQ(op(4, 1), "Rem");
  EXPECT_EQ(op(4, 2), "Add");
  EXPECT_EQ(op(6, 1), "MulAdd");
  EXPECT_EQ(op(5, 0), "Set");
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_FUNCTION_TYPE, 5u << 8 | 1u));
  EXPECT_EQ(op(3, 2), "Add");
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_FUNCTION_TYPE, 4u << 8 | 3u));
  EXPECT_TRUE(vocab_missing(RADICLE_VOCAB_OMOD_FUNCTION_TYPE, 7u << 8));
}
TEST(RecordFlagTables, SignatureTraitsAreTheEnginesNamedAndTrapLikeSets) {
  const std::uint32_t named[] = {
      pack_signature("AACT"), pack_signature("ACTI"), pack_signature("AVIF"), pack_signature("AMMO"),
      pack_signature("OMOD"), pack_signature("ARMO"), pack_signature("BOOK"), pack_signature("CELL"),
      pack_signature("CLAS"), pack_signature("CLFM"), pack_signature("CMPO"), pack_signature("CONT"),
      pack_signature("DIAL"), pack_signature("DOOR"), pack_signature("EXPL"), pack_signature("FACT"),
      pack_signature("FLST"), pack_signature("FURN"), pack_signature("HAZD"), pack_signature("HDPT"),
      pack_signature("NOTE"), pack_signature("ALCH"), pack_signature("INGR"), pack_signature("INNR"),
      pack_signature("KYWD"), pack_signature("LIGH"), pack_signature("LCTN"), pack_signature("MGEF"),
      pack_signature("MATT"), pack_signature("MESG"), pack_signature("MISC"), pack_signature("MSTT"),
      pack_signature("MOVT"), pack_signature("NPC_"), pack_signature("ENCH"), pack_signature("PERK"),
      pack_signature("PROJ"), pack_signature("QUST"), pack_signature("RACE"), pack_signature("RFGP"),
      pack_signature("SNCT"), pack_signature("SPEL"), pack_signature("STAT"), pack_signature("SCOL"),
      pack_signature("TACT"), pack_signature("TERM"), pack_signature("TREE"), pack_signature("WATR"),
      pack_signature("WEAP"), pack_signature("WRLD"),
  };
  EXPECT_EQ(std::size(named), 50u);
  for (const std::uint32_t signature : named) {
    EXPECT_EQ(traits_of(signature), static_cast<std::uint32_t>(RADICLE_VOCAB_TRAIT_NAMED));
  }
  const std::uint32_t traps[] = {pack_signature("PARW"), pack_signature("PBAR"), pack_signature("PBEA"),
                                 pack_signature("PCON"), pack_signature("PFLA"), pack_signature("PHZD"),
                                 pack_signature("PMIS"), pack_signature("PGRE")};
  for (const std::uint32_t signature : traps) {
    EXPECT_EQ(traits_of(signature), static_cast<std::uint32_t>(RADICLE_VOCAB_TRAIT_TRAP_LIKE));
  }
  EXPECT_EQ(traits_of(pack_signature("REFR")), 0u);
  EXPECT_EQ(traits_of(pack_signature("XXXX")), 0u);
}
TEST(RecordFlagTables, VocabularyCallsRefuseBadArguments) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_vocab_name(RADICLE_VOCAB_LEVEL, 0, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_vocab_name(RADICLE_VOCAB_LEVEL, 0, &bytes, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_vocab_name(10, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(radicle_vocab_signature_traits(pack_signature("STAT"), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace sec_test_record_flag_vocab

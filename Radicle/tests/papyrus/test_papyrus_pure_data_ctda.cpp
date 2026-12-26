#include "pure_natives_fixtures.hpp"

#include "fo4/papyrus/pure_ctda.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <limits>

namespace {

using namespace fo4::pure_natives_fixtures;
using fo4::CtdaCondition;
using fo4::env::ConditionVerdict;
using fo4::papyrus::PureCtdaContext;

std::vector<std::byte> zstr(const std::string& text) {
  std::vector<std::byte> out;
  out.reserve(text.size() + 1);
  for (char c : text) out.push_back(static_cast<std::byte>(static_cast<unsigned char>(c)));
  out.push_back(std::byte{0});
  return out;
}

std::vector<std::byte> xnam(std::uint32_t factionId, std::int32_t mod, std::uint32_t reaction) {
  fo4::test::ByteWriter b;
  b.u32(factionId);
  b.i32(mod);
  b.u32(reaction);
  return b.bytes;
}

std::vector<std::byte> raceDataWithFlags(std::uint32_t flags) {
  fo4::test::ByteWriter b;
  for (int i = 0; i < 8; ++i) b.u32(0);  // offset 0..31
  b.u32(flags);                          // offset 32: RACE\Flags
  return b.bytes;
}

std::vector<std::byte> snamEntry(std::uint32_t factionId, std::int8_t rank) {
  fo4::test::ByteWriter b;
  b.u32(factionId);
  b.u8(static_cast<std::uint8_t>(rank));
  b.u8(0);
  b.u8(0);
  b.u8(0);
  return b.bytes;
}

std::vector<std::byte> acbsFlags(std::uint32_t flags, std::uint16_t templateFlags = 0) {
  fo4::test::ByteWriter b;
  b.u32(flags);
  for (int i = 0; i < 10; ++i) b.u8(0);  // offset 4..13
  b.u16(templateFlags);                  // offset 14..15: ACBS template flags
  return b.bytes;
}

CtdaCondition makeCtda(std::uint16_t fn, std::uint8_t op, float cmp, std::int32_t p1 = 0, std::int32_t p2 = 0,
                       std::uint8_t lowFlags = 0, std::uint32_t runOn = 0, std::uint32_t ref = 0) {
  CtdaCondition row;
  row.flags_byte = static_cast<std::uint8_t>((op << 5) | (lowFlags & 0x1Fu));
  row.comparison_raw = std::bit_cast<std::uint32_t>(cmp);
  row.function = fn;
  row.param1 = p1;
  row.param2 = p2;
  row.run_on = runOn;
  row.reference = ref;
  return row;
}

TEST(PureDataNatives, UtilityGameTimeToStringFormatsDatesAndTimes) {
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(0.0F)}).value.str, "01/01/0000 - 12:00:00AM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(0.5F)}).value.str, "01/01/0000 - 12:00:00PM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(31.25F)}).value.str, "02/01/0000 - 06:00:00AM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(365.75F)}).value.str, "01/01/0001 - 06:00:00PM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(-5.0F)}).value.str, "01/01/0000 - 12:00:00AM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {floatValue(std::numeric_limits<float>::quiet_NaN())}).value.str,
            "01/01/0000 - 12:00:00AM");
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {stringValue("bad")}).status, Status::TypeMismatch);
  EXPECT_EQ(callStatic("Utility", "GameTimeToString", {}).status, Status::ArgumentCountMismatch);
}

TEST(PureDataNatives, StringUtilHelpersMatchPapyrusSemantics) {
  EXPECT_EQ(callStatic("StringUtil", "GetLength", {stringValue("Sanctuary")}).value.integer, 9);
  EXPECT_EQ(callStatic("StringUtil", "GetNthChar", {stringValue("Vault"), integerValue(2)}).value.str, "u");
  EXPECT_EQ(callStatic("StringUtil", "GetNthChar", {stringValue("Vault"), integerValue(99)}).value.str, "");
  EXPECT_EQ(callStatic("StringUtil", "Find", {stringValue("Hello Vault"), stringValue("vault")}).value.integer, 6);
  EXPECT_EQ(callStatic("StringUtil", "Find", {stringValue("abcabc"), stringValue("ABC"), integerValue(1)}).value.integer,
            3);
  EXPECT_EQ(callStatic("StringUtil", "Find", {stringValue("abc"), stringValue("z")}).value.integer, -1);
  EXPECT_EQ(callStatic("StringUtil", "Substring", {stringValue("Commonwealth"), integerValue(6)}).value.str, "wealth");
  EXPECT_EQ(callStatic("StringUtil", "Substring", {stringValue("Commonwealth"), integerValue(0), integerValue(6)}).value.str,
            "Common");
  EXPECT_EQ(callStatic("StringUtil", "Substring", {stringValue("abc"), integerValue(10)}).value.str, "");
  EXPECT_EQ(callStatic("StringUtil", "AsOrd", {stringValue("A")}).value.integer, 65);
  EXPECT_EQ(callStatic("StringUtil", "AsOrd", {stringValue("")}).value.integer, 0);
  EXPECT_EQ(callStatic("StringUtil", "AsChar", {integerValue(65)}).value.str, "A");
  EXPECT_EQ(callStatic("StringUtil", "AsChar", {integerValue(0)}).value.str, "");
  EXPECT_TRUE(callStatic("StringUtil", "IsLetter", {stringValue("k")}).value.boolean);
  EXPECT_FALSE(callStatic("StringUtil", "IsLetter", {stringValue("9")}).value.boolean);
  EXPECT_TRUE(callStatic("StringUtil", "IsDigit", {stringValue("7")}).value.boolean);
  EXPECT_TRUE(callStatic("StringUtil", "IsPunctuation", {stringValue("!")}).value.boolean);
  EXPECT_TRUE(callStatic("StringUtil", "IsPrintable", {stringValue(" ")}).value.boolean);
}

class ExtendedFormAndCtdaNatives : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_pure_data_ctda_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    std::vector<Rec> records = {
        {"KYWD", 0x810, {{"EDID", zstr("LocTypeSettlement")}}},
        {"KYWD", 0x811, {{"EDID", zstr("ActorTypeHuman")}}},
        {"KYWD", 0x812, {{"EDID", zstr("LocTypeCity")}}},
        {"LCTN", 0x801, {{"EDID", zstr("CommonwealthLoc")}, {"FULL", zstr("Commonwealth")}, {"KSIZ", words({1})}, {"KWDA", words({0x812})}}},
        {"LCTN", 0x802, {{"EDID", zstr("SanctuaryLoc")}, {"PNAM", words({0x801})}, {"KSIZ", words({1})}, {"KWDA", words({0x810})}}},
        {"LCTN", 0x803, {{"EDID", zstr("PlayerHouseLoc")}, {"PNAM", words({0x802})}}},
        {"LCTN", 0x804, {{"EDID", zstr("RedRocketLoc")}, {"PNAM", words({0x802})}}},
        {"LCTN", 0x805, {{"EDID", zstr("DiamondCityLoc")}, {"PNAM", words({0x801})}, {"KSIZ", words({1})}, {"KWDA", words({0x812})}}},
        {"FLST", 0x830, {{"LNAM", words({0x861})}, {"LNAM", words({0x880})}}},
        {"GLOB", 0x840, {{"FLTV", singleFloat(3.0F)}}},
        {"GLOB", 0x841, {{"FLTV", singleFloat(5.0F)}}},
        {"ARMO", 0x850, {{"FULL", zstr("Vault Suit")}, {"KSIZ", words({2})}, {"KWDA", words({0x810, 0x811})}}},
        {"MISC", 0x851, {}},
        {"FACT", 0x860, {{"EDID", zstr("MinutemenFaction")}, {"DATA", words({0x40u | 0x01u})}, {"CRGR", words({0x830})}, {"CRVA", {std::byte{1}, std::byte{0}}}, {"XNAM", xnam(0x861, 10, 2)}, {"XNAM", xnam(0x862, -10, 1)}}},
        {"FACT", 0x861, {{"EDID", zstr("SettlerFaction")}, {"DATA", words({0x00u})}}},
        {"FACT", 0x862, {{"EDID", zstr("RaiderFaction")}, {"DATA", words({0x40u})}, {"CRVA", {std::byte{0}, std::byte{1}}}}},
        {"VTYP", 0x870, {{"EDID", zstr("MaleDefault")}}},
        {"VTYP", 0x871, {{"EDID", zstr("FemaleDefault")}}},
        {"SPEL", 0x875, {{"EDID", zstr("HumanAbility0")}}},
        {"SPEL", 0x876, {{"EDID", zstr("HumanAbility1")}}},
        {"RACE", 0x878, {{"EDID", zstr("HumanRace")}, {"FULL", zstr("Human")}, {"DATA", raceDataWithFlags(0x01u | 0x200000u)}, {"WNAM", words({0x850})}, {"VTCK", words({0x870, 0x871})}, {"SPLO", words({0x875})}, {"SPLO", words({0x876})}}},
        {"RACE", 0x879, {{"EDID", zstr("GhoulRace")}, {"FULL", zstr("Ghoul")}, {"VTCK", words({0x870, 0x871})}}},
        {"NPC_", 0x880, {{"EDID", zstr("Preston")}, {"FULL", zstr("Preston Garvey")}, {"ACBS", acbsFlags(0)}, {"RNAM", words({0x878})}, {"SNAM", snamEntry(0x860, 2)}, {"KSIZ", words({1})}, {"KWDA", words({0x811})}}},
        {"NPC_", 0x881, {{"EDID", zstr("Nora")}, {"ACBS", acbsFlags(1)}, {"RNAM", words({0x878})}, {"VTCK", words({0x871})}}},
        {"NPC_", 0x882, {{"EDID", zstr("TemplatedVoiceOnly")}, {"ACBS", acbsFlags(0)}, {"RNAM", words({0x878})}, {"TPLT", words({0x881})}}},
        {"NPC_", 0x883, {{"EDID", zstr("TemplatedTraits")}, {"ACBS", acbsFlags(0, 0x0001u)}, {"RNAM", words({0x879})}, {"TPLT", words({0x881})}}},
        {"MESG", 0x890, {{"FULL", zstr("Tutorial")}, {"DESC", zstr("Press E to activate.")}, {"DNAM", words({1u})}, {"ITXT", zstr("OK")}, {"ITXT", zstr("Cancel")}}},
        {"MESG", 0x891, {{"DESC", zstr("Toast notice")}, {"DNAM", words({2u})}}},
        {"QUST", 0x8A0, {{"EDID", zstr("MQ101")}, {"FULL", zstr("War Never Changes")}}},
    };
    writePlugin("Data.esm", records);
    const std::filesystem::path paths[] = {root_ / "Data.esm"};
    env_ = std::make_unique<fo4::env::Environment>(fo4::env::Environment::load(paths));
  }

  void TearDown() override {
    env_.reset();
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  void writePlugin(const std::string& name, const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto header = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, header);
    std::size_t at = 0;
    while (at < records.size()) {
      const auto group = fo4::test::begin_group(out, records[at].signature, 0);
      const std::string signature = records[at].signature;
      for (; at < records.size() && records[at].signature == signature; ++at) {
        const auto record = fo4::test::begin_record(out, signature, 0, records[at].id, 131);
        for (const auto& [tag, bytes] : records[at].subs) fo4::test::write_subrecord(out, tag, bytes);
        fo4::test::end_record(out, record);
      }
      fo4::test::end_group(out, group);
    }
    std::ofstream file(root_ / name, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }

  static fo4::FormKey key(std::uint32_t id) {
    return fo4::FormKey{fo4::PluginKey::from_filename("Data.esm"), fo4::LocalFormId{id}};
  }

  std::uint64_t handle(const fo4::FormKey& form) {
    for (const auto& [known, value] : handles_) {
      if (value == form) return known;
    }
    const std::uint64_t made = kEngineHandleBit | (handles_.size() + 1);
    handles_.emplace(made, form);
    return made;
  }

  Value object(std::uint32_t id, const char* type) { return objectValue(handle(key(id)), type, ""); }

  FormData makeFormData() {
    FormData made;
    made.environment = env_.get();
    made.keyOf = [this](const fo4::papyrus::ObjectRef& ref) -> std::optional<fo4::FormKey> {
      const auto found = handles_.find(ref.handle);
      return found == handles_.end() ? std::nullopt : std::optional<fo4::FormKey>(found->second);
    };
    made.handleFor = [this](const fo4::FormKey& form) -> std::optional<std::uint64_t> { return handle(form); };
    return made;
  }

  Outcome invoke(const std::string& scriptName, const std::string& function, const Value& self,
                 std::vector<Value> args = {}) {
    if (natives_.empty()) {
      formData_ = makeFormData();
      natives_ = fo4::papyrus::formNatives(formData_);
    }
    const NativeRegistration& registration = builtin(natives_, scriptName, function);
    NativeResult result;
    Outcome outcome;
    outcome.ok = registration.invoke(NativeCall{self, scriptName, function, args, true}, result);
    outcome.value = result.value;
    outcome.status = result.status;
    return outcome;
  }

  std::filesystem::path root_;
  std::unique_ptr<fo4::env::Environment> env_;
  std::map<std::uint64_t, fo4::FormKey> handles_;
  FormData formData_;
  std::vector<BuiltinNative> natives_;
};

TEST_F(ExtendedFormAndCtdaNatives, FormNameKeywordStringAndGetKeywords) {
  const Value suit = object(0x850, "Armor");
  EXPECT_EQ(invoke("Form", "GetName", suit).value.str, "Vault Suit");
  EXPECT_EQ(invoke("Form", "GetName", object(0x8A0, "Quest")).value.str, "War Never Changes");
  EXPECT_EQ(invoke("Form", "GetName", object(0x851, "MiscObject")).value.str, "");
  EXPECT_TRUE(invoke("Form", "HasKeywordString", suit, {stringValue("loctypesettlement")}).value.boolean);
  EXPECT_TRUE(invoke("Form", "HasKeywordString", suit, {stringValue("ActorTypeHuman")}).value.boolean);
  EXPECT_FALSE(invoke("Form", "HasKeywordString", suit, {stringValue("MissingKeyword")}).value.boolean);

  const Outcome kws = invoke("Form", "GetKeywords", suit);
  ASSERT_TRUE(kws.ok);
  ASSERT_EQ(kws.value.type, ValueType::Array);
  ASSERT_NE(kws.value.array, nullptr);
  ASSERT_EQ(kws.value.array->elements.size(), 2u);
  EXPECT_EQ(kws.value.array->elements[0].object->handle, handle(key(0x810)));
  EXPECT_EQ(kws.value.array->elements[1].object->handle, handle(key(0x811)));
}

TEST_F(ExtendedFormAndCtdaNatives, LocationHasKeywordIsSameLocationAndHasCommonParent) {
  const Value sanctuary = object(0x802, "Location");
  const Value house = object(0x803, "Location");
  const Value redRocket = object(0x804, "Location");
  const Value diamondCity = object(0x805, "Location");
  const Value kwSettlement = object(0x810, "Keyword");
  const Value kwCity = object(0x812, "Keyword");

  EXPECT_TRUE(invoke("Location", "HasKeyword", sanctuary, {kwSettlement}).value.boolean);
  EXPECT_FALSE(invoke("Location", "HasKeyword", house, {kwSettlement}).value.boolean);
  EXPECT_TRUE(invoke("Location", "IsSameLocation", house, {house}).value.boolean);
  EXPECT_FALSE(invoke("Location", "IsSameLocation", house, {redRocket}).value.boolean);
  EXPECT_TRUE(invoke("Location", "IsSameLocation", house, {redRocket, kwSettlement}).value.boolean);
  EXPECT_FALSE(invoke("Location", "IsSameLocation", house, {diamondCity, kwCity}).value.boolean);
  EXPECT_FALSE(invoke("Location", "IsSameLocation", house, {noneValue()}).value.boolean);

  EXPECT_TRUE(invoke("Location", "HasCommonParent", house, {redRocket}).value.boolean);
  EXPECT_TRUE(invoke("Location", "HasCommonParent", house, {redRocket, kwSettlement}).value.boolean);
  EXPECT_TRUE(invoke("Location", "HasCommonParent", house, {diamondCity, kwCity}).value.boolean);
  EXPECT_FALSE(invoke("Location", "HasCommonParent", house, {diamondCity, kwSettlement}).value.boolean);
}

TEST_F(ExtendedFormAndCtdaNatives, FactionRaceKeywordAndMessageMetadataNatives) {
  const Value minutemen = object(0x860, "Faction");
  const Value settlers = object(0x861, "Faction");
  const Value raiders = object(0x862, "Faction");
  EXPECT_EQ(invoke("Faction", "GetReaction", minutemen, {settlers}).value.integer, 2);
  EXPECT_EQ(invoke("Faction", "GetReaction", minutemen, {raiders}).value.integer, 1);
  EXPECT_EQ(invoke("Faction", "GetReaction", settlers, {raiders}).value.integer, 0);
  EXPECT_TRUE(invoke("Faction", "IsFactionInCrimeGroup", minutemen, {settlers}).value.boolean);
  EXPECT_FALSE(invoke("Faction", "IsFactionInCrimeGroup", minutemen, {raiders}).value.boolean);
  EXPECT_TRUE(invoke("Faction", "CanPayCrimeGold", minutemen).value.boolean);
  EXPECT_FALSE(invoke("Faction", "CanPayCrimeGold", raiders).value.boolean);
  EXPECT_TRUE(invoke("Faction", "IsFactionFlagSet", minutemen, {integerValue(0x40)}).value.boolean);
  EXPECT_FALSE(invoke("Faction", "IsFactionFlagSet", settlers, {integerValue(0x40)}).value.boolean);

  const Outcome foundRace = invoke("Race", "GetRace", noneValue(), {stringValue("humanrace")});
  ASSERT_TRUE(foundRace.ok);
  ASSERT_EQ(foundRace.value.type, ValueType::Object);
  EXPECT_EQ(foundRace.value.object->handle, handle(key(0x878)));
  EXPECT_EQ(invoke("Race", "GetRace", noneValue(), {stringValue("NoSuchRace")}).value.type, ValueType::None);

  const Value human = object(0x878, "Race");
  EXPECT_TRUE(invoke("Race", "IsRaceFlagSet", human, {integerValue(0x01)}).value.boolean);
  EXPECT_FALSE(invoke("Race", "IsRaceFlagSet", human, {integerValue(0x04)}).value.boolean);
  EXPECT_EQ(invoke("Race", "GetSkin", human).value.object->handle, handle(key(0x850)));
  EXPECT_EQ(invoke("Race", "GetDefaultVoiceType", human, {boolValue(false)}).value.object->handle, handle(key(0x870)));
  EXPECT_EQ(invoke("Race", "GetDefaultVoiceType", human, {boolValue(true)}).value.object->handle, handle(key(0x871)));
  EXPECT_EQ(invoke("Race", "GetSpellCount", human).value.integer, 2);
  EXPECT_EQ(invoke("Race", "GetNthSpell", human, {integerValue(1)}).value.object->handle, handle(key(0x876)));
  EXPECT_EQ(invoke("Race", "GetNthSpell", human, {integerValue(5)}).value.type, ValueType::None);

  const Outcome foundKw = invoke("Keyword", "GetKeyword", noneValue(), {stringValue("actortypehuman")});
  ASSERT_TRUE(foundKw.ok);
  EXPECT_EQ(foundKw.value.object->handle, handle(key(0x811)));
  EXPECT_EQ(invoke("Keyword", "GetString", object(0x811, "Keyword")).value.str, "ActorTypeHuman");

  const Value msgBox = object(0x890, "Message");
  const Value toast = object(0x891, "Message");
  EXPECT_EQ(invoke("Form", "GetName", msgBox).value.str, "Tutorial");
  EXPECT_EQ(invoke("Message", "GetDescription", msgBox).value.str, "Press E to activate.");
  EXPECT_EQ(invoke("Message", "GetButtonCount", msgBox).value.integer, 2);
  EXPECT_EQ(invoke("Message", "GetFlags", msgBox).value.integer, 1);
  EXPECT_TRUE(invoke("Message", "IsMessageBox", msgBox).value.boolean);
  EXPECT_FALSE(invoke("Message", "IsMessageBox", toast).value.boolean);
  EXPECT_EQ(invoke("Message", "GetButtonCount", toast).value.integer, 0);
}

TEST_F(ExtendedFormAndCtdaNatives, PureCtdaEvaluatesRecordsNpcQuestAndVmGlobalOverrides) {
  const fo4::env::RecordRef* owner = env_->winner(key(0x8A0));
  ASSERT_NE(owner, nullptr);

  PureCtdaContext ctx;
  ctx.environment = env_.get();
  ctx.subject = key(0x880);          // Preston (male, HumanRace, Minutemen rank 2, ActorTypeHuman)
  ctx.target = key(0x881);           // Nora (female, HumanRace, FemaleDefault voice)
  ctx.subjectLocation = key(0x802);  // SanctuaryLoc (LocTypeSettlement)
  ctx.questRunning = [](const fo4::FormKey& q) -> std::optional<bool> { return q.local().value() == 0x8A0; };
  ctx.questStage = [](const fo4::FormKey&) -> std::optional<std::int32_t> { return 20; };
  ctx.questStageDone = [](const fo4::FormKey&, std::int32_t stage) -> std::optional<bool> { return stage == 10; };
  ctx.questCompleted = [](const fo4::FormKey&) -> std::optional<bool> { return false; };

  const std::vector<CtdaCondition> allTrue = {
      makeCtda(74, 0, 3.0F, 0x840),   // GetGlobalValue(0x840) == 3.0
      makeCtda(72, 0, 1.0F, 0x880),   // GetIsID(Preston) == 1
      makeCtda(560, 0, 1.0F, 0x811),  // HasKeyword(ActorTypeHuman) == 1
      makeCtda(562, 0, 1.0F, 0x810),  // LocationHasKeyword(LocTypeSettlement) == 1
      makeCtda(372, 0, 1.0F, 0x830),  // IsInList(0x830) == 1
      makeCtda(69, 0, 1.0F, 0x878),   // GetIsRace(HumanRace) == 1
      makeCtda(70, 0, 1.0F, 0),       // GetIsSex(Male) == 1
      makeCtda(71, 0, 1.0F, 0x860),   // GetInFaction(Minutemen) == 1
      makeCtda(73, 3, 2.0F, 0x860),   // GetFactionRank(Minutemen) >= 2
      makeCtda(426, 0, 1.0F, 0x870),  // GetIsVoiceType(MaleDefault via Race fallback) == 1
      makeCtda(70, 0, 1.0F, 1, 0, fo4::k_ctda_flag_swap, 0),  // Swap -> Nora GetIsSex(Female) == 1
      makeCtda(56, 0, 1.0F, 0x8A0),   // GetQuestRunning(MQ101) == 1
      makeCtda(58, 0, 20.0F, 0x8A0),  // GetStage(MQ101) == 20
      makeCtda(59, 0, 1.0F, 0x8A0, 10),  // GetStageDone(MQ101, 10) == 1
      makeCtda(543, 0, 0.0F, 0x8A0),  // GetQuestCompleted(MQ101) == 0
  };
  const auto res = fo4::papyrus::evaluatePureConditions(ctx, *owner, allTrue);
  EXPECT_EQ(res.verdict, ConditionVerdict::true_value);
  EXPECT_EQ(res.rows_evaluated, allTrue.size());

  // Unsupported alias flag must report unevaluable rather than silently false.
  const std::vector<CtdaCondition> aliasCond = {makeCtda(560, 0, 1.0F, 0x811, 0, fo4::k_ctda_flag_aliases)};
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(ctx, *owner, aliasCond).verdict, ConditionVerdict::unevaluable);

  // Runtime integration: GlobalVariable.SetValue inside VM updates Runtime::evaluatePureConditions immediately.
  const PexObject form = script("Form", "");
  const PexObject glob = script("GlobalVariable", "Form");
  const PexObject probe = script(
      "Probe", "",
      {method("Bump", "None", {PexTypedName{"g", "GlobalVariable"}}, {},
              {ins("callmethod", {operand(PexValueType::Identifier, "SetValue"),
                                  operand(PexValueType::Identifier, "g"),
                                  operand(PexValueType::Identifier, "::nonevar"),
                                  real(5.0F)}),
               ins("return", {operand(PexValueType::None, "")})})});
  Runtime runtime({&form, &glob, &probe});
  runtime.setFormData(makeFormData());

  // Compare Global 0x840 == Global 0x841 (UseGlobal flag): initially 3.0 != 5.0 -> false.
  CtdaCondition useGlobalRow = makeCtda(74, 0, 0.0F, 0x840, 0, fo4::k_ctda_flag_use_global);
  useGlobalRow.comparison_raw = 0x841;
  const std::vector<CtdaCondition> globalEq = {useGlobalRow};
  EXPECT_EQ(runtime.evaluatePureConditions(*owner, globalEq).verdict, ConditionVerdict::false_value);

  runProbe(runtime, "Bump", {object(0x840, "GlobalVariable")});
  EXPECT_EQ(runtime.evaluatePureConditions(*owner, globalEq).verdict, ConditionVerdict::true_value);
}

TEST_F(ExtendedFormAndCtdaNatives, PureCtdaResolvesNpcTemplatesAndGatesSubjectLocation) {
  const fo4::env::RecordRef* owner = env_->winner(key(0x8A0));
  ASSERT_NE(owner, nullptr);

  // TPLT voice inheritance resolves template VTCK (FemaleDefault 0x871) before MaleDefault race fallback.
  PureCtdaContext voiceCtx;
  voiceCtx.environment = env_.get();
  voiceCtx.subject = key(0x882);
  const std::vector<CtdaCondition> templatedVoice = {
      makeCtda(426, 0, 1.0F, 0x871),  // GetIsVoiceType(FemaleDefault from TPLT Nora) == 1
      makeCtda(70, 0, 1.0F, 0),       // use_traits not set -> own Male sex
  };
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(voiceCtx, *owner, templatedVoice).verdict,
            ConditionVerdict::true_value);

  // use_traits template inheritance resolves Nora's HumanRace (0x878) and Female sex (1) over local GhoulRace/Male.
  PureCtdaContext traitsCtx;
  traitsCtx.environment = env_.get();
  traitsCtx.subject = key(0x883);
  const std::vector<CtdaCondition> templatedTraits = {
      makeCtda(69, 0, 1.0F, 0x878),  // GetIsRace(HumanRace from template) == 1
      makeCtda(69, 0, 0.0F, 0x879),  // GetIsRace(local GhoulRace) == 0
      makeCtda(70, 0, 1.0F, 1),      // GetIsSex(Female from template) == 1
  };
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(traitsCtx, *owner, templatedTraits).verdict,
            ConditionVerdict::true_value);

  // LocationHasKeyword uses subjectLocation only when targeting Subject, not Target or non-LCTN Reference.
  PureCtdaContext locCtx;
  locCtx.environment = env_.get();
  locCtx.subject = key(0x880);
  locCtx.target = key(0x881);
  locCtx.subjectLocation = key(0x802);  // SanctuaryLoc (LocTypeSettlement 0x810)
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(locCtx, *owner, std::array{makeCtda(562, 0, 1.0F, 0x810, 0, 0, 0)})
                .verdict,
            ConditionVerdict::true_value);
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(
                locCtx, *owner, std::array{makeCtda(562, 0, 1.0F, 0x810, 0, fo4::k_ctda_flag_swap, 1)})
                .verdict,
            ConditionVerdict::true_value);
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(locCtx, *owner, std::array{makeCtda(562, 0, 1.0F, 0x810, 0, 0, 1)})
                .verdict,
            ConditionVerdict::unevaluable);
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(
                locCtx, *owner, std::array{makeCtda(562, 0, 1.0F, 0x810, 0, fo4::k_ctda_flag_swap, 0)})
                .verdict,
            ConditionVerdict::unevaluable);
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(locCtx, *owner,
                                                 std::array{makeCtda(562, 0, 1.0F, 0x810, 0, 0, 2, 0x881)})
                .verdict,
            ConditionVerdict::unevaluable);
  // Explicit LCTN reference on run_on=2 still evaluates that LCTN directly.
  EXPECT_EQ(fo4::papyrus::evaluatePureConditions(locCtx, *owner,
                                                 std::array{makeCtda(562, 0, 1.0F, 0x812, 0, 0, 2, 0x805)})
                .verdict,
            ConditionVerdict::true_value);
}

}  // namespace

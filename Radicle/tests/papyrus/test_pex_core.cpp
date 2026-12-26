#include <gtest/gtest.h>
#include "fo4/pex/pex.hpp"
#include "corruption_harness.hpp"
#include "papyrus_test_helpers.hpp"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_pex {
using fo4::pex::PexDebugFunction;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexProperty;
using fo4::pex::PexPropertyGroup;
using fo4::pex::PexState;
using fo4::pex::PexStruct;
using fo4::pex::PexStructMember;
using fo4::pex::PexStructOrder;
using fo4::pex::PexTypedName;
using fo4::pex::PexUserFlag;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;
using fo4::pex::PexVariable;

namespace {

using fo4::papyrus_test_helpers::identifier;

using fo4::papyrus_test_helpers::integer;

PexValue none() { return PexValue{}; }

PexTypedName typed(std::string name, std::string type) {
  return PexTypedName{std::move(name), std::move(type)};
}

PexFile syntheticFile() {
  PexFile pex;
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;
  pex.compilationTime = 0x0102030405060708LL;
  pex.sourceFileName = "Synthetic.psc";
  pex.userName = "garden";
  pex.computerName = "garden-box";
  pex.hasDebugInfo = true;
  pex.modificationTime = 0x1122334455667788LL;

  PexDebugFunction debug;
  debug.objectName = "SyntheticObject";
  debug.stateName = "";
  debug.functionName = "Run";
  debug.functionType = 0;
  debug.lineNumbers = {1, 2, 3};
  pex.debugFunctions.push_back(debug);

  PexPropertyGroup group;
  group.objectName = "SyntheticObject";
  group.groupName = "Group";
  group.docString = "group doc";
  group.userFlags = 7;
  group.propertyNames = {"Count"};
  pex.propertyGroups.push_back(group);

  PexStructOrder order;
  order.objectName = "SyntheticObject";
  order.orderName = "Order";
  order.memberNames = {"X"};
  pex.structOrders.push_back(order);

  pex.userFlags.push_back(PexUserFlag{"Hidden", 0});
  pex.userFlags.push_back(PexUserFlag{"Conditional", 1});

  PexStruct point;
  point.name = "Point";
  PexStructMember member;
  member.name = "X";
  member.type = "Int";
  member.userFlags = 0;
  member.defaultValue = integer(3);
  member.isConst = false;
  member.docString = "member doc";
  point.members.push_back(member);

  PexVariable variable;
  variable.name = "Count";
  variable.type = "Int";
  variable.userFlags = 0;
  variable.defaultValue = integer(0x11223344);
  variable.isConst = false;

  PexProperty property;
  property.name = "Count";
  property.type = "Int";
  property.docString = "property doc";
  property.userFlags = 0;
  property.flags = 0x07;
  property.autoVarName = "::Count_var";

  PexFunction function;
  function.name = "Run";
  function.returnType = "None";
  function.docString = "function doc";
  function.userFlags = 0;
  function.isGlobal = false;
  function.isNative = false;
  function.params.push_back(typed("a", "Int"));
  function.locals.push_back(typed("t", "Float"));

  PexInstruction assign;
  assign.opCode = 13;
  assign.args = {identifier("Count"), integer(5)};
  function.instructions.push_back(assign);

  PexInstruction call;
  call.opCode = 23;
  call.args = {identifier("Count"), identifier("Run"), identifier("Count"), integer(1)};
  function.instructions.push_back(call);

  PexInstruction ret;
  ret.opCode = 26;
  ret.args = {none()};
  function.instructions.push_back(ret);

  PexState state;
  state.name = "";
  state.functions.push_back(function);

  PexObject object;
  object.name = "SyntheticObject";
  object.parentClassName = "ObjectReference";
  object.docString = "object doc";
  object.isConst = false;
  object.userFlags = 0;
  object.autoStateName = "";
  object.sizeIncludesItself = true;
  object.structs.push_back(point);
  object.variables.push_back(variable);
  object.properties.push_back(property);
  object.states.push_back(state);
  pex.objects.push_back(object);

  pex.rebuildStringTable();
  return pex;
}

std::vector<std::uint8_t> encoded(const PexFile& pex) { return pex.toBytes(); }

std::size_t findSequence(const std::vector<std::uint8_t>& haystack,
                         const std::vector<std::uint8_t>& needle) {
  if (needle.empty() || needle.size() > haystack.size()) return std::string::npos;
  for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
    bool match = true;
    for (std::size_t k = 0; k < needle.size(); ++k) {
      if (haystack[i + k] != needle[k]) {
        match = false;
        break;
      }
    }
    if (match) return i;
  }
  return std::string::npos;
}

void expectParseError(const std::vector<std::uint8_t>& bytes, const std::string& expected) {
  try {
    static_cast<void>(PexFile::fromBytes(bytes));
    FAIL() << "expected a parse error";
  } catch (const std::runtime_error& e) {
    EXPECT_NE(std::string(e.what()).find(expected), std::string::npos) << e.what();
  } catch (...) {
    FAIL() << "expected std::runtime_error";
  }
}

void expectAnyParseError(const std::vector<std::uint8_t>& bytes) {
  try {
    static_cast<void>(PexFile::fromBytes(bytes));
    FAIL() << bytes.size() << "-byte prefix parsed";
  } catch (const std::runtime_error&) {
  } catch (...) {
    FAIL() << bytes.size() << "-byte prefix threw a non-runtime_error exception";
  }
}

}

TEST(Pex, HeaderFieldsSurviveARoundTrip) {
  const auto bytes = encoded(syntheticFile());
  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.majorVersion, 3);
  EXPECT_EQ(decoded.minorVersion, 9);
  EXPECT_EQ(decoded.gameId, 2);
  EXPECT_EQ(decoded.compilationTime, 0x0102030405060708LL);
  EXPECT_EQ(decoded.sourceFileName, "Synthetic.psc");
  EXPECT_EQ(decoded.userName, "garden");
  EXPECT_EQ(decoded.computerName, "garden-box");
  EXPECT_TRUE(decoded.hasDebugInfo);
  EXPECT_EQ(decoded.modificationTime, 0x1122334455667788LL);
}

TEST(Pex, DebugSectionsSurviveARoundTrip) {
  const auto bytes = encoded(syntheticFile());
  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.debugFunctions.size(), 1u);
  EXPECT_EQ(decoded.debugFunctions[0].objectName, "SyntheticObject");
  EXPECT_EQ(decoded.debugFunctions[0].functionName, "Run");
  EXPECT_EQ(decoded.debugFunctions[0].lineNumbers, (std::vector<std::uint16_t>{1, 2, 3}));
  ASSERT_EQ(decoded.propertyGroups.size(), 1u);
  EXPECT_EQ(decoded.propertyGroups[0].groupName, "Group");
  EXPECT_EQ(decoded.propertyGroups[0].propertyNames, (std::vector<std::string>{"Count"}));
  ASSERT_EQ(decoded.structOrders.size(), 1u);
  EXPECT_EQ(decoded.structOrders[0].memberNames, (std::vector<std::string>{"X"}));
  ASSERT_EQ(decoded.userFlags.size(), 2u);
  EXPECT_EQ(decoded.userFlags[0].name, "Hidden");
  EXPECT_EQ(decoded.userFlags[1].index, 1);
}

TEST(Pex, ObjectModelSurvivesARoundTrip) {
  const auto bytes = encoded(syntheticFile());
  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.objects.size(), 1u);
  const PexObject& object = decoded.objects[0];
  EXPECT_EQ(object.name, "SyntheticObject");
  EXPECT_EQ(object.parentClassName, "ObjectReference");
  EXPECT_EQ(object.docString, "object doc");
  ASSERT_EQ(object.structs.size(), 1u);
  EXPECT_EQ(object.structs[0].name, "Point");
  ASSERT_EQ(object.structs[0].members.size(), 1u);
  EXPECT_EQ(object.structs[0].members[0].docString, "member doc");
  ASSERT_EQ(object.variables.size(), 1u);
  ASSERT_TRUE(object.variables[0].defaultValue.has_value());
  EXPECT_EQ(object.variables[0].defaultValue->int_, 0x11223344);
  ASSERT_EQ(object.properties.size(), 1u);
  EXPECT_TRUE(object.properties[0].isAutoVar());
  EXPECT_TRUE(object.properties[0].canRead());
  EXPECT_TRUE(object.properties[0].canWrite());
  EXPECT_EQ(object.properties[0].autoVarName, "::Count_var");
}

TEST(Pex, InstructionsSurviveARoundTrip) {
  const auto bytes = encoded(syntheticFile());
  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.objects.size(), 1u);
  ASSERT_EQ(decoded.objects[0].states.size(), 1u);
  ASSERT_EQ(decoded.objects[0].states[0].functions.size(), 1u);
  const PexFunction& function = decoded.objects[0].states[0].functions[0];
  EXPECT_EQ(function.name, "Run");
  EXPECT_EQ(function.returnType, "None");
  ASSERT_EQ(function.params.size(), 1u);
  EXPECT_EQ(function.params[0].type, "Int");
  ASSERT_EQ(function.locals.size(), 1u);
  EXPECT_EQ(function.locals[0].type, "Float");
  ASSERT_EQ(function.instructions.size(), 3u);
  EXPECT_EQ(function.instructions[0].opCode, 13);
  EXPECT_EQ(function.instructions[0].mnemonic, "assign");
  EXPECT_EQ(function.instructions[0].fixedArgCount, 2);
  ASSERT_EQ(function.instructions[0].args.size(), 2u);
  EXPECT_EQ(function.instructions[0].args[0].str, "Count");
  EXPECT_EQ(function.instructions[0].args[1].int_, 5);
  EXPECT_EQ(function.instructions[1].opCode, 23);
  EXPECT_TRUE(function.instructions[1].hasVarArgs);
  EXPECT_EQ(function.instructions[1].args.size(), 4u);
  EXPECT_EQ(function.instructions[2].opCode, 26);
  EXPECT_EQ(function.instructions[2].args[0].type, PexValueType::None);
}

TEST(Pex, OpcodeTableIsTheFallout4Table) {
  EXPECT_EQ(std::size(PexFile::kOpCodes), 48u);
  EXPECT_STREQ(PexFile::kOpCodes[0].name, "nop");
  EXPECT_STREQ(PexFile::kOpCodes[46].name, "array_clear");
  EXPECT_STREQ(PexFile::kOpCodes[47].name, "array_getallmatchingstructs");
  EXPECT_TRUE(PexFile::kOpCodes[23].varargs);
  EXPECT_TRUE(PexFile::kOpCodes[24].varargs);
  EXPECT_TRUE(PexFile::kOpCodes[25].varargs);
  for (std::size_t i = 0; i < std::size(PexFile::kOpCodes); ++i) {
    if (i != 23u && i != 24u && i != 25u) {
      EXPECT_FALSE(PexFile::kOpCodes[i].varargs);
    }
  }
}

TEST(Pex, EveryOpcodeHasItsOwnMnemonic) {
  std::set<std::string_view> mnemonics;
  for (const PexFile::OpMeta& meta : PexFile::kOpCodes) {
    EXPECT_FALSE(std::string_view(meta.name).empty());
    EXPECT_TRUE(mnemonics.insert(meta.name).second) << meta.name;
  }
}

TEST(Pex, LatentValueOperandsPreserveEveryEightBitCharacter) {
  PexFile pex = syntheticFile();
  const std::string high = "\x80\xA9\xFE\xFF";
  PexValue stringValue;
  stringValue.type = PexValueType::String;
  stringValue.str = high;
  pex.objects[0].states[0].functions[0].instructions[0].args[0] = stringValue;
  pex.rebuildStringTable();

  const auto bytes = encoded(pex);
  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.objects[0].states[0].functions[0].instructions[0].args[0].str, high);
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(Pex, TrailingBytesArePreserved) {
  PexFile pex = syntheticFile();
  pex.trailingBytes = {0x00, 0x7F, 0x80, 0xFF};
  const auto bytes = encoded(pex);
  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.trailingBytes, pex.trailingBytes);
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(Pex, ObjectSizeConventionIsRecordedAndReproduced) {
  PexFile withItself = syntheticFile();
  PexFile bodyOnly = syntheticFile();
  bodyOnly.objects[0].sizeIncludesItself = false;

  const auto itselfBytes = encoded(withItself);
  const auto bodyBytes = encoded(bodyOnly);

  const PexFile decodedItself = PexFile::fromBytes(itselfBytes);
  const PexFile decodedBody = PexFile::fromBytes(bodyBytes);
  EXPECT_TRUE(decodedItself.objects[0].sizeIncludesItself);
  EXPECT_FALSE(decodedBody.objects[0].sizeIncludesItself);
  EXPECT_EQ(decodedItself.toBytes(), itselfBytes);
  EXPECT_EQ(decodedBody.toBytes(), bodyBytes);
  EXPECT_NE(itselfBytes, bodyBytes);
}

TEST(Pex, UnusedStringTableEntriesAreNotRebuiltOnWrite) {
  PexFile pex = syntheticFile();
  pex.stringTable.insert(pex.stringTable.begin(), "UnusedLeadingEntry");
  const auto bytes = encoded(pex);
  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.stringTable.front(), "UnusedLeadingEntry");
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(Pex, EmptyAndBadMagicFailClosed) {
  expectParseError({}, "Unexpected end of .pex data");
  expectParseError({0x00, 0x00, 0x00, 0x00}, "Not a .pex file");
  expectParseError({0xFA, 0x57, 0xC0, 0xDE}, "big-endian");
}

TEST(Pex, TruncatedFileFailsClosed) {
  const auto bytes = encoded(syntheticFile());
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    expectAnyParseError(std::vector<std::uint8_t>(bytes.begin(), bytes.begin() + length));
  }
}

TEST(Pex, ForeignGameIdFailsClosed) {
  std::vector<std::uint8_t> bytes = encoded(syntheticFile());
  ASSERT_GE(bytes.size(), 8u);
  bytes[6] = 1;
  bytes[7] = 0;
  expectParseError(bytes, "is for game id");
}

TEST(Pex, ValueTypeTagBeyondFiveFailsClosed) {
  std::vector<std::uint8_t> bytes = encoded(syntheticFile());
  const std::vector<std::uint8_t> integerMarker = {0x03, 0x44, 0x33, 0x22, 0x11};
  const std::size_t at = findSequence(bytes, integerMarker);
  ASSERT_NE(at, std::string::npos);
  bytes[at] = 0x06;
  expectParseError(bytes, "Invalid value type tag");
}

TEST(Pex, WritingAnUnknownOpcodeFailsClosed) {
  PexFile pex = syntheticFile();
  pex.objects[0].states[0].functions[0].instructions[0].opCode = 0xFF;
  EXPECT_THROW(static_cast<void>(pex.toBytes()), std::runtime_error);
}

TEST(Pex, WritingWrongOperandCountFailsClosed) {
  PexFile pex = syntheticFile();
  pex.objects[0].states[0].functions[0].instructions[0].args = {identifier("Count")};
  EXPECT_THROW(static_cast<void>(pex.toBytes()), std::runtime_error);
}

TEST(Pex, WritingALineTableThatDisagreesWithTheInstructionCountFailsClosed) {
  PexFile fewer = syntheticFile();
  fewer.debugFunctions[0].lineNumbers = {1, 2};
  EXPECT_THROW(static_cast<void>(fewer.toBytes()), std::runtime_error);

  PexFile more = syntheticFile();
  more.debugFunctions[0].lineNumbers = {1, 2, 3, 4};
  EXPECT_THROW(static_cast<void>(more.toBytes()), std::runtime_error);

  PexFile unmatched = syntheticFile();
  unmatched.debugFunctions[0].functionName = "Missing";
  unmatched.debugFunctions[0].lineNumbers = {1};
  unmatched.rebuildStringTable();
  EXPECT_NO_THROW(static_cast<void>(unmatched.toBytes()));
}

TEST(Pex, WritingAStringOutsideTheTableFailsClosed) {
  PexFile pex = syntheticFile();
  PexValue missing;
  missing.type = PexValueType::Identifier;
  missing.str = "NotInTheTable";
  pex.objects[0].states[0].functions[0].instructions[0].args[0] = missing;
  EXPECT_THROW(static_cast<void>(pex.toBytes()), std::runtime_error);
}

namespace {

PexFile smallFile(const std::string& functionName, const std::vector<PexTypedName>& params,
                  const std::vector<PexTypedName>& locals,
                  const std::vector<PexInstruction>& instructions) {
  PexFile pex;
  pex.majorVersion = 3;
  pex.minorVersion = 9;
  pex.gameId = 2;

  PexFunction function;
  function.name = functionName;
  function.returnType = "None";
  function.params = params;
  function.locals = locals;
  function.instructions = instructions;

  PexState state;
  state.name = "";
  state.functions.push_back(function);

  PexObject object;
  object.name = "Obj";
  object.parentClassName = "ScriptObject";
  object.sizeIncludesItself = true;
  object.states.push_back(state);
  pex.objects.push_back(object);
  return pex;
}

PexInstruction assignOf(PexValue destination, PexValue source) {
  PexInstruction assign;
  assign.opCode = 13;
  assign.args = {std::move(destination), std::move(source)};
  return assign;
}

std::size_t foldedCount(const std::vector<std::string>& table, std::string wanted) {
  const auto fold = [](std::string text) {
    for (auto& c : text) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return text;
  };
  wanted = fold(wanted);
  return static_cast<std::size_t>(std::count_if(table.begin(), table.end(), [&](const std::string& entry) {
    return fold(entry) == wanted;
  }));
}

bool hasEntry(const std::vector<std::string>& table, const std::string& exact) {
  return std::find(table.begin(), table.end(), exact) != table.end();
}

}

TEST(PexStringTableCase, CaseInsensitiveDuplicatesCollapseToTheFirstSpelling) {
  PexFile pex = smallFile("Alpha", {typed("alpha", "Int")}, {typed("ALPHA", "Int")},
                          {assignOf(identifier("aLPHA"), integer(1))});
  pex.rebuildStringTable();

  EXPECT_EQ(foldedCount(pex.stringTable, "alpha"), 1u);
  EXPECT_TRUE(hasEntry(pex.stringTable, "Alpha"));

  const auto bytes = pex.toBytes();
  const PexFile decoded = PexFile::fromBytes(bytes);
  const PexFunction& function = decoded.objects[0].states[0].functions[0];
  EXPECT_EQ(function.name, "Alpha");
  EXPECT_EQ(function.params[0].name, "Alpha");
  EXPECT_EQ(function.locals[0].name, "Alpha");
  EXPECT_EQ(function.instructions[0].args[0].str, "Alpha");
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(PexStringTableCase, ParameterNamedLikeItsFunctionYieldsOneEntry) {
  PexFile pex = smallFile("G", {typed("g", "Int")}, {}, {});
  pex.rebuildStringTable();

  EXPECT_EQ(pex.stringTable, (std::vector<std::string>{"Obj", "ScriptObject", "", "G", "None", "Int"}));

  const auto bytes = pex.toBytes();
  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.objects[0].states[0].functions[0].params[0].name, "G");
}

TEST(PexStringTableCase, OrderIsFirstReferenceInTheFileWalk) {
  PexFile pex = smallFile("Run", {typed("count", "Int")}, {typed("::nonevar", "None")},
                          {assignOf(identifier("::nonevar"), identifier("self"))});
  pex.userFlags.push_back(PexUserFlag{"Hidden", 0});
  pex.rebuildStringTable();

  EXPECT_EQ(pex.stringTable,
            (std::vector<std::string>{"Hidden", "Obj", "ScriptObject", "", "Run", "None", "count", "Int",
                                      "::nonevar", "self"}));
}

TEST(PexStringTableCase, KeywordSpellingsAreKeptWhenTheyAreReferencedFirst) {
  PexFile pex = smallFile("Run", {typed("x", "Int"), typed("y", "INT")}, {typed("z", "none")},
                          {assignOf(identifier("::nonevar"), identifier("self")),
                           assignOf(identifier("::NoneVar"), identifier("SELF"))});
  pex.rebuildStringTable();

  for (const char* kept : {"Int", "None", "::nonevar", "self"}) {
    EXPECT_TRUE(hasEntry(pex.stringTable, kept)) << kept;
  }
  for (const char* dropped : {"INT", "none", "::NoneVar", "SELF"}) {
    EXPECT_FALSE(hasEntry(pex.stringTable, dropped)) << dropped;
  }
  EXPECT_EQ(foldedCount(pex.stringTable, "int"), 1u);
  EXPECT_EQ(foldedCount(pex.stringTable, "self"), 1u);
}

TEST(PexStringTableCase, ATableWithoutCaseDuplicatesIsUnchangedByARebuild) {
  const PexFile original = syntheticFile();
  const auto bytes = encoded(original);
  PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.stringTable, original.stringTable);

  decoded.rebuildStringTable();
  EXPECT_EQ(decoded.stringTable, original.stringTable);
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(PexStringTableCase, ACaseDuplicateTableFromAFileIsWrittenBackUnchanged) {
  PexFile pex = smallFile("G", {typed("g", "Int")}, {}, {});
  pex.rebuildStringTable();
  pex.stringTable.push_back("g");
  const auto bytes = pex.toBytes();

  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.objects[0].states[0].functions[0].params[0].name, "g");
  EXPECT_EQ(decoded.stringTable, pex.stringTable);
  EXPECT_EQ(decoded.toBytes(), bytes);
}
namespace {

PexFile rawByteFile() {
  PexFile pex = syntheticFile();
  PexObject& object = pex.objects[0];
  object.userFlags = 0x0BADF00D;
  object.structs[0].members[0].userFlags = 0x5A5A1234;
  PexValue enabled;
  enabled.type = PexValueType::Bool;
  enabled.bool_ = true;
  object.variables[0].userFlags = 0x1C2D3E4F;
  object.variables[0].defaultValue = enabled;
  object.states[0].functions[0].userFlags = 0xAABBCCDD;
  return pex;
}

struct RawByteOffsets {
  std::size_t debugInfo;
  std::size_t objectConst;
  std::size_t memberConst;
  std::size_t boolValue;
  std::size_t variableConst;
  std::size_t functionFlags;
};

RawByteOffsets rawByteOffsets(const std::vector<std::uint8_t>& bytes) {
  const auto variable = findSequence(bytes, {0x4F, 0x3E, 0x2D, 0x1C});
  return RawByteOffsets{
      findSequence(bytes, {0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11}) - 1,
      findSequence(bytes, {0x0D, 0xF0, 0xAD, 0x0B}) - 1,
      findSequence(bytes, {0x34, 0x12, 0x5A, 0x5A}) + 9,
      variable + 5,
      variable + 6,
      findSequence(bytes, {0xDD, 0xCC, 0xBB, 0xAA}) + 4,
  };
}

std::vector<std::uint8_t> nonCanonicalBytes() {
  auto bytes = encoded(rawByteFile());
  const auto at = rawByteOffsets(bytes);
  bytes[at.debugInfo] = 0x02;
  bytes[at.objectConst] = 0x03;
  bytes[at.memberConst] = 0x80;
  bytes[at.boolValue] = 0xFF;
  bytes[at.variableConst] = 0x02;
  bytes[at.functionFlags] = 0xFC;
  return bytes;
}

}

TEST(Pex, NonCanonicalFlagAndBoolBytesRoundTrip) {
  const auto bytes = nonCanonicalBytes();
  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.objects.size(), 1u);
  const PexObject& object = decoded.objects[0];
  EXPECT_TRUE(decoded.hasDebugInfo);
  EXPECT_TRUE(object.isConst);
  EXPECT_TRUE(object.structs[0].members[0].isConst);
  EXPECT_TRUE(object.variables[0].isConst);
  EXPECT_TRUE(object.variables[0].defaultValue->bool_);
  EXPECT_FALSE(object.states[0].functions[0].isGlobal);
  EXPECT_FALSE(object.states[0].functions[0].isNative);
  EXPECT_EQ(decoded.toBytes(), bytes);
}

TEST(Pex, EditedFlagsAndBoolsAreWrittenFromTheModel) {
  const auto bytes = nonCanonicalBytes();
  const auto at = rawByteOffsets(bytes);
  PexFile decoded = PexFile::fromBytes(bytes);
  PexObject& object = decoded.objects[0];
  object.isConst = false;
  object.structs[0].members[0].isConst = false;
  object.variables[0].isConst = false;
  object.variables[0].defaultValue->bool_ = false;
  object.states[0].functions[0].isNative = true;

  const auto rewritten = decoded.toBytes();
  ASSERT_EQ(rewritten.size(), bytes.size());
  EXPECT_EQ(rewritten[at.objectConst], 0x00);
  EXPECT_EQ(rewritten[at.memberConst], 0x00);
  EXPECT_EQ(rewritten[at.variableConst], 0x00);
  EXPECT_EQ(rewritten[at.boolValue], 0x00);
  EXPECT_EQ(rewritten[at.functionFlags], 0xFE);
  EXPECT_EQ(rewritten[at.debugInfo], 0x02);
}

TEST(Pex, DuplicateStringReferencesKeepTheirIndex) {
  PexFile pex = rawByteFile();
  pex.stringTable.push_back("Int");
  auto bytes = encoded(pex);
  const auto userFlags = findSequence(bytes, {0x34, 0x12, 0x5A, 0x5A});
  ASSERT_NE(userFlags, std::string::npos);
  const auto duplicate = pex.stringTable.size() - 1;
  bytes[userFlags - 2] = static_cast<std::uint8_t>(duplicate & 0xFF);
  bytes[userFlags - 1] = static_cast<std::uint8_t>(duplicate >> 8);

  const PexFile decoded = PexFile::fromBytes(bytes);
  EXPECT_EQ(decoded.objects[0].structs[0].members[0].type, "Int");
  EXPECT_EQ(decoded.toBytes(), bytes);

  PexFile edited = decoded;
  auto& members = edited.objects[0].structs[0].members;
  members[0].type = "Float";
  const auto added = members[0];
  members.insert(members.begin(), added);
  const PexFile reread = PexFile::fromBytes(edited.toBytes());
  ASSERT_EQ(reread.objects[0].structs[0].members.size(), 2u);
  EXPECT_EQ(reread.objects[0].structs[0].members[1].type, "Float");
  EXPECT_EQ(reread.objects[0].structs[0].members[1].docString, "member doc");
  EXPECT_EQ(reread.objects[0].variables[0].type, "Int");
  EXPECT_EQ(reread.objects[0].states[0].functions[0].params[0].type, "Int");

  edited.rebuildStringTable();
  const PexFile rebuilt = PexFile::fromBytes(edited.toBytes());
  EXPECT_EQ(rebuilt.objects[0].variables[0].type, "Int");
  EXPECT_EQ(rebuilt.objects[0].structs[0].members[1].type, "Float");
}

TEST(Pex, DebugLinesAttachByFoldedNameToStatesAndPropertyHandlers) {
  PexFile pex = syntheticFile();
  PexObject& object = pex.objects[0];
  PexInstruction ret;
  ret.opCode = 26;
  ret.args = {none()};
  PexFunction handler;
  handler.instructions = {ret};
  object.properties[0].flags = 0x03;
  object.properties[0].readHandler = handler;
  handler.instructions = {ret, ret};
  object.properties[0].writeHandler = handler;
  PexState busy;
  busy.name = "Busy";
  busy.functions = {object.states[0].functions[0]};
  busy.functions[0].instructions = {ret};
  object.states.push_back(busy);
  pex.rebuildStringTable();
  for (const char* spelled : {"SYNTHETICOBJECT", "BUSY", "run", "count"}) {
    pex.stringTable.push_back(spelled);
  }
  pex.debugFunctions.push_back({"SYNTHETICOBJECT", "BUSY", "run", 0, {60}});
  pex.debugFunctions.push_back({"SYNTHETICOBJECT", "", "count", 1, {40}});
  pex.debugFunctions.push_back({"SYNTHETICOBJECT", "", "count", 2, {50, 51}});

  const auto bytes = encoded(pex);
  PexFile decoded = PexFile::fromBytes(bytes);
  const PexObject& read = decoded.objects[0];
  EXPECT_EQ(read.states[0].functions[0].instructions[2].line, 3);
  EXPECT_EQ(read.states[1].functions[0].instructions[0].line, 60);
  EXPECT_EQ(read.properties[0].readHandler->instructions[0].line, 40);
  EXPECT_EQ(read.properties[0].writeHandler->instructions[1].line, 51);
  EXPECT_EQ(decoded.toBytes(), bytes);

  decoded.debugFunctions[2].lineNumbers.push_back(1);
  EXPECT_THROW(static_cast<void>(decoded.toBytes()), std::runtime_error);
}

} // namespace test_pex

namespace test_pex_hardening {
using fo4::pex::PexFile;

namespace {

class Bytes {
public:
  void u8(std::uint8_t value) { data_.push_back(value); }

  void u16(std::uint16_t value) {
    u8(static_cast<std::uint8_t>(value & 0xFFu));
    u8(static_cast<std::uint8_t>(value >> 8));
  }

  void u32(std::uint32_t value) {
    u16(static_cast<std::uint16_t>(value & 0xFFFFu));
    u16(static_cast<std::uint16_t>(value >> 16));
  }

  void i64(std::int64_t value) {
    const auto bits = static_cast<std::uint64_t>(value);
    u32(static_cast<std::uint32_t>(bits & 0xFFFFFFFFu));
    u32(static_cast<std::uint32_t>(bits >> 32));
  }

  void text(const std::string& value) {
    u16(static_cast<std::uint16_t>(value.size()));
    for (const char ch : value) u8(static_cast<std::uint8_t>(ch));
  }

  std::size_t size() const { return data_.size(); }

  std::vector<std::uint8_t> take() && { return std::move(data_); }

private:
  std::vector<std::uint8_t> data_;
};

void patchU8(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint8_t value) {
  bytes[at] = value;
}

void patchU16(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint16_t value) {
  bytes[at] = static_cast<std::uint8_t>(value & 0xFFu);
  bytes[at + 1] = static_cast<std::uint8_t>(value >> 8);
}

void patchU32(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) {
  patchU16(bytes, at, static_cast<std::uint16_t>(value & 0xFFFFu));
  patchU16(bytes, at + 2, static_cast<std::uint16_t>(value >> 16));
}

std::uint32_t readU32(const std::vector<std::uint8_t>& bytes, std::size_t at) {
  return static_cast<std::uint32_t>(bytes[at]) |
         static_cast<std::uint32_t>(bytes[at + 1]) << 8 |
         static_cast<std::uint32_t>(bytes[at + 2]) << 16 |
         static_cast<std::uint32_t>(bytes[at + 3]) << 24;
}

struct Fixture {
  std::vector<std::uint8_t> bytes;
  std::size_t majorVersion = 0;
  std::size_t objectNameIndex = 0;
  std::size_t declaredSize = 0;
  std::size_t countTag = 0;
};

Fixture minimalFixture() {
  Fixture fixture;
  Bytes b;

  b.u32(0xFA57C0DEu);
  fixture.majorVersion = b.size();
  b.u8(3);
  b.u8(9);
  b.u16(2);
  b.i64(0);

  b.text("");
  b.text("");
  b.text("");

  b.u16(2);
  b.text("S");
  b.text("Int");

  b.u8(0);
  b.u16(0);
  b.u16(1);

  fixture.objectNameIndex = b.size();
  b.u16(0);
  fixture.declaredSize = b.size();
  b.u32(0);

  const auto bodyStart = b.size();
  b.u16(0);
  b.u16(0);
  b.u8(0);
  b.u32(0);
  b.u16(0);
  b.u16(0);
  b.u16(1);
  b.u16(0);
  b.u16(1);
  b.u32(0);
  b.u8(3);
  b.u32(42);
  b.u8(0);
  b.u16(0);
  b.u16(1);
  b.u16(0);
  b.u16(1);
  b.u16(0);
  b.u16(0);
  b.u16(0);
  b.u32(0);
  b.u8(0);
  b.u16(0);
  b.u16(0);
  b.u16(1);
  b.u8(23);
  for (int argument = 0; argument < 3; ++argument) {
    b.u8(1);
    b.u16(0);
  }
  fixture.countTag = b.size();
  b.u8(3);
  b.u32(1);
  b.u8(1);
  b.u16(1);

  const auto body = b.size() - bodyStart;
  fixture.bytes = std::move(b).take();
  patchU32(fixture.bytes, fixture.declaredSize,
           static_cast<std::uint32_t>(body + sizeof(std::uint32_t)));
  return fixture;
}

void expectParseError(const std::vector<std::uint8_t>& bytes, const std::string& expected) {
  try {
    static_cast<void>(PexFile::fromBytes(bytes));
    FAIL() << "expected a parse error";
  } catch (const std::runtime_error& e) {
    EXPECT_NE(std::string(e.what()).find(expected), std::string::npos) << e.what();
  } catch (...) {
    FAIL() << "expected std::runtime_error";
  }
}

void expectAnyParseError(const std::vector<std::uint8_t>& bytes) {
  try {
    static_cast<void>(PexFile::fromBytes(bytes));
    FAIL() << bytes.size() << "-byte prefix parsed";
  } catch (const std::runtime_error&) {
  } catch (...) {
    FAIL() << bytes.size() << "-byte prefix threw a non-runtime_error exception";
  }
}

}

TEST(PexHardening, TheHandBuiltFixtureIsValid) {
  const Fixture fixture = minimalFixture();
  const PexFile decoded = PexFile::fromBytes(fixture.bytes);
  ASSERT_EQ(decoded.objects.size(), 1u);
  EXPECT_EQ(decoded.objects[0].name, "S");
  EXPECT_EQ(decoded.objects[0].variables.size(), 1u);
  EXPECT_EQ(decoded.toBytes(), fixture.bytes);
}

TEST(PexHardening, EveryProperPrefixOfTheMinimalFileFailsClosed) {
  const Fixture fixture = minimalFixture();
  for (std::size_t length = 0; length < fixture.bytes.size(); ++length) {
    expectAnyParseError(
        std::vector<std::uint8_t>(fixture.bytes.begin(), fixture.bytes.begin() + length));
  }
}

TEST(PexHardening, UnsupportedMajorVersionFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU8(fixture.bytes, fixture.majorVersion, 4);
  expectParseError(fixture.bytes, "Unsupported .pex format major version");
}

TEST(PexHardening, StringIndexOutOfRangeFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU16(fixture.bytes, fixture.objectNameIndex, 0xFFFF);
  expectParseError(fixture.bytes, "String table index");
}

TEST(PexHardening, ObjectSizeLargerThanTheBodyFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU32(fixture.bytes, fixture.declaredSize,
           readU32(fixture.bytes, fixture.declaredSize) + 4u);
  expectParseError(fixture.bytes, "but its body is");
}

TEST(PexHardening, ObjectSizeSmallerThanTheBodyFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU32(fixture.bytes, fixture.declaredSize,
           readU32(fixture.bytes, fixture.declaredSize) - 8u);
  expectParseError(fixture.bytes, "but its body is");
}

TEST(PexHardening, VariableArgumentCountBeyondTheFileFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU32(fixture.bytes, fixture.countTag + 1, 0x00FFFFFFu);
  expectParseError(fixture.bytes, "bytes left in the file");
}

TEST(PexHardening, NonIntegerVariableArgumentCountFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU8(fixture.bytes, fixture.countTag, 5);
  expectParseError(fixture.bytes, "must be a non-negative integer");
}

TEST(PexHardening, NegativeVariableArgumentCountFailsClosed) {
  Fixture fixture = minimalFixture();
  patchU32(fixture.bytes, fixture.countTag + 1, 0xFFFFFFFFu);
  expectParseError(fixture.bytes, "must be a non-negative integer");
}

// Constraint: a corrupted count, index or size in a PEX must end in std::runtime_error, also when the writer re-encodes a file that still parses.
TEST(PexHardening, CorruptedFilesStayInsideTheRuntimeErrorContract) {
  const auto stats = fo4::test::expect_closed_under_corruption<std::runtime_error>(
      minimalFixture().bytes, 9, [](const std::vector<std::uint8_t>& bytes) {
        static_cast<void>(PexFile::fromBytes(bytes).toBytes());
      });
  EXPECT_GT(stats.rejected, 0u);
}
} // namespace test_pex_hardening

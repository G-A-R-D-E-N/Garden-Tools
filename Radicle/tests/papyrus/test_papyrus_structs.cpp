#include "fo4/papyrus/value.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::papyrus::Host;
using fo4::papyrus::Interpreter;
using fo4::papyrus::ObjectRef;
using fo4::papyrus::Result;
using fo4::papyrus::Status;
using fo4::papyrus::Struct;
using fo4::papyrus::Value;
using fo4::papyrus::ValueType;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexStruct;
using fo4::pex::PexStructMember;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;
using fo4::pex::PexVariable;

using Native = std::function<bool(const std::vector<Value>&, Value&, Status&)>;

std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

PexValue id(std::string name) {
  PexValue value;
  value.type = PexValueType::Identifier;
  value.str = std::move(name);
  return value;
}

PexValue literal(std::string text) {
  PexValue value;
  value.type = PexValueType::String;
  value.str = std::move(text);
  return value;
}

PexValue number(std::int32_t amount) {
  PexValue value;
  value.type = PexValueType::Integer;
  value.int_ = amount;
  return value;
}

PexInstruction ins(std::string mnemonic, std::vector<PexValue> args) {
  PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  return instruction;
}

PexTypedName typed(std::string name, std::string type) {
  return PexTypedName{std::move(name), std::move(type)};
}

PexFunction method(std::string name, std::string returnType, std::vector<PexTypedName> params,
                   std::vector<PexTypedName> locals, std::vector<PexInstruction> body) {
  PexFunction function;
  function.name = std::move(name);
  function.returnType = std::move(returnType);
  function.params = std::move(params);
  function.locals = std::move(locals);
  function.instructions = std::move(body);
  return function;
}

PexState state(std::string name, std::vector<PexFunction> functions) {
  PexState entry;
  entry.name = std::move(name);
  entry.functions = std::move(functions);
  return entry;
}

PexStructMember member(std::string name, std::string type) {
  PexStructMember entry;
  entry.name = std::move(name);
  entry.type = std::move(type);
  return entry;
}

PexStruct structure(std::string name, std::vector<PexStructMember> members) {
  PexStruct entry;
  entry.name = std::move(name);
  entry.members = std::move(members);
  return entry;
}

std::string key(const std::string& type, const std::string& name) {
  return fo4::papyrus::lowerAscii(type) + "." + fo4::papyrus::lowerAscii(name);
}

class TestHost : public Host {
 public:
  const fo4::pex::PexObject* findObject(const std::string& name) const override {
    const auto found = scripts.find(fo4::papyrus::lowerAscii(name));
    return found == scripts.end() ? nullptr : &found->second;
  }

  bool getProperty(const ObjectRef& object, const std::string& name, Value& out,
                   Status& status) override {
    return lookup(properties, object, name, out, status);
  }

  bool setProperty(const ObjectRef& object, const std::string& name, const Value& value,
                   Status& status) override {
    return store(properties, object, name, value, status);
  }

  bool getVariable(const ObjectRef& object, const std::string& name, Value& out,
                   Status& status) override {
    return lookup(variables, object, name, out, status);
  }

  bool setVariable(const ObjectRef& object, const std::string& name, const Value& value,
                   Status& status) override {
    return store(variables, object, name, value, status);
  }

  bool callNative(const std::string& script, const std::string& function,
                  const std::vector<Value>& args, Value& out, Status& status) override {
    const auto found = natives.find(key(script, function));
    if (found == natives.end()) {
      status = Status::FunctionNotFound;
      return false;
    }
    return found->second(args, out, status);
  }

  bool gate(std::string_view gateKey) override {
    if (gateKey == "vm.states.gotostate" && !allowGotoState) return false;
    return true;
  }

  void addScript(PexObject object) { scripts[fo4::papyrus::lowerAscii(object.name)] = std::move(object); }

  void addNative(const std::string& script, const std::string& function, Native native) {
    natives[key(script, function)] = std::move(native);
  }

  std::map<std::string, PexObject> scripts;
  std::map<std::string, Native> natives;
  std::map<std::string, Value> properties;
  std::map<std::string, Value> variables;
  bool allowGotoState{true};

 private:
  static bool lookup(const std::map<std::string, Value>& table, const ObjectRef& object,
                     const std::string& name, Value& out, Status& status) {
    const auto found = table.find(key(object.type, name));
    if (found == table.end()) {
      status = Status::UnknownIdentifier;
      return false;
    }
    out = found->second;
    return true;
  }

  static bool store(std::map<std::string, Value>& table, const ObjectRef& object,
                    const std::string& name, const Value& value, Status& status) {
    (void)status;
    table[key(object.type, name)] = value;
    return true;
  }
};

PexObject script(std::string name, std::vector<PexStruct> structs, std::vector<PexVariable> variables,
                 std::vector<PexState> states) {
  PexObject object;
  object.name = std::move(name);
  object.structs = std::move(structs);
  object.variables = std::move(variables);
  object.states = std::move(states);
  return object;
}

Result run(TestHost& host, const std::string& name, const std::string& function,
           std::vector<Value> args = {}) {
  Interpreter interpreter(host);
  return interpreter.runFunction(name, function, args);
}

PexObject pointScript() {
  return script("PointScript",
                {structure("Point", {member("X", "Int"), member("Y", "Int"), member("Label", "String")})},
                {},
                {state("", {method("Make", "Point", {}, {typed("result", "Point")},
                                    {ins("struct_create", {id("result")}),
                                     ins("struct_set", {id("result"), literal("X"), number(3)}),
                                     ins("struct_set", {id("result"), literal("Y"), number(4)}),
                                     ins("struct_set", {id("result"), literal("Label"), literal("here")}),
                                     ins("return", {id("result")})}),
                           method("ReadX", "Int", {typed("p", "Point")}, {},
                                  {ins("struct_get", {id("out"), id("p"), literal("X")}),
                                   ins("return", {id("out")})}),
                           method("WriteAndRead", "Int", {}, {typed("p", "Point")},
                                  {ins("struct_create", {id("p")}),
                                   ins("struct_set", {id("p"), literal("X"), number(9)}),
                                   ins("struct_get", {id("out"), id("p"), literal("x")}),
                                   ins("return", {id("out")})})})});
}

TEST(PapyrusStructs, CreateFillsEveryMemberDefaultAndSetWritesIt) {
  TestHost host;
  host.addScript(pointScript());
  const Result made = run(host, "PointScript", "Make");
  ASSERT_EQ(made.status, Status::Ok);
  ASSERT_EQ(made.value.type, ValueType::Struct);
  const Struct& point = *made.value.structure;
  ASSERT_EQ(point.members.size(), 3u);
  EXPECT_EQ(point.members.at("x").type, ValueType::Integer);
  EXPECT_EQ(point.members.at("x").integer, 3);
  EXPECT_EQ(point.members.at("y").integer, 4);
  EXPECT_EQ(point.members.at("label").str, "here");
}

TEST(PapyrusStructs, StructGetReadsACaseInsensitiveMemberName) {
  TestHost host;
  host.addScript(pointScript());
  Value argument;
  argument.type = ValueType::Struct;
  argument.structure = std::make_shared<Struct>();
  argument.structure->typeName = "Point";
  argument.structure->members["x"] = fo4::papyrus::integerValue(11);
  argument.structure->members["y"] = fo4::papyrus::integerValue(12);
  argument.structure->members["label"] = fo4::papyrus::stringValue("p");
  const Result result = run(host, "PointScript", "ReadX", {argument});
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 11);
}

TEST(PapyrusStructs, StructSetEnforcesTheDeclaredMemberType) {
  TestHost host;
  host.addScript(pointScript());
  const Result result = run(host, "PointScript", "WriteAndRead");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 9);

  PexObject bad = pointScript();
  bad.states[0].functions[2].instructions[1] = ins("struct_set", {id("p"), literal("X"), id("p")});
  host.addScript(std::move(bad));
  EXPECT_EQ(run(host, "PointScript", "WriteAndRead").status, Status::TypeMismatch);
}

TEST(PapyrusStructs, StructGetRejectsAnUnknownMember) {
  TestHost host;
  PexObject object = pointScript();
  object.states[0].functions[2].instructions[1] = ins("struct_get", {id("out"), id("p"), literal("Z")});
  host.addScript(std::move(object));
  EXPECT_EQ(run(host, "PointScript", "WriteAndRead").status, Status::UnknownIdentifier);
}

TEST(PapyrusStructs, StructCreateRejectsATypeThatIsNotAStruct) {
  TestHost host;
  host.addScript(script("Plain", {}, {},
                        {state("", {method("Run", "None", {}, {typed("p", "Plain")},
                                          {ins("struct_create", {id("p")}), ins("return", {id("::NoneVar")})})})}));
  EXPECT_EQ(run(host, "Plain", "Run").status, Status::UnknownIdentifier);
}

TEST(PapyrusStructs, StructsAreReferenceValuesSharedThroughAssignment) {
  TestHost host;
  host.addScript(script("Share", {structure("Point", {member("X", "Int")})}, {},
                         {state("", {method("Run", "Int", {}, {typed("a", "Point"), typed("b", "Point")},
                                           {ins("struct_create", {id("a")}),
                                            ins("assign", {id("b"), id("a")}),
                                            ins("struct_set", {id("a"), literal("X"), number(21)}),
                                            ins("struct_get", {id("out"), id("b"), literal("X")}),
                                            ins("return", {id("out")})})})}));
  const Result result = run(host, "Share", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 21);
}

TEST(PapyrusStructs, NestedStructMembersAreAssignedAndReadable) {
  TestHost host;
  host.addScript(script("Nested",
                        {structure("Inner", {member("Value", "Int")}),
                         structure("Outer", {member("Child", "Inner"), member("Name", "String")})},
                        {},
                        {state("", {method("Run", "Int", {}, {typed("outer", "Outer"), typed("child", "Inner")},
                                          {ins("struct_create", {id("outer")}),
                                           ins("struct_create", {id("child")}),
                                           ins("struct_set", {id("child"), literal("Value"), number(5)}),
                                           ins("struct_set",
                                               {id("outer"), literal("Child"), id("child")}),
                                           ins("struct_get", {id("out"), id("outer"), literal("Child")}),
                                           ins("struct_get", {id("out"), id("out"), literal("Value")}),
                                           ins("return", {id("out")})})})}));
  const Result result = run(host, "Nested", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 5);
}

TEST(PapyrusStructs, StructArrayFindStructReturnsForwardAndReverseIndexes) {
  TestHost host;
  host.addScript(
      script("ArrayStructs", {structure("Entry", {member("Id", "Int")})}, {},
             {state("", {method("Forward", "Int", {}, {typed("items", "Entry[]"), typed("entry", "Entry")},
                               {ins("array_create", {id("items"), number(3)}),
                                ins("struct_create", {id("entry")}),
                                ins("struct_set", {id("entry"), literal("Id"), number(2)}),
                                ins("array_setelement", {id("items"), number(0), id("entry")}),
                                ins("struct_create", {id("entry")}),
                                ins("struct_set", {id("entry"), literal("Id"), number(7)}),
                                ins("array_setelement", {id("items"), number(1), id("entry")}),
                                ins("struct_create", {id("entry")}),
                                ins("struct_set", {id("entry"), literal("Id"), number(9)}),
                                ins("array_setelement", {id("items"), number(2), id("entry")}),
                                ins("array_findstruct",
                                    {id("items"), id("out"), literal("Id"), number(9), number(0)}),
                                ins("return", {id("out")})}),
                          method("Reverse", "Int", {}, {typed("items", "Entry[]"), typed("entry", "Entry")},
                                 {ins("array_create", {id("items"), number(3)}),
                                  ins("struct_create", {id("entry")}),
                                  ins("struct_set", {id("entry"), literal("Id"), number(2)}),
                                  ins("array_setelement", {id("items"), number(0), id("entry")}),
                                  ins("struct_create", {id("entry")}),
                                  ins("struct_set", {id("entry"), literal("Id"), number(7)}),
                                  ins("array_setelement", {id("items"), number(1), id("entry")}),
                                  ins("struct_create", {id("entry")}),
                                  ins("struct_set", {id("entry"), literal("Id"), number(7)}),
                                  ins("array_setelement", {id("items"), number(2), id("entry")}),
                                  ins("array_rfindstruct",
                                      {id("items"), id("out"), literal("Id"), number(7), number(-1)}),
                                  ins("return", {id("out")})}),
                          method("Missing", "Int", {}, {typed("items", "Entry[]")},
                                 {ins("array_create", {id("items"), number(1)}),
                                  ins("array_findstruct",
                                      {id("items"), id("out"), literal("Id"), number(1), number(0)}),
                                  ins("return", {id("out")})})})}));
  EXPECT_EQ(run(host, "ArrayStructs", "Forward").value.integer, 2);
  EXPECT_EQ(run(host, "ArrayStructs", "Reverse").value.integer, 2);
  EXPECT_EQ(run(host, "ArrayStructs", "Missing").value.integer, -1);
}

TEST(PapyrusStructs, StructReturnValueCoercesAgainstTheDeclaredReturnType) {
  TestHost host;
  host.addScript(pointScript());
  const Result made = run(host, "PointScript", "Make");
  ASSERT_EQ(made.status, Status::Ok);
  const Result read = run(host, "PointScript", "ReadX", {made.value});
  ASSERT_EQ(read.status, Status::Ok);
  EXPECT_EQ(read.value.integer, 3);
}

TEST(PapyrusStructs, GotoStateChangesTheReceiverStateForTheNextCall) {
  TestHost host;
  host.addScript(script(
      "StateScript", {}, {},
      {state("", {method("Go", "Int", {}, {},
                         {ins("callmethod", {literal("GotoState"), id("self"), id("::nonevar"),
                                             literal("Alert")}),
                          ins("callmethod", {literal("OnAlert"), id("self"), id("result")}),
                          ins("return", {id("result")})})}),
       state("Alert", {method("OnAlert", "Int", {}, {}, {ins("return", {number(42)})})})}));
  const Result result = run(host, "StateScript", "Go");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 42);
}

TEST(PapyrusStructs, GotoStateHonoursTheHostGate) {
  TestHost host;
  host.allowGotoState = false;
  host.addScript(script("Gated", {}, {},
                        {state("", {method("Go", "None", {}, {},
                                          {ins("callmethod", {literal("GotoState"), id("self"),
                                                              id("::nonevar"), literal("Alert")}),
                                           ins("return", {id("::NoneVar")})})}),
                         state("Alert", {})}));
  EXPECT_EQ(run(host, "Gated", "Go").status, Status::GateRefused);
}

PexObject equalityScript(std::int32_t rightX) {
  return script("Equal", {structure("Point", {member("X", "Int"), member("Label", "String")})}, {},
                {state("", {method("Run", "Bool", {}, {typed("a", "Point"), typed("b", "Point")},
                                   {ins("struct_create", {id("a")}),
                                    ins("struct_create", {id("b")}),
                                    ins("struct_set", {id("a"), literal("X"), number(3)}),
                                    ins("struct_set", {id("b"), literal("X"), number(rightX)}),
                                    ins("cmp_eq", {id("out"), id("a"), id("b")}),
                                    ins("return", {id("out")})})})});
}

TEST(PapyrusStructs, StructEqualityComparesMembersNotIdentity) {
  TestHost host;
  host.addScript(equalityScript(3));
  const Result same = run(host, "Equal", "Run");
  ASSERT_EQ(same.status, Status::Ok);
  EXPECT_TRUE(same.value.boolean);
  host.addScript(equalityScript(4));
  const Result differ = run(host, "Equal", "Run");
  ASSERT_EQ(differ.status, Status::Ok);
  EXPECT_FALSE(differ.value.boolean);
}

TEST(PapyrusStructs, StructEqualityOfACyclicStructStopsAtTheDepthCap) {
  TestHost host;
  host.addScript(script(
      "Cycle", {structure("Node", {member("X", "Node"), member("Y", "Node")})}, {},
      {state("", {method("Run", "Bool", {}, {typed("a", "Node"), typed("b", "Node")},
                         {ins("struct_create", {id("a")}),
                          ins("struct_create", {id("b")}),
                          ins("struct_set", {id("a"), literal("X"), id("a")}),
                          ins("struct_set", {id("a"), literal("Y"), id("a")}),
                          ins("struct_set", {id("b"), literal("X"), id("b")}),
                          ins("struct_set", {id("b"), literal("Y"), id("b")}),
                          ins("cmp_eq", {id("out"), id("a"), id("b")}),
                          ins("struct_set", {id("a"), literal("X"), id("::NoneVar")}),
                          ins("struct_set", {id("a"), literal("Y"), id("::NoneVar")}),
                          ins("struct_set", {id("b"), literal("X"), id("::NoneVar")}),
                          ins("struct_set", {id("b"), literal("Y"), id("::NoneVar")}),
                          ins("return", {id("out")})})})}));
  const Result result = run(host, "Cycle", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_FALSE(result.value.boolean);
}

PexObject chainScript() {
  std::vector<PexTypedName> locals;
  std::vector<PexInstruction> body;
  for (int i = 0; i < 16; ++i) {
    for (char side : {'a', 'b'}) {
      const std::string name = std::string(1, side) + std::to_string(i);
      locals.push_back(typed(name, "Node"));
      body.push_back(ins("struct_create", {id(name)}));
    }
  }
  for (int i = 0; i < 15; ++i) {
    for (char side : {'a', 'b'}) {
      const std::string self = std::string(1, side) + std::to_string(i);
      const std::string next = std::string(1, side) + std::to_string(i + 1);
      body.push_back(ins("struct_set", {id(self), literal("X"), id(next)}));
      body.push_back(ins("struct_set", {id(self), literal("Y"), id(next)}));
    }
  }
  body.push_back(ins("cmp_eq", {id("out"), id("a0"), id("b0")}));
  body.push_back(ins("return", {id("out")}));
  return script("Chain", {structure("Node", {member("X", "Node"), member("Y", "Node")})}, {},
                {state("", {method("Run", "Bool", {}, locals, body)})});
}

TEST(PapyrusStructs, StructEqualityOfSharedChainsStopsAtTheVisitBudget) {
  TestHost host;
  host.addScript(chainScript());
  const Result result = run(host, "Chain", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_FALSE(result.value.boolean);
}

TEST(PapyrusStructs, StructTypedMemberStartsAsNoneUntilAssigned) {
  TestHost host;
  host.addScript(script("Nested", {structure("Inner", {member("Value", "Int")}),
                                   structure("Outer", {member("Child", "Inner")})},
                        {},
                        {state("", {method("Run", "Var", {}, {typed("outer", "Outer")},
                                          {ins("struct_create", {id("outer")}),
                                           ins("struct_get", {id("out"), id("outer"),
                                                              literal("Child")}),
                                           ins("return", {id("out")})})})}));
  const Result result = run(host, "Nested", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.type, ValueType::None);
}

TEST(PapyrusStructs, SelfNestingStructCreatesOneStructWithANoneMember) {
  TestHost host;
  host.addScript(script("Wide", {structure("Wide", {member("Next", "Wide")})}, {},
                        {state("", {method("Run", "Var", {}, {typed("w", "Wide")},
                                          {ins("struct_create", {id("w")}),
                                           ins("struct_get", {id("out"), id("w"),
                                                              literal("Next")}),
                                           ins("return", {id("out")})})})}));
  const Result result = run(host, "Wide", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.type, ValueType::None);
}

TEST(PapyrusStructs, NoneMemberDefaultKeepsTheScalarZero) {
  PexValue none;
  none.type = PexValueType::None;
  PexStructMember count = member("Count", "Int");
  count.defaultValue = none;
  TestHost host;
  host.addScript(script("Defaults", {structure("Holder", {count})}, {},
                        {state("", {method("Run", "Int", {}, {typed("h", "Holder")},
                                          {ins("struct_create", {id("h")}),
                                           ins("struct_get", {id("out"), id("h"),
                                                              literal("Count")}),
                                           ins("return", {id("out")})})})}));
  const Result result = run(host, "Defaults", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.type, ValueType::Integer);
  EXPECT_EQ(result.value.integer, 0);
}

std::vector<PexInstruction> threeEntries() {
  return {ins("array_create", {id("items"), number(3)}),
          ins("struct_create", {id("entry")}),
          ins("struct_set", {id("entry"), literal("Id"), number(2)}),
          ins("array_setelement", {id("items"), number(0), id("entry")}),
          ins("struct_create", {id("entry")}),
          ins("struct_set", {id("entry"), literal("Id"), number(7)}),
          ins("array_setelement", {id("items"), number(1), id("entry")}),
          ins("struct_create", {id("entry")}),
          ins("struct_set", {id("entry"), literal("Id"), number(9)}),
          ins("array_setelement", {id("items"), number(2), id("entry")})};
}

Result probeSearch(std::vector<PexInstruction> setup, PexInstruction search) {
  setup.push_back(std::move(search));
  setup.push_back(ins("return", {id("out")}));
  TestHost host;
  host.addScript(script(
      "Search", {structure("Entry", {member("Id", "Int")})}, {},
      {state("", {method("Probe", "Int", {}, {typed("items", "Entry[]"), typed("entry", "Entry")},
                         std::move(setup))})}));
  return run(host, "Search", "Probe");
}

TEST(PapyrusStructs, StructSearchReturnsMinusOneForANullArray) {
  const Result result = probeSearch(
      {}, ins("array_findstruct", {id("items"), id("out"), literal("Id"), number(1), number(0)}));
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, -1);
}

TEST(PapyrusStructs, LengthOfANullArrayIsZero) {
  const Result result = probeSearch({}, ins("array_length", {id("out"), id("items")}));
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 0);
}

TEST(PapyrusStructs, FindInANullArrayReturnsMinusOne) {
  const Result result = probeSearch(
      {}, ins("array_findelement", {id("items"), id("out"), id("entry"), number(0)}));
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, -1);
}

TEST(PapyrusStructs, StructSearchTreatsOutOfRangeStartsAsMinusOne) {
  const PexInstruction forward =
      ins("array_findstruct", {id("items"), id("out"), literal("Id"), number(9), number(-1)});
  EXPECT_EQ(probeSearch(threeEntries(), forward).value.integer, -1);
  const PexInstruction reverseBelow =
      ins("array_rfindstruct", {id("items"), id("out"), literal("Id"), number(2), number(-2)});
  EXPECT_EQ(probeSearch(threeEntries(), reverseBelow).value.integer, -1);
  const PexInstruction reversePast =
      ins("array_rfindstruct", {id("items"), id("out"), literal("Id"), number(2), number(5)});
  EXPECT_EQ(probeSearch(threeEntries(), reversePast).value.integer, -1);
}

TEST(PapyrusStructs, StructSearchMatchesANoneElementOnlyForANoneValue) {
  const Result result = probeSearch(
      {ins("array_create", {id("items"), number(3)})},
      ins("array_findstruct", {id("items"), id("out"), literal("Id"), id("::NoneVar"), number(0)}));
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 0);
}

TEST(PapyrusStructs, StructSearchRejectsAnUnknownMemberAndAMemberTypeMismatch) {
  const PexInstruction unknown =
      ins("array_findstruct", {id("items"), id("out"), literal("Nope"), number(9), number(0)});
  EXPECT_EQ(probeSearch(threeEntries(), unknown).status, Status::UnknownIdentifier);
  const PexInstruction mismatch =
      ins("array_findstruct", {id("items"), id("out"), literal("Id"), literal("9"), number(0)});
  EXPECT_EQ(probeSearch(threeEntries(), mismatch).status, Status::TypeMismatch);
}

TEST(PapyrusStructs, StructSearchRejectsAnArrayThatIsNotOfStructs) {
  TestHost host;
  host.addScript(script("Ints", {structure("Entry", {member("Id", "Int")})}, {},
                        {state("", {method("Probe", "Int", {}, {typed("items", "Int[]")},
                                          {ins("array_create", {id("items"), number(3)}),
                                           ins("array_findstruct",
                                               {id("items"), id("out"), literal("Id"), number(0),
                                                number(0)}),
                                           ins("return", {id("out")})})})}));
  EXPECT_EQ(run(host, "Ints", "Probe").status, Status::TypeMismatch);
}

TEST(PapyrusStructs, QualifiedStructTypeNamesResolveThroughTheirOwnerScript) {
  const auto build = [](const std::string& type) {
    return script("Owner", {structure("Point", {member("X", "Int")})}, {},
                  {state("", {method("Run", "Int", {}, {typed("p", type)},
                                     {ins("struct_create", {id("p")}),
                                      ins("struct_set", {id("p"), id("X"), number(6)}),
                                      ins("struct_get", {id("out"), id("p"), id("X")}),
                                      ins("return", {id("out")})})})});
  };
  TestHost host;
  host.addScript(build("Owner#Point"));
  const Result result = run(host, "Owner", "Run");
  ASSERT_EQ(result.status, Status::Ok);
  EXPECT_EQ(result.value.integer, 6);

  host.addScript(build("Missing#Point"));
  EXPECT_EQ(run(host, "Owner", "Run").status, Status::UnknownIdentifier);
}

TEST(PapyrusStructs, StructGetAndSetAcceptIdentifierAndStringMemberOperands) {
  const auto build = [](const std::function<PexValue(std::string)>& memberOperand) {
    return script("OperandScript", {structure("Point", {member("X", "Int"), member("Label", "String")})}, {},
                  {state("", {method("Run", "Int", {}, {typed("p", "Point")},
                                     {ins("struct_create", {id("p")}),
                                      ins("struct_set", {id("p"), memberOperand("X"), number(5)}),
                                      ins("struct_set", {id("p"), memberOperand("Label"), literal("s")}),
                                      ins("struct_get", {id("out"), id("p"), memberOperand("X")}),
                                      ins("return", {id("out")})})})});
  };
  for (const auto& memberOperand : {std::function<PexValue(std::string)>(id),
                                    std::function<PexValue(std::string)>(literal)}) {
    TestHost host;
    host.addScript(build(memberOperand));
    const Result result = run(host, "OperandScript", "Run");
    ASSERT_EQ(result.status, Status::Ok);
    EXPECT_EQ(result.value.integer, 5);
  }

  const auto numeric = [](std::string) { return number(0); };
  TestHost host;
  host.addScript(build(numeric));
  EXPECT_EQ(run(host, "OperandScript", "Run").status, Status::TypeMismatch);
}

TEST(PapyrusStructs, ArrayGetAllMatchingStructsRoundTripsPexAndFiltersMatches) {
  auto makeItem = [](std::int32_t tag, std::string name) {
    auto entry = std::make_shared<fo4::papyrus::Struct>();
    entry->typeName = "Item";
    entry->members.emplace("tag", fo4::papyrus::integerValue(tag));
    entry->members.emplace("name", fo4::papyrus::stringValue(std::move(name)));
    return fo4::papyrus::structValue(std::move(entry));
  };

  TestHost host;
  PexFunction filterFn = method(
      "Filter", "Item[]",
      {typed("items", "Item[]"), typed("wanted", "Int"), typed("start", "Int")},
      {typed("matches", "Item[]")},
      {ins("array_getallmatchingstructs",
           {id("items"), id("matches"), literal("tag"), id("wanted"), id("start")}),
       ins("return", {id("matches")})});
  PexObject obj = script("FilterScript", {structure("Item", {member("Tag", "Int"), member("Name", "String")})},
                         {}, {state("", {filterFn})});

  // Verify opcode 47 serializes and deserializes cleanly through PexFile.
  PexFile pexFile;
  pexFile.majorVersion = 3;
  pexFile.minorVersion = 9;
  pexFile.gameId = 2;
  pexFile.objects.push_back(obj);
  pexFile.rebuildStringTable();
  const auto bytes = pexFile.toBytes();
  const PexFile decoded = PexFile::fromBytes(bytes);
  ASSERT_EQ(decoded.objects.size(), 1u);
  ASSERT_EQ(decoded.objects[0].states[0].functions[0].instructions[0].opCode, 47u);
  EXPECT_EQ(decoded.objects[0].states[0].functions[0].instructions[0].mnemonic, "array_getallmatchingstructs");

  host.addScript(decoded.objects[0]);
  auto source = std::make_shared<fo4::papyrus::Array>();
  source->elementTypeName = "Item";
  source->elementType = fo4::papyrus::ValueType::Struct;
  source->elements = {makeItem(1, "a"), makeItem(2, "b"), makeItem(1, "c"), makeItem(1, "d")};

  const Result all = run(host, "FilterScript", "Filter",
                         {fo4::papyrus::arrayValue(source), fo4::papyrus::integerValue(1),
                          fo4::papyrus::integerValue(0)});
  ASSERT_EQ(all.status, Status::Ok);
  ASSERT_EQ(all.value.type, fo4::papyrus::ValueType::Array);
  ASSERT_EQ(all.value.array->elements.size(), 3u);
  EXPECT_EQ(all.value.array->elements[0].structure->members.at("name").str, "a");
  EXPECT_EQ(all.value.array->elements[1].structure->members.at("name").str, "c");
  EXPECT_EQ(all.value.array->elements[2].structure->members.at("name").str, "d");

  const Result fromOne = run(host, "FilterScript", "Filter",
                             {fo4::papyrus::arrayValue(source), fo4::papyrus::integerValue(1),
                              fo4::papyrus::integerValue(1)});
  ASSERT_EQ(fromOne.status, Status::Ok);
  ASSERT_EQ(fromOne.value.array->elements.size(), 2u);
  EXPECT_EQ(fromOne.value.array->elements[0].structure->members.at("name").str, "c");

  const Result empty = run(host, "FilterScript", "Filter",
                           {fo4::papyrus::arrayValue(std::shared_ptr<fo4::papyrus::Array>{}),
                            fo4::papyrus::integerValue(1), fo4::papyrus::integerValue(0)});
  ASSERT_EQ(empty.status, Status::Ok);
  ASSERT_EQ(empty.value.type, fo4::papyrus::ValueType::Array);
  EXPECT_TRUE(empty.value.array->elements.empty());
}

}  // namespace

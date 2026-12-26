#include <fo4/abc/compile_as3.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>

#include "avm2_test_support.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

namespace {

namespace abc = fo4::abc;

constexpr std::uint32_t kTarget = 1;

abc::AbcFile callerOfTarget(std::uint8_t first, std::uint8_t second) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t init =
      script.method("init", {0xD0, 0x30, 0x40, 0x01, 0xD0, 0x24, first, 0x24, second, 0x41, 0x02, 0x48}, 1);
  script.method("target", {0x47}, 3);
  return script.finish(init);
}

fo4::avm2::ExecutionResult compileAndRun(const std::string& source, std::uint8_t first, std::uint8_t second) {
  abc::AbcFile file = callerOfTarget(first, second);
  abc::As3CompileError error;
  if (!abc::compile_as3_method(file, kTarget, source, error)) {
    fo4::avm2::ExecutionResult refused;
    refused.message = std::to_string(error.line) + ":" + std::to_string(error.column) + " " + error.message;
    ADD_FAILURE() << refused.message;
    return refused;
  }
  fo4::avm2::Runtime runtime;
  runtime.add_file(file);
  EXPECT_TRUE(runtime.link().ok());
  fo4::avm2::Interpreter interpreter{runtime};
  return interpreter.run_script(0);
}

abc::As3CompileError refusal(const std::string& source) {
  abc::AbcFile file = callerOfTarget(1, 2);
  const std::vector<std::uint8_t> before = file.bodies[kTarget].code;
  const std::size_t strings = file.pool.strings.size();
  abc::As3CompileError error;
  EXPECT_FALSE(abc::compile_as3_method(file, kTarget, source, error)) << source;
  EXPECT_EQ(file.bodies[kTarget].code, before) << source;
  EXPECT_EQ(file.pool.strings.size(), strings) << source;
  return error;
}

}  // namespace

TEST(AbcCompileAs3, LoopsSwitchBreakAndContinueBranchToTheRightPlaces) {
  const auto result = compileAndRun(R"(
    var values:Array = [arg1, arg2, 10];
    var total:int = 0;
    for (var i:int = 0; i < values.length; i++) { total += values[i]; }
    for each (var v:int in values) total += v;
    switch (total % 4) {
      case 2: total += 1; break;
      case 0: total += 100
      default: total += 1000;
    }
    var j:int = 0;
    while (true) {
      j++;
      if (j == 3) continue;
      else if (j > 5) break;
      total += j;
    }
    do { total--; } while (total > 200 && false);
    return total;
  )",
                                    3, 4);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(result.value.as_int32(), 46);
}

TEST(AbcCompileAs3, CompoundElementAndPostfixUpdatesKeepTheOldValueWhereAs3Does) {
  const auto result = compileAndRun(R"(
    var bag = {count: 1, name: "a"};
    var list = [5];
    list[0] += bag.count++;
    var old = list[0]--;
    var label = bag.name + "-" + bag.count + "-" + old + "-" + list[0];
    var pick = arg1 || "fallback";
    var keys = "";
    for (var k in {only: 1}) keys += k;
    return label + "," + pick + "," + keys + "," + typeof arg2 + "," + (arg2 != 4) + (arg2 === 4);
  )",
                                    0, 4);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "a-2-6-5,fallback,only,number,falsetrue");
}

TEST(AbcCompileAs3, CatchAndFinallyRunOnEveryWayOutOfATry) {
  const auto result = compileAndRun(R"(
    const bang = "x";
    var trail = "";
    outer: for (var i = 0, n = 3; i < n; i++) {
      try {
        try {
          if (i == 0) continue;
          if (i == 1) throw bang;
          break outer;
        } finally { trail += "f" + i; }
      } catch (e) { trail += "c" + e; }
    }
    return trail;
  )",
                                    0, 0);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "f0f1cxf2");
}

TEST(AbcCompileAs3, AWholeFunctionDeclarationSuppliesTheParameterNames) {
  const auto result =
      compileAndRun("override public function Some.as$1::difference(left = undefined, right = undefined):* {\n"
                    "  return left > right ? left - right : -1;\n}\n",
                    10, 3);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "7");
}

TEST(AbcCompileAs3, VectorsAndRegularExpressionLiteralsBuildTheSameValuesAsAs3) {
  const auto result = compileAndRun(R"(
    var given:Vector.<int> = new <int>[arg1, arg2];
    var made:Vector.<int> = new Vector.<int>();
    made.push(given[0] + given[1]);
    var half:Number = made[0] / 1;
    return made.length + "," + half + "," + /a[/]+b/g.source;
  )",
                                    3, 4);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "1,7,a[/]+b");
}

TEST(AbcCompileAs3, AddedFieldsAndMethodsBecomeTraitsWithCompiledBodies) {
  abc::AbcFile file = callerOfTarget(1, 2);
  abc::AbcMultiname name;
  name.kind = abc::AbcMultinameKind::QName;
  name.ns = 1;
  name.name = abc::intern_string(file, "Widget");
  abc::AbcInstanceInfo instance;
  std::string message;
  ASSERT_EQ(abc::intern_multiname(file, name, instance.name, message), abc::AbcEditStatus::Ok) << message;
  instance.iinit = kTarget;
  file.instances.push_back(instance);
  file.classes.push_back(abc::AbcClassInfo{kTarget, {}});

  abc::As3CompileError error;
  ASSERT_TRUE(abc::add_as3_member(file, 0, "public var count:int = 3;", error)) << error.message;
  ASSERT_TRUE(abc::add_as3_member(file, 0, "private function scaled(by:int):int { return by * count; }", error))
      << error.message;
  ASSERT_EQ(file.instances[0].traits.size(), 2u);
  const abc::AbcTrait& added = file.instances[0].traits[1];
  EXPECT_EQ(added.kind, abc::AbcTraitKind::Method);
  EXPECT_EQ(file.methods[added.method_index].param_count, 1u);
  EXPECT_EQ(file.bodies.back().method, added.method_index);
  EXPECT_GT(file.bodies.back().code.size(), 3u);
  EXPECT_FALSE(abc::add_as3_member(file, 0, "public var count:int;", error));
}

TEST(AbcCompileAs3, AddingAMemberNeedsAClassAndOneDeclaration) {
  abc::AbcFile file = callerOfTarget(1, 2);
  const std::size_t methods = file.methods.size();
  abc::As3CompileError error;
  EXPECT_FALSE(abc::add_as3_member(file, 0, "public function f():void {}", error));
  EXPECT_EQ(error.message, "no such class");
  EXPECT_EQ(file.methods.size(), methods);
}

TEST(AbcCompileAs3, ClosuresAndLocalFunctionsShareTheOuterVariables) {
  const auto result = compileAndRun(R"(
    var total:int = 0;
    var add:Function = function(n:int):void { total += n; };
    function twice(n:int):void { add(n); add(n); }
    twice(arg1);
    add(arg2);
    return total;
  )",
                                    3, 4);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(result.value.as_int32(), 10);
}

TEST(AbcCompileAs3, AnAddedClassInANewPackageCanBeConstructedAndCalled) {
  abc::AbcFile file = callerOfTarget(3, 4);
  abc::As3CompileError error;
  ASSERT_TRUE(abc::add_as3_class(file, R"(
    package my.tools {
      public class Counter {
        private var steps:Array = [];
        private var total:int = 1;
        public function Counter(start:int) { total += start; }
        public function bump():int { steps.push(total); return twice(total) + steps.length; }
        private function twice(value:int):int { return value * 2; }
      }
    }
  )",
                                 error))
      << error.line << ":" << error.column << " " << error.message;
  ASSERT_EQ(file.instances.size(), 1u);
  EXPECT_EQ(file.instances[0].traits.size(), 4u);
  ASSERT_EQ(file.scripts.size(), 2u);
  EXPECT_FALSE(abc::add_as3_class(file, "package my.tools { public class Counter {} }", error));

  ASSERT_TRUE(abc::compile_as3_method(file, kTarget, "return new my.tools.Counter(arg1).bump();", error))
      << error.message;
  fo4::avm2::Runtime runtime;
  runtime.add_file(file);
  ASSERT_TRUE(runtime.link().ok());
  fo4::avm2::Interpreter interpreter{runtime};
  const auto result = interpreter.run_script(1);
  ASSERT_EQ(result.status, fo4::avm2::InterpreterStatus::Ok) << result.message;
  EXPECT_EQ(result.value.as_int32(), 9);
}

TEST(AbcCompileAs3, AnAddedInterfaceIsFlaggedAndEnforcedOnImplementers) {
  abc::AbcFile file = callerOfTarget(3, 4);
  abc::As3CompileError error;
  ASSERT_TRUE(abc::add_as3_class(file, "package shapes { public interface IShape { function area():int; } }", error))
      << error.message;
  ASSERT_EQ(file.instances.size(), 1u);
  EXPECT_TRUE(file.instances[0].is_interface());
  EXPECT_EQ(file.instances[0].traits.size(), 1u);
  EXPECT_FALSE(abc::add_as3_class(file, "import shapes.IShape; public class Bad implements IShape {}", error));
  EXPECT_NE(error.message.find("requires"), std::string::npos);
  EXPECT_TRUE(abc::add_as3_class(
      file, "import shapes.IShape; public class Sq implements IShape { public function area():int { return 9; } }",
      error))
      << error.message;
}

TEST(AbcCompileAs3, RenamingRemovingAndReshapingMembersKeepsCallersValid) {
  abc::AbcFile file = callerOfTarget(3, 4);
  abc::As3CompileError error;
  ASSERT_TRUE(abc::add_as3_class(file, R"(
    public class Box {
      private var size:int = 2;
      private function twice(value:int):int { return value * size; }
      public function area():int { return twice(size); }
    }
  )",
                                 error))
      << error.message;

  EXPECT_FALSE(abc::remove_as3_member(file, 0, "size", error));
  EXPECT_NE(error.message.find("still used"), std::string::npos);
  EXPECT_FALSE(abc::replace_as3_member(file, 0, "private function twice():int { return size; }", error));
  EXPECT_NE(error.message.find("1 arguments"), std::string::npos) << error.message;
  ASSERT_TRUE(abc::rename_as3_member(file, 0, "size", "width", error)) << error.message;
  EXPECT_FALSE(abc::rename_as3_member(file, 0, "size", "other", error));
  ASSERT_TRUE(abc::replace_as3_member(
      file, 0, "private function twice(value:int, more:int = 1):int { return value + more; }", error))
      << error.message;
  ASSERT_TRUE(abc::remove_as3_member(file, 0, "area", error)) << error.message;
  EXPECT_EQ(file.instances[0].traits.size(), 2u);
}

TEST(AbcCompileAs3, WithPrefersTheObjectAndRestoresTheScopeOnEveryExit) {
  const auto result = compileAndRun(R"(
    var o = {x: 1, y: 2};
    var x = 10;
    var z = 5;
    var y = 100;
    with (o) {
      x = x + z;
      y += 1;
    }
    for (var i = 0; i < 3; ++i) {
      with (o) {
        if (i == 1) break;
        x++;
      }
    }
    with (o) {
      try { throw 4; } catch (e) { y += x; }
    }
    return String(o.x) + "," + o.y + "," + x + "," + y;
  )",
                                    1, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "7,10,10,100");
}

TEST(AbcCompileAs3, XmlLiteralsAndAttributesReadAndWrite) {
  const auto result = compileAndRun(R"(
    var id = 7;
    var tag = "item";
    var doc:XML = <root><{tag} id={id} name='a{b}'>one</{tag}></root>;
    doc.item.@name = "z";
    return String(doc.item.@id) + "," + doc.item.@name + "," + (1 < 2);
  )",
                                    1, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "7,z,true");
}

TEST(AbcCompileAs3, DescendantsFiltersAndDefaultNamespacesCompile) {
  for (const char* source : {
           "var d:XML = <a><b id=\"1\"/></a>; return d..b.@id;",
           "var want = 1; var d:XML = <a><b id=\"1\"/></a>; return d.b.(@id == want);",
           "default xml namespace = \"urn:x\"; return <a/>;",
           "var d:XML = <a/>; return d..@*;",
           "return <><a/>{1}</>;",
       }) {
    abc::AbcFile file = callerOfTarget(1, 2);
    abc::As3CompileError error;
    EXPECT_TRUE(abc::compile_as3_method(file, kTarget, source, error)) << source << ": " << error.message;
  }
  EXPECT_NE(refusal("return @id;").message.find("XML value"), std::string::npos);
  EXPECT_NE(refusal("return <a>;").message.find("never closed"), std::string::npos);
}

TEST(AbcCompileAs3, NamedFunctionExpressionsSurrogatePairsWildcardsAndRuntimeNamespaces) {
  const auto result = compileAndRun(R"(
    var down = function step(n:int):int { return n > 0 ? step(n - 1) + 1 : 0; };
    return String(down(3)) + "\uD83D\uDE00";
  )",
                                    1, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(fo4::avm2::to_string(result.value), "3\xF0\x9F\x98\x80");
  abc::AbcFile file = callerOfTarget(1, 2);
  abc::As3CompileError error;
  EXPECT_TRUE(abc::compile_as3_method(
      file, kTarget, "import flash.utils.*; var ns:*; var o:* = {}; o.ns::x += 1; ns::y = 2; return o.ns::x();", error))
      << error.message;
  EXPECT_NE(refusal("return \"\\uD800\";").message.find("surrogate"), std::string::npos);
}

TEST(AbcCompileAs3, SyntaxErrorsNameTheLineAndLeaveTheFileAlone) {
  const auto error = refusal("var a = 1;\nvar b = ;");
  EXPECT_EQ(error.line, 2u);
  EXPECT_EQ(error.column, 9u);
}

TEST(AbcCompileAs3, CodeThatWouldBeSilentlyDroppedOrMisreadIsRefused) {
  EXPECT_NE(refusal("").message.find("no code"), std::string::npos);
  EXPECT_NE(
      refusal("function f(a, b) {\n  /* refused: UnsupportedOpcode at offset 0: x */\n}").message.find("decompiler"),
      std::string::npos);
  EXPECT_NE(refusal("with ({}) { function g() {} }").message.find("outside the with"), std::string::npos);
  EXPECT_NE(refusal("function f(only) { return only; }").message.find("parameter list"), std::string::npos);
  EXPECT_NE(refusal("break;").message.find("loop"), std::string::npos);
}

TEST(AbcCompileAs3, NamesAndValuesThatCannotBeCompiledFaithfullyAreRefused) {
  const auto says = [](const std::string& source, const std::string& part) {
    const auto error = refusal(source);
    EXPECT_NE(error.message.find(part), std::string::npos) << source << " -> " << error.message;
  };
  says("var a:Sprit = null;", "unknown type");
  says("return flash.utils::getTimer();", "not a name this file already uses");
  says("return arg1|flash.utils::getTimer();", "namespace set");
  says("function f(a = undefined, b = 3) {}", "default value");
  says("var arg1:int = 0;", "already a parameter");
  says("return 010;", "octal");
  says("return {1.5: 2};", "quotes");
  says("super.run();", "instance method");
  says("var total = 1; return totl;", "undeclared name");
  says("var count:int = \"three\";", "cannot be used");
}

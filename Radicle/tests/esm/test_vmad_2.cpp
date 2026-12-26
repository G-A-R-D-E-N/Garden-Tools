#include "esm_test_helpers.hpp"
#include "fo4/core/error.hpp"
#include "fo4/schema/vmad.hpp"
#include "esm_cell_world_fixture.hpp"

namespace sec_test_vmad_array_elements {
namespace {
void wstring(fo4::test::ByteWriter& out, std::string_view text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}
void object_v2(fo4::test::ByteWriter& out, std::uint32_t form_id) {
  out.u16(0);
  out.u16(0xFFFF);
  out.u32(form_id);
}
void object_v1(fo4::test::ByteWriter& out, std::uint32_t form_id) {
  out.u32(form_id);
  out.u16(0xFFFF);
  out.u16(0);
}
fo4::test::ByteWriter vmad_with_properties(std::int16_t object_format, std::uint16_t property_count, const fo4::test::ByteWriter& properties) {
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(static_cast<std::uint16_t>(object_format));
  vmad.u16(1);
  wstring(vmad, "ArrayScript");
  vmad.u8(0);
  vmad.u16(property_count);
  vmad.bytes.insert(vmad.bytes.end(), properties.bytes.begin(), properties.bytes.end());
  return vmad;
}
void begin_property(fo4::test::ByteWriter& out, std::string_view name, std::uint8_t type) {
  wstring(out, name);
  out.u8(type);
  out.u8(1);
}
int array_kinds_set(const fo4::VmadProperty& property) {
  return static_cast<int>(property.object_elements.has_value()) + static_cast<int>(property.text_elements.has_value()) +
         static_cast<int>(property.integer_elements.has_value()) + static_cast<int>(property.real_elements.has_value()) +
         static_cast<int>(property.boolean_elements.has_value());
}
}
TEST(VmadArrayElements, IntArrayDecodesEveryElement) {
  fo4::test::ByteWriter props;
  begin_property(props, "Ints", 13);
  props.u32(3);
  props.i32(0);
  props.i32(-1);
  props.i32(2147483647);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 3u);
  ASSERT_TRUE(property.integer_elements.has_value());
  EXPECT_EQ(*property.integer_elements, (std::vector<std::int32_t>{0, -1, 2147483647}));
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, FloatArrayPreservesNegativeZeroBits) {
  fo4::test::ByteWriter props;
  begin_property(props, "Reals", 14);
  props.u32(2);
  props.f32(1.5f);
  props.f32(-0.0f);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 2u);
  ASSERT_TRUE(property.real_elements.has_value());
  ASSERT_EQ(property.real_elements->size(), 2u);
  EXPECT_EQ((*property.real_elements)[0], 1.5f);
  std::uint32_t bits = 0;
  std::memcpy(&bits, &(*property.real_elements)[1], 4);
  EXPECT_EQ(bits, 0x80000000u);
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, BoolArrayTreatsAnyNonzeroByteAsTrue) {
  fo4::test::ByteWriter props;
  begin_property(props, "Flags", 15);
  props.u32(3);
  props.u8(0x00);
  props.u8(0x01);
  props.u8(0x02);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  ASSERT_TRUE(property.boolean_elements.has_value());
  EXPECT_EQ(*property.boolean_elements, (std::vector<bool>{false, true, true}));
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, StringArrayDecodesEmptyAndNonEmptyElements) {
  fo4::test::ByteWriter props;
  begin_property(props, "Names", 12);
  props.u32(2);
  wstring(props, "");
  wstring(props, "Alpha");
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  ASSERT_TRUE(property.text_elements.has_value());
  EXPECT_EQ(*property.text_elements, (std::vector<std::string>{"", "Alpha"}));
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, ObjectArrayFormat2KeepsFormIdsAndAliases) {
  fo4::test::ByteWriter props;
  begin_property(props, "Refs", 11);
  props.u32(2);
  object_v2(props, 0x0200009A);
  props.u16(0);
  props.u16(3);
  props.u32(0x02000ABC);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 2u);
  ASSERT_TRUE(property.object_elements.has_value());
  ASSERT_EQ(property.object_elements->size(), 2u);
  EXPECT_EQ((*property.object_elements)[0].object.value(), 0x0200009Au);
  EXPECT_EQ((*property.object_elements)[0].alias, -1);
  EXPECT_EQ((*property.object_elements)[1].object.value(), 0x02000ABCu);
  EXPECT_EQ((*property.object_elements)[1].alias, 3);
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, ObjectArrayFormat1DecodesSingleElement) {
  fo4::test::ByteWriter props;
  begin_property(props, "Ref", 11);
  props.u32(1);
  object_v1(props, 0x0200009A);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(1, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  ASSERT_TRUE(property.object_elements.has_value());
  ASSERT_EQ(property.object_elements->size(), 1u);
  EXPECT_EQ((*property.object_elements)[0].object.value(), 0x0200009Au);
  EXPECT_EQ((*property.object_elements)[0].alias, -1);
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, EmptyIntArrayIsEngagedAndEmpty) {
  fo4::test::ByteWriter props;
  begin_property(props, "Ints", 13);
  props.u32(0);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 0u);
  ASSERT_TRUE(property.integer_elements.has_value());
  EXPECT_TRUE(property.integer_elements->empty());
  EXPECT_EQ(array_kinds_set(property), 1);
}
TEST(VmadArrayElements, UnexposedObjectArrayWordStopsTypedReaderKeepingEarlierProperty) {
  fo4::test::ByteWriter props;
  begin_property(props, "Before", 3);
  props.i32(7);
  begin_property(props, "Refs", 11);
  props.u32(2);
  object_v2(props, 0x0200009A);
  props.u16(1);
  props.u16(3);
  props.u32(0x02000ABC);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 2, props).bytes);
  EXPECT_TRUE(result.unsupported);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  EXPECT_EQ(result.scripts[0].properties[0].name, "Before");
  EXPECT_EQ(result.scripts[0].properties[0].integer, 7);
}
TEST(VmadArrayElements, PropertyAfterArrayStillDecodesInSync) {
  fo4::test::ByteWriter props;
  begin_property(props, "Ints", 13);
  props.u32(2);
  props.i32(4);
  props.i32(5);
  begin_property(props, "After", 3);
  props.i32(9);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 2, props).bytes);
  EXPECT_FALSE(result.unsupported);
  EXPECT_EQ(result.trailing_bytes, 0u);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 2u);
  EXPECT_EQ(*result.scripts[0].properties[0].integer_elements, (std::vector<std::int32_t>{4, 5}));
  EXPECT_EQ(result.scripts[0].properties[1].name, "After");
  EXPECT_EQ(result.scripts[0].properties[1].integer, 9);
}
TEST(VmadArrayElements, StructPropertyKeepsCountAndNoArrayElements) {
  fo4::test::ByteWriter props;
  begin_property(props, "Struct", 7);
  props.u32(1);
  begin_property(props, "Member", 3);
  props.i32(5);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 1u);
  EXPECT_EQ(array_kinds_set(property), 0);
  ASSERT_TRUE(property.struct_elements.has_value());
  ASSERT_EQ(property.struct_elements->size(), 1u);
  ASSERT_EQ((*property.struct_elements)[0].members.size(), 1u);
  EXPECT_EQ((*property.struct_elements)[0].members[0].name, "Member");
  EXPECT_EQ((*property.struct_elements)[0].members[0].integer, 5);
  EXPECT_EQ(result.trailing_bytes, 0u);
}
TEST(VmadArrayElements, StructDecodesScalarAndObjectMembersInFileOrder) {
  fo4::test::ByteWriter props;
  begin_property(props, "Point", 7);
  props.u32(5);
  wstring(props, "Target");
  props.u8(1);
  props.u8(1);
  object_v2(props, 0x0200009A);
  wstring(props, "Label");
  props.u8(2);
  props.u8(0);
  wstring(props, "Alpha");
  wstring(props, "Count");
  props.u8(3);
  props.u8(0);
  props.i32(-4);
  wstring(props, "Scale");
  props.u8(4);
  props.u8(0);
  props.f32(2.5f);
  wstring(props, "Enabled");
  props.u8(5);
  props.u8(0);
  props.u8(1);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  EXPECT_FALSE(result.unsupported);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 5u);
  EXPECT_EQ(array_kinds_set(property), 0);
  ASSERT_TRUE(property.struct_elements.has_value());
  ASSERT_EQ(property.struct_elements->size(), 1u);
  const auto& members = (*property.struct_elements)[0].members;
  ASSERT_EQ(members.size(), 5u);
  EXPECT_EQ(members[0].name, "Target");
  EXPECT_EQ(members[0].type, 1);
  EXPECT_EQ(members[0].flags, 1);
  ASSERT_TRUE(members[0].object.has_value());
  EXPECT_EQ(members[0].object->object.value(), 0x0200009Au);
  EXPECT_EQ(members[0].object->alias, -1);
  EXPECT_FALSE(members[0].integer.has_value());
  EXPECT_EQ(members[1].name, "Label");
  EXPECT_EQ(members[1].type, 2);
  ASSERT_TRUE(members[1].text.has_value());
  EXPECT_EQ(*members[1].text, "Alpha");
  EXPECT_EQ(members[2].name, "Count");
  EXPECT_EQ(members[2].integer, -4);
  EXPECT_EQ(members[3].name, "Scale");
  EXPECT_EQ(members[3].real, 2.5f);
  EXPECT_EQ(members[4].name, "Enabled");
  EXPECT_EQ(members[4].boolean, true);
}
TEST(VmadArrayElements, StructArrayDecodesEachStructInOrder) {
  fo4::test::ByteWriter props;
  begin_property(props, "Pairs", 17);
  props.u32(2);
  props.u32(1);
  wstring(props, "Left");
  props.u8(3);
  props.u8(0);
  props.i32(1);
  props.u32(2);
  wstring(props, "Right");
  props.u8(3);
  props.u8(0);
  props.i32(2);
  wstring(props, "Flag");
  props.u8(5);
  props.u8(0);
  props.u8(1);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  EXPECT_FALSE(result.unsupported);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 2u);
  ASSERT_TRUE(property.struct_elements.has_value());
  ASSERT_EQ(property.struct_elements->size(), 2u);
  const auto& first = (*property.struct_elements)[0].members;
  ASSERT_EQ(first.size(), 1u);
  EXPECT_EQ(first[0].name, "Left");
  EXPECT_EQ(first[0].integer, 1);
  const auto& second = (*property.struct_elements)[1].members;
  ASSERT_EQ(second.size(), 2u);
  EXPECT_EQ(second[0].integer, 2);
  EXPECT_EQ(second[1].name, "Flag");
  EXPECT_EQ(second[1].boolean, true);
}
TEST(VmadArrayElements, EmptyStructArrayIsEngagedAndEmpty) {
  fo4::test::ByteWriter props;
  begin_property(props, "Pairs", 17);
  props.u32(0);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  const auto& property = result.scripts[0].properties[0];
  EXPECT_EQ(property.element_count, 0u);
  ASSERT_TRUE(property.struct_elements.has_value());
  EXPECT_TRUE(property.struct_elements->empty());
}
TEST(VmadArrayElements, StructWithNonScalarMemberStaysDisengagedAndInSync) {
  fo4::test::ByteWriter props;
  begin_property(props, "Nested", 7);
  props.u32(2);
  wstring(props, "Inner");
  props.u8(7);
  props.u8(0);
  props.u32(1);
  wstring(props, "Deep");
  props.u8(3);
  props.u8(0);
  props.i32(8);
  wstring(props, "Count");
  props.u8(3);
  props.u8(0);
  props.i32(6);
  begin_property(props, "After", 3);
  props.i32(9);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 2, props).bytes);
  EXPECT_FALSE(result.unsupported);
  EXPECT_EQ(result.trailing_bytes, 0u);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 2u);
  const auto& nested = result.scripts[0].properties[0];
  EXPECT_EQ(nested.element_count, 2u);
  EXPECT_FALSE(nested.struct_elements.has_value());
  ASSERT_TRUE(nested.value_tree.has_value());
  const auto& tree = *nested.value_tree;
  EXPECT_EQ(tree.type, 7);
  ASSERT_EQ(tree.children.size(), 2u);
  EXPECT_EQ(tree.children[0].name, "Inner");
  EXPECT_EQ(tree.children[0].type, 7);
  ASSERT_EQ(tree.children[0].children.size(), 1u);
  EXPECT_EQ(tree.children[0].children[0].name, "Deep");
  EXPECT_EQ(tree.children[0].children[0].integer, 8);
  EXPECT_EQ(tree.children[1].name, "Count");
  EXPECT_EQ(tree.children[1].integer, 6);
  EXPECT_EQ(result.scripts[0].properties[1].name, "After");
  EXPECT_EQ(result.scripts[0].properties[1].integer, 9);
}
TEST(VmadArrayElements, StructCarriesNestedArraysAndStructArrays) {
  fo4::test::ByteWriter props;
  begin_property(props, "Holder", 7);
  props.u32(3);
  wstring(props, "Names");
  props.u8(12);
  props.u8(0);
  props.u32(2);
  wstring(props, "a");
  wstring(props, "b");
  wstring(props, "Owners");
  props.u8(11);
  props.u8(0);
  props.u32(1);
  object_v2(props, 0x0200000A);
  wstring(props, "Rows");
  props.u8(17);
  props.u8(0);
  props.u32(2);
  props.u32(1);
  wstring(props, "N");
  props.u8(3);
  props.u8(0);
  props.i32(4);
  props.u32(0);
  begin_property(props, "After", 3);
  props.i32(9);
  const auto vmad = vmad_with_properties(2, 2, props);
  const auto result = fo4::read_vmad_scripts(vmad.bytes);
  EXPECT_FALSE(result.unsupported);
  EXPECT_FALSE(result.stopped.has_value());
  EXPECT_EQ(result.trailing_bytes, 0u);
  ASSERT_EQ(result.scripts[0].properties.size(), 2u);
  const auto& holder = result.scripts[0].properties[0];
  EXPECT_FALSE(holder.struct_elements.has_value());
  ASSERT_TRUE(holder.value_tree.has_value());
  const auto& members = holder.value_tree->children;
  ASSERT_EQ(members.size(), 3u);
  ASSERT_EQ(members[0].children.size(), 2u);
  EXPECT_EQ(members[0].children[0].type, 2);
  EXPECT_EQ(members[0].children[0].name, "");
  EXPECT_EQ(members[0].children[1].text, "b");
  ASSERT_EQ(members[1].children.size(), 1u);
  EXPECT_EQ(members[1].children[0].object->object, fo4::RawFormId{0x0200000A});
  ASSERT_EQ(members[2].children.size(), 2u);
  EXPECT_EQ(members[2].children[0].type, 7);
  ASSERT_EQ(members[2].children[0].children.size(), 1u);
  EXPECT_EQ(members[2].children[0].children[0].integer, 4);
  EXPECT_TRUE(members[2].children[1].children.empty());
  EXPECT_EQ(result.scripts[0].properties[1].integer, 9);
}
TEST(VmadArrayElements, TopLevelStructArrayWithNestedStructKeepsEveryStruct) {
  fo4::test::ByteWriter props;
  begin_property(props, "Groups", 17);
  props.u32(2);
  props.u32(1);
  wstring(props, "Inner");
  props.u8(7);
  props.u8(0);
  props.u32(1);
  wstring(props, "V");
  props.u8(5);
  props.u8(0);
  props.u8(1);
  props.u32(1);
  wstring(props, "Plain");
  props.u8(3);
  props.u8(0);
  props.i32(2);
  const auto result = fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes);
  EXPECT_FALSE(result.unsupported);
  const auto& groups = result.scripts[0].properties[0];
  EXPECT_FALSE(groups.struct_elements.has_value());
  ASSERT_TRUE(groups.value_tree.has_value());
  EXPECT_EQ(groups.value_tree->type, 17);
  ASSERT_EQ(groups.value_tree->children.size(), 2u);
  EXPECT_EQ(groups.value_tree->children[0].children[0].children[0].boolean, true);
  EXPECT_EQ(groups.value_tree->children[1].children[0].integer, 2);
}
TEST(VmadArrayElements, StructNestingStopsAtSixteenLevels) {
  const auto chain = [](std::size_t levels) {
    fo4::test::ByteWriter props;
    begin_property(props, "Deep", 7);
    for (std::size_t level = 1; level < levels; ++level) {
      props.u32(1);
      wstring(props, "S");
      props.u8(7);
      props.u8(0);
    }
    props.u32(0);
    return vmad_with_properties(2, 1, props);
  };
  const auto fits = fo4::read_vmad_scripts(chain(16).bytes);
  EXPECT_FALSE(fits.unsupported);
  ASSERT_TRUE(fits.scripts[0].properties[0].value_tree.has_value());
  const auto deep = fo4::read_vmad_scripts(chain(17).bytes);
  EXPECT_TRUE(deep.unsupported);
  ASSERT_TRUE(deep.stopped.has_value());
  EXPECT_EQ(deep.stopped->property, "Deep");
  EXPECT_EQ(deep.stopped->property_type, 7);
}
TEST(VmadArrayElements, AnArrayCountLargerThanTheRemainingBytesIsRefused) {
  fo4::test::ByteWriter props;
  begin_property(props, "Holder", 7);
  props.u32(1);
  wstring(props, "Items");
  props.u8(13);
  props.u8(0);
  props.u32(0x7fffffffu);
  props.u32(1);
  EXPECT_THROW(fo4::read_vmad_scripts(vmad_with_properties(2, 1, props).bytes), fo4::parse_error);
}
TEST(VmadArrayElements, UnknownSizeMemberNamesTheScriptAndPropertyThatEndedTheRead) {
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(2);
  wstring(vmad, "First");
  vmad.u8(0);
  vmad.u16(1);
  wstring(vmad, "Fine");
  vmad.u8(3);
  vmad.u8(1);
  vmad.i32(1);
  wstring(vmad, "Second");
  vmad.u8(0);
  vmad.u16(2);
  wstring(vmad, "Holder");
  vmad.u8(7);
  vmad.u8(1);
  vmad.u32(1);
  wstring(vmad, "Variable");
  vmad.u8(6);
  vmad.u8(0);
  const auto result = fo4::read_vmad_scripts(vmad.bytes);
  EXPECT_TRUE(result.unsupported);
  ASSERT_TRUE(result.stopped.has_value());
  EXPECT_EQ(result.stopped->script_index, 1u);
  EXPECT_EQ(result.stopped->property, "Holder");
  EXPECT_EQ(result.stopped->property_type, 7);
  EXPECT_EQ(result.stopped->declared_scripts, 2u);
  ASSERT_EQ(result.scripts.size(), 2u);
  EXPECT_EQ(result.scripts[0].properties.size(), 1u);
  EXPECT_TRUE(result.scripts[1].properties.empty());
}
TEST(VmadArrayElements, StructWithUnexposedObjectWordStopsTheTypedReader) {
  fo4::test::ByteWriter props;
  begin_property(props, "Holder", 7);
  props.u32(1);
  wstring(props, "Target");
  props.u8(1);
  props.u8(0);
  props.u16(1);
  props.u16(3);
  props.u32(0x02000ABC);
  begin_property(props, "After", 3);
  props.i32(9);
  const auto vmad = vmad_with_properties(2, 2, props);
  const auto result = fo4::read_vmad_scripts(vmad.bytes);
  EXPECT_TRUE(result.unsupported);
  ASSERT_EQ(result.scripts.size(), 1u);
  EXPECT_TRUE(result.scripts[0].properties.empty());
  EXPECT_TRUE(fo4::vmad_coverage(vmad.bytes, fo4::Signature::from_string("REFR")).unsupported);
}
TEST(VmadArrayElements, StructFollowedByScalarReadsBoth) {
  fo4::test::ByteWriter props;
  begin_property(props, "Holder", 7);
  props.u32(1);
  wstring(props, "Inner");
  props.u8(3);
  props.u8(0);
  props.i32(5);
  begin_property(props, "After", 3);
  props.i32(9);
  const auto vmad = vmad_with_properties(2, 2, props);
  const auto result = fo4::read_vmad_scripts(vmad.bytes);
  EXPECT_FALSE(result.unsupported);
  ASSERT_EQ(result.scripts.size(), 1u);
  ASSERT_EQ(result.scripts[0].properties.size(), 2u);
  const auto& holder = result.scripts[0].properties[0];
  ASSERT_TRUE(holder.struct_elements.has_value());
  ASSERT_EQ(holder.struct_elements->size(), 1u);
  const auto& members = (*holder.struct_elements)[0].members;
  ASSERT_EQ(members.size(), 1u);
  EXPECT_EQ(members[0].name, "Inner");
  EXPECT_EQ(members[0].integer, 5);
  EXPECT_EQ(result.scripts[0].properties[1].name, "After");
  EXPECT_EQ(result.scripts[0].properties[1].integer, 9);
  EXPECT_TRUE(fo4::vmad_coverage(vmad.bytes, fo4::Signature::from_string("REFR")).complete());
}
TEST(VmadArrayElements, EmptyNameScriptEntryStillWalksFlagsAndProperties) {
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(1);
  wstring(vmad, "");
  vmad.u8(0x01);
  vmad.u16(1);
  begin_property(vmad, "After", 3);
  vmad.i32(9);
  const auto result = fo4::read_vmad_scripts(vmad.bytes);
  EXPECT_FALSE(result.unsupported);
  EXPECT_EQ(result.trailing_bytes, 0u);
  ASSERT_EQ(result.scripts.size(), 1u);
  EXPECT_TRUE(result.scripts[0].name.empty());
  EXPECT_EQ(result.scripts[0].flags, 0x01);
  ASSERT_EQ(result.scripts[0].properties.size(), 1u);
  EXPECT_EQ(result.scripts[0].properties[0].name, "After");
  EXPECT_EQ(result.scripts[0].properties[0].integer, 9);
}
}  // namespace sec_test_vmad_array_elements

namespace sec_test_vmad_fragment_readers {
using fo4::test::esm::ByteWriter;
namespace {
using namespace fo4;
namespace fixture = fo4::test::vmad;
struct Frag {
  std::uint32_t index{0};
  std::uint8_t unknown{0x2A};
  std::string script{"PF_Frag"};
  std::string function;
};
void fragment_script(ByteWriter& out, std::string_view name) {
  fixture::name(out, name);
  out.u8(0);
  out.u16(0);
}
void write_fragment(ByteWriter& out, const Frag& frag) {
  out.u8(frag.unknown);
  fixture::name(out, frag.script);
  fixture::name(out, frag.function);
}
std::vector<std::byte> pack_extras(std::uint8_t flags, const std::vector<Frag>& entries) {
  ByteWriter out;
  out.u8(3);
  out.u8(flags);
  fragment_script(out, "PF_Pack");
  for (const auto& entry : entries) write_fragment(out, entry);
  return out.bytes;
}
std::vector<std::byte> indexed_extras(const std::vector<Frag>& entries) {
  ByteWriter out;
  out.u8(3);
  fragment_script(out, "PF_Indexed");
  out.u16(static_cast<std::uint16_t>(entries.size()));
  for (const auto& entry : entries) {
    out.u32(entry.index);
    write_fragment(out, entry);
  }
  return out.bytes;
}
std::span<const std::byte> view(const std::vector<std::byte>& bytes) { return std::span<const std::byte>(bytes); }
}  // namespace
TEST(VmadFragmentReaders, PackDecodesEveryFlaggedEntryInFlagOrder) {
  const auto bytes = pack_extras(0x05, {{0, 0x10, "PF_Pack", "Fragment_Begin"}, {0, 0x20, "PF_Pack", "Fragment_Change"}});
  const auto extras = read_pack_vmad_extras(view(bytes), 2);
  ASSERT_FALSE(extras.unsupported) << extras.unsupported_reason;
  EXPECT_TRUE(extras.fully_consumed);
  EXPECT_EQ(extras.version, 3);
  EXPECT_EQ(extras.flags, 0x05);
  EXPECT_EQ(extras.script_name, "PF_Pack");
  ASSERT_EQ(extras.fragments.size(), 2u);
  EXPECT_EQ(extras.fragments[0].flag, 0x01);
  EXPECT_EQ(extras.fragments[0].unknown, 0x10);
  EXPECT_EQ(extras.fragments[0].script, "PF_Pack");
  EXPECT_EQ(extras.fragments[0].function, "Fragment_Begin");
  EXPECT_EQ(extras.fragments[1].flag, 0x04);
  EXPECT_EQ(extras.fragments[1].unknown, 0x20);
  EXPECT_EQ(extras.fragments[1].function, "Fragment_Change");
  EXPECT_EQ(extras.fragments[1].end, bytes.size());
  EXPECT_EQ(extras.fragments[1].offset, extras.fragments[0].end);
}
TEST(VmadFragmentReaders, PackWithNoFlagsDecodesToNoFragmentsAndIsFullyConsumed) {
  const auto bytes = pack_extras(0x00, {});
  const auto extras = read_pack_vmad_extras(view(bytes), 2);
  EXPECT_FALSE(extras.unsupported);
  EXPECT_TRUE(extras.fully_consumed);
  EXPECT_TRUE(extras.fragments.empty());
}
TEST(VmadFragmentReaders, PackTruncatedAtEveryLengthReportsUnsupportedWithoutThrowing) {
  const auto bytes = pack_extras(0x03, {{0, 1, "PF_Pack", "Fragment_Begin"}, {0, 2, "PF_Pack", "Fragment_End"}});
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    SCOPED_TRACE(length);
    const std::vector<std::byte> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length));
    const auto extras = read_pack_vmad_extras(view(prefix), 2);
    EXPECT_TRUE(extras.unsupported);
    EXPECT_FALSE(extras.unsupported_reason.empty());
    EXPECT_FALSE(extras.fully_consumed);
  }
}
TEST(VmadFragmentReaders, PackTrailingGarbageDecodesButIsNotFullyConsumed) {
  auto bytes = pack_extras(0x01, {{0, 7, "PF_Pack", "Fragment_Begin"}});
  const auto clean_size = bytes.size();
  bytes.push_back(std::byte{0xAA});
  bytes.push_back(std::byte{0xBB});
  bytes.push_back(std::byte{0xCC});
  const auto extras = read_pack_vmad_extras(view(bytes), 2);
  EXPECT_FALSE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
  ASSERT_EQ(extras.fragments.size(), 1u);
  EXPECT_EQ(extras.fragments[0].end, clean_size);
}
TEST(VmadFragmentReaders, PackWithVariableFragmentPropertyIsUnsupported) {
  ByteWriter out;
  out.u8(3);
  out.u8(0x01);
  fixture::name(out, "PF_Pack");
  out.u8(0);
  out.u16(1);
  fixture::name(out, "Var");
  out.u8(6);
  out.u8(0);
  write_fragment(out, {0, 1, "PF_Pack", "Fragment_Begin"});
  const auto extras = read_pack_vmad_extras(view(out.bytes), 2);
  EXPECT_TRUE(extras.unsupported);
  EXPECT_FALSE(extras.unsupported_reason.empty());
  EXPECT_FALSE(extras.fully_consumed);
  EXPECT_EQ(extras.script_name, "PF_Pack");
}
TEST(VmadFragmentReaders, PackEmptySpanReportsUnsupported) {
  const auto extras = read_pack_vmad_extras(std::span<const std::byte>{}, 2);
  EXPECT_TRUE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
}
TEST(VmadFragmentReaders, PerkDecodesIndexKeyedFragments) {
  const auto bytes = indexed_extras({{100, 0x2A, "PF_Perk", "Fragment_100"}, {0x80000001u, 0x01, "PF_Perk", "Fragment_Large"}});
  const auto extras = read_perk_vmad_extras(view(bytes), 2);
  ASSERT_FALSE(extras.unsupported) << extras.unsupported_reason;
  EXPECT_TRUE(extras.fully_consumed);
  EXPECT_EQ(extras.script_name, "PF_Indexed");
  ASSERT_EQ(extras.fragments.size(), 2u);
  EXPECT_EQ(extras.fragments[0].index, 100u);
  EXPECT_EQ(extras.fragments[0].unknown, 0x2A);
  EXPECT_EQ(extras.fragments[0].script, "PF_Perk");
  EXPECT_EQ(extras.fragments[0].function, "Fragment_100");
  EXPECT_EQ(extras.fragments[1].index, 0x80000001u);
  EXPECT_EQ(extras.fragments[1].function, "Fragment_Large");
  EXPECT_EQ(extras.fragments[1].end, bytes.size());
}
TEST(VmadFragmentReaders, PerkTruncatedAtEveryLengthReportsUnsupportedWithoutThrowing) {
  const auto bytes = indexed_extras({{1, 0, "PF_Perk", "Fragment_1"}, {2, 0, "PF_Perk", "Fragment_2"}});
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    SCOPED_TRACE(length);
    const std::vector<std::byte> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length));
    const auto extras = read_perk_vmad_extras(view(prefix), 2);
    EXPECT_TRUE(extras.unsupported);
    EXPECT_FALSE(extras.fully_consumed);
  }
}
TEST(VmadFragmentReaders, PerkTrailingGarbageDecodesButIsNotFullyConsumed) {
  auto bytes = indexed_extras({{5, 0, "PF_Perk", "Fragment_5"}});
  const auto clean_size = bytes.size();
  bytes.push_back(std::byte{0x01});
  const auto extras = read_perk_vmad_extras(view(bytes), 2);
  EXPECT_FALSE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
  ASSERT_EQ(extras.fragments.size(), 1u);
  EXPECT_EQ(extras.fragments[0].end, clean_size);
}
TEST(VmadFragmentReaders, PerkWithCountLargerThanPayloadIsUnsupported) {
  ByteWriter out;
  out.u8(3);
  fragment_script(out, "PF_Indexed");
  out.u16(3);
  out.u32(1);
  write_fragment(out, {0, 0, "PF_Perk", "Fragment_1"});
  const auto extras = read_perk_vmad_extras(view(out.bytes), 2);
  EXPECT_TRUE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
}
TEST(VmadFragmentReaders, TermDecodesIndexKeyedFragments) {
  const auto bytes = indexed_extras({{0, 0x00, "PF_Term", "Fragment_Zero"}, {7, 0x03, "PF_Term", "Fragment_Seven"}});
  const auto extras = read_term_vmad_extras(view(bytes), 2);
  ASSERT_FALSE(extras.unsupported) << extras.unsupported_reason;
  EXPECT_TRUE(extras.fully_consumed);
  ASSERT_EQ(extras.fragments.size(), 2u);
  EXPECT_EQ(extras.fragments[0].index, 0u);
  EXPECT_EQ(extras.fragments[1].index, 7u);
  EXPECT_EQ(extras.fragments[1].unknown, 0x03);
  EXPECT_EQ(extras.fragments[1].script, "PF_Term");
  EXPECT_EQ(extras.fragments[1].function, "Fragment_Seven");
  EXPECT_EQ(extras.fragments[1].end, bytes.size());
}
TEST(VmadFragmentReaders, TermTruncatedAtEveryLengthReportsUnsupportedWithoutThrowing) {
  const auto bytes = indexed_extras({{1, 0, "PF_Term", "Fragment_1"}});
  for (std::size_t length = 0; length < bytes.size(); ++length) {
    SCOPED_TRACE(length);
    const std::vector<std::byte> prefix(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(length));
    const auto extras = read_term_vmad_extras(view(prefix), 2);
    EXPECT_TRUE(extras.unsupported);
    EXPECT_FALSE(extras.fully_consumed);
  }
}
TEST(VmadFragmentReaders, TermTrailingGarbageDecodesButIsNotFullyConsumed) {
  auto bytes = indexed_extras({{3, 0, "PF_Term", "Fragment_3"}});
  const auto clean_size = bytes.size();
  bytes.push_back(std::byte{0xFF});
  bytes.push_back(std::byte{0xFE});
  const auto extras = read_term_vmad_extras(view(bytes), 2);
  EXPECT_FALSE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
  ASSERT_EQ(extras.fragments.size(), 1u);
  EXPECT_EQ(extras.fragments[0].end, clean_size);
}
TEST(VmadFragmentReaders, TermUnknownObjectFormatInScriptEntryIsUnsupported) {
  ByteWriter out;
  out.u8(3);
  fixture::name(out, "PF_Term");
  out.u8(0);
  out.u16(1);
  fixture::name(out, "Target");
  out.u8(1);
  out.u8(0);
  out.u32(0x801);
  const auto extras = read_term_vmad_extras(view(out.bytes), 9);
  EXPECT_TRUE(extras.unsupported);
  EXPECT_FALSE(extras.fully_consumed);
}
}  // namespace sec_test_vmad_fragment_readers

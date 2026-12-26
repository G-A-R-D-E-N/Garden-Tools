#include "esm_test_helpers.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include <exception>

namespace sec_test_fsts_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_key = "000800:Patch.esp";
Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes make_plugin(std::initializer_list<std::uint32_t> counts, std::initializer_list<std::uint32_t> links) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto steps = fo4::test::begin_group(out, "FSTP", 0);
  const auto step = fo4::test::begin_record(out, "FSTP", 0, 0x01000815u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleStep"));
  fo4::test::end_record(out, step);
  fo4::test::end_group(out, steps);
  const auto group = fo4::test::begin_group(out, "FSTS", 0);
  const auto record = fo4::test::begin_record(out, "FSTS", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleSteps"));
  fo4::test::write_subrecord(out, "XCNT", words(counts));
  fo4::test::write_subrecord(out, "DATA", words(links));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes make_plugin(std::initializer_list<std::uint32_t> counts) {
  return make_plugin(counts, {0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000811});
}
Bytes footstep_plugin(bool with_counter, std::initializer_list<std::uint32_t> counts) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto steps = fo4::test::begin_group(out, "FSTP", 0);
  const auto step = fo4::test::begin_record(out, "FSTP", 0, 0x01000815u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleStep"));
  fo4::test::end_record(out, step);
  fo4::test::end_group(out, steps);
  const auto group = fo4::test::begin_group(out, "FSTS", 0);
  const auto record = fo4::test::begin_record(out, "FSTS", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleSteps"));
  if (with_counter) fo4::test::write_subrecord(out, "XCNT", words(counts));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
template <typename Fn> std::string thrown_message(Fn&& fn) {
  try {
    fn();
  } catch (const std::exception& error) { return error.what(); }
  return {};
}
fo4::schema::FormLinkListDescriptor list(std::string_view path) {
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("FSTS"), path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::FormLinkListDescriptor{});
}
std::vector<fo4::FormKey> list_values(const fo4::Plugin& plugin, const fo4::FormKey& record, const fo4::schema::FormLinkListDescriptor& descriptor) {
  const auto values = fo4::schema::record_formlink_list_values(plugin, record, descriptor);
  EXPECT_TRUE(values.has_value());
  return values.value_or(std::vector<fo4::FormKey>{});
}
std::size_t list_size(const fo4::Plugin& plugin, const fo4::FormKey& record, const fo4::schema::FormLinkListDescriptor& descriptor) {
  const auto size = fo4::schema::record_formlink_list_size(plugin, record, descriptor);
  EXPECT_TRUE(size.has_value());
  return size.value_or(0);
}
std::vector<std::byte> subrecord_bytes(const fo4::Plugin& plugin, const fo4::FormKey& record, fo4::Signature signature) {
  const auto* found = fo4::find_record(plugin, record);
  EXPECT_NE(found, nullptr);
  if (found == nullptr) return {};
  for (const auto& subrecord : found->subrecords) { if (subrecord.signature == signature) return subrecord.data; }
  return {};
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("FSTS"), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
}  // namespace
TEST(FstsRows, XcntCountRowsUseTheXEditStructLayout) {
  const auto walking = row("FSTS\\WalkingCount");
  const auto running = row("FSTS\\RunningCount");
  const auto sprinting = row("FSTS\\SprintingCount");
  const auto sneaking = row("FSTS\\SneakingCount");
  const auto swimming = row("FSTS\\SwimmingCount");
  for (const auto* field : {&walking, &running, &sprinting, &sneaking, &swimming}) {
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("XCNT"));
    EXPECT_EQ(field->scalar.storage, fo4::schema::ScalarStorage::u32);
    EXPECT_TRUE(field->scalar.embedded);
    EXPECT_EQ(field->scalar.payload_size, std::size_t{20});
    EXPECT_EQ(field->scalar.minimum, 0.0);
    EXPECT_EQ(field->scalar.maximum, 4294967295.0);
    EXPECT_FALSE(field->scalar.address.repeated);
  }
  EXPECT_EQ(walking.scalar.offset, std::size_t{0});
  EXPECT_EQ(running.scalar.offset, std::size_t{4});
  EXPECT_EQ(sprinting.scalar.offset, std::size_t{8});
  EXPECT_EQ(sneaking.scalar.offset, std::size_t{12});
  EXPECT_EQ(swimming.scalar.offset, std::size_t{16});
  EXPECT_FALSE(fo4::schema::scalar_descriptor(fo4::Signature::from_string("XCNT")).has_value());
}
TEST(FstsRows, ReadsTheFiveCategoryCounts) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const std::array<std::pair<std::string_view, std::string_view>, 5> expected{{
      {"FSTS\\WalkingCount", "1"}, {"FSTS\\RunningCount", "2"}, {"FSTS\\SprintingCount", "0"}, {"FSTS\\SneakingCount", "1"}, {"FSTS\\SwimmingCount", "1"}, }};
  for (const auto& [path, value] : expected) {
    const auto field = row(path);
    EXPECT_EQ(fo4::record_field_count(plugin, record, field), std::optional<std::size_t>{1}) << path;
    const auto* found = fo4::find_record(plugin, record);
    ASSERT_NE(found, nullptr);
    ASSERT_EQ(found->subrecords.size(), std::size_t{3});
    const auto bytes = fo4::schema::scalar_field_bytes(found->subrecords[1].data, field.scalar);
    EXPECT_EQ(fo4::schema::decode_scalar(bytes, field.scalar), value) << path;
  }
  EXPECT_EQ(fo4::record_field_count(plugin, record, "FSTS\\Footsteps"), std::optional<std::size_t>{5});
}
TEST(FstsRows, RefusesGenericEditsOfTheDerivedCounts) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_THROW(fo4::set_record_scalar(plugin, record, row("FSTS\\WalkingCount"), 0, "2"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, record, row("FSTS\\SwimmingCount"), 0, "3"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_string(plugin, record, row("FSTS\\SneakingCount"), 0, "1"), fo4::schema::ScalarError);
  const auto fsts = fo4::Signature::from_string("FSTS");
  EXPECT_TRUE(fo4::schema::is_derived_scalar_row(fsts, fo4::Signature::from_string("XCNT")));
  EXPECT_FALSE(fo4::schema::is_derived_scalar_row(fsts, fo4::Signature::from_string("DATA")));
  EXPECT_FALSE(fo4::schema::is_derived_scalar_row(fo4::Signature::from_string("SNDR"), fo4::Signature::from_string("XCNT")));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* found = fo4::find_record(reread, record);
  ASSERT_NE(found, nullptr);
  EXPECT_EQ(found->subrecords[1].data, words({1, 2, 0, 1, 1}));
}
TEST(FstsRows, ShortXcntPayloadsHideTheCountsPastTheirEnd) {
  const auto sneaking = row("FSTS\\SneakingCount");
  const auto swimming = row("FSTS\\SwimmingCount");
  const auto twelve = words({1, 2, 0});
  const auto twenty = words({1, 2, 0, 1, 1});
  EXPECT_TRUE(fo4::schema::scalar_field_bytes(twelve, sneaking.scalar).empty());
  EXPECT_TRUE(fo4::schema::scalar_field_bytes(twelve, swimming.scalar).empty());
  EXPECT_EQ(fo4::schema::scalar_field_bytes(twenty, sneaking.scalar).size(), std::size_t{4});
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(twenty, swimming.scalar), swimming.scalar), "1");
}
TEST(FstsRows, CategoryListsSliceThePackedFootstepArray) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto swimming = list("FSTS\\SwimmingFootsteps");
  const auto sneaking = list("FSTS\\SneakingFootsteps");
  const auto sprinting = list("FSTS\\SprintingFootsteps");
  const auto running = list("FSTS\\RunningFootsteps");
  const auto walking = list("FSTS\\WalkingFootsteps");
  EXPECT_EQ(swimming.counter, fo4::Signature::from_string("XCNT"));
  EXPECT_EQ(swimming.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(swimming.counter_payload_size, std::size_t{20});
  EXPECT_EQ(swimming.segment_count, std::size_t{5});
  EXPECT_EQ(walking.segment_index, std::size_t{4});
  EXPECT_EQ(swimming.segment_index, std::size_t{0});
  EXPECT_EQ(list_size(plugin, record, swimming), std::size_t{1});
  EXPECT_EQ(list_size(plugin, record, sneaking), std::size_t{1});
  EXPECT_EQ(list_size(plugin, record, sprinting), std::size_t{0});
  EXPECT_EQ(list_size(plugin, record, running), std::size_t{2});
  EXPECT_EQ(list_size(plugin, record, walking), std::size_t{1});
  const auto swimming_step = fo4::FormKey::parse("000815:Patch.esp");
  const auto sneaking_step = fo4::FormKey::parse("000814:Patch.esp");
  const auto running_steps = std::vector<fo4::FormKey>{fo4::FormKey::parse("000812:Patch.esp"), fo4::FormKey::parse("000813:Patch.esp")};
  const auto walking_step = fo4::FormKey::parse("000811:Patch.esp");
  EXPECT_EQ(list_values(plugin, record, swimming), (std::vector<fo4::FormKey>{swimming_step}));
  EXPECT_EQ(list_values(plugin, record, sneaking), (std::vector<fo4::FormKey>{sneaking_step}));
  EXPECT_TRUE(list_values(plugin, record, sprinting).empty());
  EXPECT_EQ(list_values(plugin, record, running), running_steps);
  EXPECT_EQ(list_values(plugin, record, walking), (std::vector<fo4::FormKey>{walking_step}));
}
TEST(FstsRows, CategoryInsertRewritesItsCountAndShiftsOnlyItsBytes) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  const auto running = list("FSTS\\RunningFootsteps");
  const auto step = fo4::FormKey::parse("000815:Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, record, walking, 0, step), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({2, 2, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")),
            words({0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000815, 0x01000811}));
  EXPECT_EQ(list_values(plugin, record, walking), (std::vector<fo4::FormKey>{step, fo4::FormKey::parse("000811:Patch.esp")}));
  EXPECT_EQ(list_size(plugin, record, running), std::size_t{2});
  EXPECT_EQ(list_values(plugin, record, running).at(0), fo4::FormKey::parse("000812:Patch.esp"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_bytes(reread, record, fo4::Signature::from_string("DATA")),
            words({0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000815, 0x01000811}));
  EXPECT_EQ(list_size(reread, record, walking), std::size_t{2});
}
TEST(FstsRows, CategoryRemoveAndClearRewriteOnlyTheirOwnCount) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  const auto sprinting = list("FSTS\\SprintingFootsteps");
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, record, walking, 0), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({0, 2, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")), words({0x01000815, 0x01000814, 0x01000812, 0x01000813}));
  EXPECT_EQ(list_size(plugin, record, walking), std::size_t{0});
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, record, walking, 0), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(plugin, record, sprinting), fo4::schema::FormLinkListMutationStatus::unchanged);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({0, 2, 0, 1, 1}));
  const auto swimming = list("FSTS\\SwimmingFootsteps");
  auto emptied = fo4::read_plugin(make_plugin({0, 0, 0, 0, 1}, {0x01000811}), "Patch.esp");
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(emptied, record, swimming), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(emptied, record, fo4::Signature::from_string("XCNT")), words({0, 0, 0, 0, 0}));
  EXPECT_TRUE(subrecord_bytes(emptied, record, fo4::Signature::from_string("DATA")).empty());
  EXPECT_EQ(list_size(emptied, record, swimming), std::size_t{0});
}
TEST(FstsRows, CategoryListsRefuseACounterThatDoesNotMatchTheBody) {
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}, {0x01000815, 0x01000814, 0x01000812, 0x01000813}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  EXPECT_THROW(fo4::schema::record_formlink_list_size(plugin, record, walking), fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::schema::record_formlink_list_values(plugin, record, walking), fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::schema::insert_record_formlink_list_element( plugin, record, walking, 0, fo4::FormKey::parse("000815:Patch.esp")),
               fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::schema::remove_record_formlink_list_element(plugin, record, walking, 0), fo4::schema::FormLinkListError);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({1, 2, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")), words({0x01000815, 0x01000814, 0x01000812, 0x01000813}));
  auto short_counter = fo4::read_plugin(make_plugin({1, 2, 0}), "Patch.esp");
  EXPECT_THROW(fo4::schema::record_formlink_list_size(short_counter, record, walking), fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::schema::record_formlink_list_values(short_counter, record, walking), fo4::schema::FormLinkListError);
  EXPECT_EQ(subrecord_bytes(short_counter, record, fo4::Signature::from_string("XCNT")), words({1, 2, 0}));
  EXPECT_EQ(subrecord_bytes(short_counter, record, fo4::Signature::from_string("DATA")), words({0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000811}));
}
TEST(FstsRows, EmptyCategoryListCreatesItsCounterOnTheFirstInsert) {
  // Constraint: a set with neither XCNT nor DATA must create the counter with its first link (regression: insertion_boundary_unavailable).
  auto plugin = fo4::read_plugin(footstep_plugin(false, {}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  EXPECT_EQ(list_size(plugin, record, walking), std::size_t{0});
  EXPECT_TRUE(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")).empty());
  EXPECT_TRUE(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")).empty());
  const auto step = fo4::FormKey::parse("000815:Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, record, walking, 0, step), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({1, 0, 0, 0, 0}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")), words({0x01000815}));
  const auto* found = fo4::find_record(plugin, record);
  ASSERT_NE(found, nullptr);
  ASSERT_EQ(found->subrecords.size(), std::size_t{3});
  EXPECT_EQ(found->subrecords[1].signature, fo4::Signature::from_string("XCNT"));
  EXPECT_EQ(found->subrecords[2].signature, fo4::Signature::from_string("DATA"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(list_values(reread, record, walking), (std::vector<fo4::FormKey>{step}));
  EXPECT_EQ(subrecord_bytes(reread, record, fo4::Signature::from_string("XCNT")), words({1, 0, 0, 0, 0}));
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, record, walking, 0), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({0, 0, 0, 0, 0}));
  EXPECT_TRUE(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")).empty());
}
TEST(FstsRows, CategoryAppendStopsAtTheListBoundary) {
  // Constraint: an append must stop at index == size and a refusal must not step a count word (regression: refused append still wrote XCNT).
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto running = list("FSTS\\RunningFootsteps");
  const auto step = fo4::FormKey::parse("000815:Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, record, running, 2, step), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({1, 3, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")),
            words({0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000815, 0x01000811}));
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, record, running, 4, step), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({1, 3, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")),
            words({0x01000815, 0x01000814, 0x01000812, 0x01000813, 0x01000815, 0x01000811}));
}
TEST(FstsRows, CategoryCountMismatchFailsClosedWithTheExactMessage) {
  // Constraint: a counter that disagrees with the array must fail closed on the documented message without a partial write.
  auto plugin = fo4::read_plugin(make_plugin({1, 2, 0, 1, 1}, {0x01000815, 0x01000814, 0x01000812, 0x01000813}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  const auto step = fo4::FormKey::parse("000815:Patch.esp");
  EXPECT_EQ(thrown_message([&] { fo4::schema::record_formlink_list_size(plugin, record, walking); }),
            "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(thrown_message([&] { fo4::schema::record_formlink_list_values(plugin, record, walking); }),
            "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(thrown_message([&] {
              fo4::schema::insert_record_formlink_list_element(plugin, record, walking, 0, step);
            }), "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(thrown_message([&] {
              fo4::schema::remove_record_formlink_list_element(plugin, record, walking, 0);
            }), "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({1, 2, 0, 1, 1}));
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")), words({0x01000815, 0x01000814, 0x01000812, 0x01000813}));
  auto short_counter = fo4::read_plugin(make_plugin({1, 2, 0}), "Patch.esp");
  EXPECT_EQ(thrown_message([&] {
              fo4::schema::record_formlink_list_size(short_counter, record, walking);
            }), "FSTS\\WalkingFootsteps counter subrecord has the wrong size");
  EXPECT_EQ(thrown_message([&] {
              fo4::schema::insert_record_formlink_list_element(short_counter, record, walking, 0, step);
            }), "FSTS\\WalkingFootsteps counter subrecord has the wrong size");
  EXPECT_EQ(subrecord_bytes(short_counter, record, fo4::Signature::from_string("XCNT")), words({1, 2, 0}));
}
TEST(FstsRows, CounterWordsAtTheRepresentableMaximumDoNotWrap) {
  // Constraint: count words that total 2^32 must not wrap to zero and pass as an empty array.
  auto plugin = fo4::read_plugin( footstep_plugin(true, {0xFFFFFFFFu, 1, 0, 0, 0}), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  const auto walking = list("FSTS\\WalkingFootsteps");
  EXPECT_EQ(thrown_message([&] { fo4::schema::record_formlink_list_size(plugin, record, walking); }),
            "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(thrown_message([&] {
              fo4::schema::insert_record_formlink_list_element( plugin, record, walking, 0, fo4::FormKey::parse("000815:Patch.esp"));
            }), "FSTS\\WalkingFootsteps counters do not match the link array");
  EXPECT_EQ(subrecord_bytes(plugin, record, fo4::Signature::from_string("XCNT")), words({0xFFFFFFFFu, 1, 0, 0, 0}));
  EXPECT_TRUE(subrecord_bytes(plugin, record, fo4::Signature::from_string("DATA")).empty());
  auto with_link = fo4::read_plugin(make_plugin({0xFFFFFFFFu, 1, 0, 0, 0}, {0x01000815}), "Patch.esp");
  EXPECT_EQ(thrown_message([&] { fo4::schema::record_formlink_list_size(with_link, record, walking); }),
            "FSTS\\WalkingFootsteps counters do not match the link array");
}
}  // namespace sec_test_fsts_rows

namespace sec_test_mswp_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_key = "000800:Patch.esp";
Bytes real(float value) {
  ByteWriter out;
  out.f32(value);
  return out.bytes;
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "MSWP", 0);
  const auto record = fo4::test::begin_record(out, "MSWP", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleSwap"));
  fo4::test::write_subrecord(out, "FNAM", zstr("Props"));
  fo4::test::write_subrecord(out, "BNAM", zstr("Props\\Box.BGSM"));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\BoxRust.BGSM"));
  fo4::test::write_subrecord(out, "CNAM", real(0.5f));
  fo4::test::write_subrecord(out, "BNAM", zstr("Props\\Lid.BGSM"));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\LidRust.BGSM"));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> make_two_index_plugin() {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "MSWP", 0);
  const auto record = fo4::test::begin_record(out, "MSWP", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("TwoIndexes"));
  fo4::test::write_subrecord(out, "BNAM", zstr("Props\\Box.BGSM"));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\BoxRust.BGSM"));
  fo4::test::write_subrecord(out, "CNAM", real(0.5f));
  fo4::test::write_subrecord(out, "BNAM", zstr("Props\\Lid.BGSM"));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\LidRust.BGSM"));
  fo4::test::write_subrecord(out, "CNAM", real(0.75f));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes subrecord_at(const fo4::Plugin& plugin, std::string_view signature, std::size_t ordinal) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_key;
    return {};
  }
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    if (seen++ == ordinal) return sub.data;
  }
  ADD_FAILURE() << signature << ' ' << ordinal;
  return {};
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MSWP"), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
fo4::schema::SubrecordGroupDescriptor substitutions() {
  const auto group = fo4::schema::subrecord_group_descriptor(fo4::Signature::from_string("MSWP"), "MSWP\\Substitutions");
  EXPECT_TRUE(group.has_value());
  return group.value_or(fo4::schema::SubrecordGroupDescriptor{});
}
std::string decoded(const fo4::Plugin& plugin, std::string_view path, std::size_t ordinal) {
  const auto field = row(path);
  const auto data = subrecord_at(plugin, field.scalar.subrecord.to_string(), ordinal);
  const auto bytes = fo4::schema::scalar_field_bytes(data, field.scalar);
  return fo4::schema::decode_scalar(bytes, field.scalar);
}
}  // namespace
TEST(MswpRows, RowsUseTheXEditSubrecordsAndStorage) {
  const auto bnam = row("MSWP\\OriginalMaterial");
  EXPECT_EQ(bnam.scalar.subrecord, fo4::Signature::from_string("BNAM"));
  EXPECT_EQ(bnam.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_FALSE(bnam.scalar.embedded);
  EXPECT_TRUE(bnam.scalar.address.repeated);
  const auto snam = row("MSWP\\ReplacementMaterial");
  EXPECT_EQ(snam.scalar.subrecord, fo4::Signature::from_string("SNAM"));
  EXPECT_EQ(snam.scalar.storage, fo4::schema::ScalarStorage::zstring);
  const auto cnam = row("MSWP\\ColorRemappingIndex");
  EXPECT_EQ(cnam.scalar.subrecord, fo4::Signature::from_string("CNAM"));
  EXPECT_EQ(cnam.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_FALSE(cnam.scalar.embedded);
  EXPECT_TRUE(cnam.scalar.address.repeated);
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor("MSWP\\FNAM").has_value());
}
TEST(MswpRows, ReadsEverySubstitutionPairAndTheColorIndex) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("MSWP\\OriginalMaterial")), std::optional<std::size_t>{2});
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("MSWP\\ReplacementMaterial")), std::optional<std::size_t>{2});
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("MSWP\\ColorRemappingIndex")), std::optional<std::size_t>{1});
  EXPECT_EQ(decoded(plugin, "MSWP\\OriginalMaterial", 0), "Props\\Box.BGSM");
  EXPECT_EQ(decoded(plugin, "MSWP\\OriginalMaterial", 1), "Props\\Lid.BGSM");
  EXPECT_EQ(decoded(plugin, "MSWP\\ReplacementMaterial", 0), "Props\\BoxRust.BGSM");
  EXPECT_EQ(decoded(plugin, "MSWP\\ReplacementMaterial", 1), "Props\\LidRust.BGSM");
  EXPECT_EQ(decoded(plugin, "MSWP\\ColorRemappingIndex", 0), "0.5");
}
TEST(MswpRows, ReadsOneColorIndexPerSubstitution) {
  auto plugin = fo4::read_plugin(make_two_index_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::record_field_count(plugin, record, row("MSWP\\ColorRemappingIndex")), std::optional<std::size_t>{2});
  EXPECT_EQ(decoded(plugin, "MSWP\\ColorRemappingIndex", 0), "0.5");
  EXPECT_EQ(decoded(plugin, "MSWP\\ColorRemappingIndex", 1), "0.75");
  EXPECT_EQ(fo4::set_record_scalar(plugin, record, row("MSWP\\ColorRemappingIndex"), 1, "0.25"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record, row("MSWP\\ColorRemappingIndex"), 2, "0.125"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "CNAM", 0), real(0.5f));
  EXPECT_EQ(subrecord_at(reread, "CNAM", 1), real(0.25f));
}
TEST(MswpRows, WritesOnePairAndLeavesItsNeighborsUntouched) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::set_record_string(plugin, record, row("MSWP\\ReplacementMaterial"), 1, "Props\\LidBlue.BGSM"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, record, row("MSWP\\ColorRemappingIndex"), 0, "0.25"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, record, row("MSWP\\OriginalMaterial"), 2, "Props\\Hinge.BGSM"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_string(plugin, record, row("MSWP\\OriginalMaterial"), 0, "Props\\Box.BGSM"), fo4::ScalarMutationStatus::unchanged);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "BNAM", 0), zstr("Props\\Box.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 1), zstr("Props\\Lid.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "SNAM", 0), zstr("Props\\BoxRust.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "SNAM", 1), zstr("Props\\LidBlue.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "CNAM", 0), real(0.25f));
  EXPECT_EQ(subrecord_at(reread, "FNAM", 0), zstr("Props"));
  EXPECT_EQ(subrecord_at(reread, "EDID", 0), zstr("RadicleSwap"));
}
TEST(MswpRows, RefusesANonStringSetterOnAStringRow) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_THROW(fo4::set_record_scalar(plugin, record, row("MSWP\\OriginalMaterial"), 0, "1"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_string(plugin, record, row("MSWP\\ColorRemappingIndex"), 0, "0.5"), fo4::schema::ScalarError);
}
TEST(MswpRows, InterleavedSubstitutionsPassAuthoringPreflight) {
  const auto constraint = fo4::schema::record_authoring_constraint(fo4::Signature::from_string("MSWP"));
  ASSERT_TRUE(constraint.has_value());
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  ASSERT_EQ(rules.size(), 1u);
  EXPECT_EQ(rules[0].signature, fo4::Signature::from_string("EDID"));
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(k_key))) {
    EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ": " << issue.message;
    EXPECT_NE(issue.code, "subrecord_order_invalid") << issue.path;
  }
}
TEST(MswpRows, SubstitutionGroupIsALeaderRunOfSkippableMembers) {
  const auto group = substitutions();
  EXPECT_EQ(group.record, fo4::Signature::from_string("MSWP"));
  EXPECT_EQ(group.path, "MSWP\\Substitutions");
  EXPECT_EQ(group.count_subrecord, fo4::Signature{});
  ASSERT_EQ(group.members.size(), 4u);
  EXPECT_EQ(group.members[0].subrecord, fo4::Signature::from_string("BNAM"));
  EXPECT_TRUE(group.members[0].required);
  EXPECT_FALSE(group.members[0].skippable);
  ASSERT_EQ(group.members[0].default_payload.size(), 1u);
  EXPECT_EQ(group.members[0].default_payload[0], std::uint8_t{0});
  EXPECT_EQ(group.members[1].subrecord, fo4::Signature::from_string("SNAM"));
  EXPECT_FALSE(group.members[1].required);
  EXPECT_TRUE(group.members[1].skippable);
  ASSERT_EQ(group.members[1].default_payload.size(), 1u);
  EXPECT_EQ(group.members[2].subrecord, fo4::Signature::from_string("FNAM"));
  EXPECT_FALSE(group.members[2].required);
  EXPECT_TRUE(group.members[2].skippable);
  EXPECT_TRUE(group.members[2].default_payload.empty());
  EXPECT_EQ(group.members[3].subrecord, fo4::Signature::from_string("CNAM"));
  EXPECT_FALSE(group.members[3].required);
  EXPECT_TRUE(group.members[3].skippable);
  EXPECT_EQ(group.members[3].payload_size, 0u);
  ASSERT_EQ(group.members[3].default_payload.size(), 4u);
  EXPECT_EQ(group.members[3].default_payload[3], std::uint8_t{0});
  const auto member = fo4::schema::subrecord_group_for_member(fo4::Signature::from_string("MSWP"), fo4::Signature::from_string("CNAM"));
  ASSERT_TRUE(member.has_value());
  EXPECT_EQ(member->path, group.path);
}
TEST(MswpRows, SpansSkipTheTreeFolderAndFollowEachLeader) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto spans = fo4::subrecord_group_spans(plugin, fo4::FormKey::parse(k_key), substitutions());
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 2u);
  EXPECT_EQ((*spans)[0].first, 2u);
  EXPECT_EQ((*spans)[0].end, 5u);
  EXPECT_EQ((*spans)[1].first, 5u);
  EXPECT_EQ((*spans)[1].end, 7u);
}
TEST(MswpRows, InsertsASubstitutionWithItsDefaultMaterialsAndColor) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, record, substitutions(), 1), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, record, substitutions(), 4), fo4::SubrecordGroupMutationStatus::index_out_of_range);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "EDID", 0), zstr("RadicleSwap"));
  EXPECT_EQ(subrecord_at(reread, "FNAM", 0), zstr("Props"));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 0), zstr("Props\\Box.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 1), zstr(""));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 2), zstr("Props\\Lid.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "SNAM", 1), zstr(""));
  EXPECT_EQ(subrecord_at(reread, "SNAM", 2), zstr("Props\\LidRust.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "CNAM", 0), real(0.5f));
  EXPECT_EQ(subrecord_at(reread, "CNAM", 1), real(0.0f));
}
TEST(MswpRows, RemovesOneSubstitutionAndKeepsItsNeighbors) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto record = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, record, substitutions(), 0), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, record, substitutions(), 1), fo4::SubrecordGroupMutationStatus::index_out_of_range);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "EDID", 0), zstr("RadicleSwap"));
  EXPECT_EQ(subrecord_at(reread, "FNAM", 0), zstr("Props"));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 0), zstr("Props\\Lid.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "SNAM", 0), zstr("Props\\LidRust.BGSM"));
  EXPECT_EQ(fo4::record_field_count(reread, record, row("MSWP\\ColorRemappingIndex")), std::optional<std::size_t>{0});
}
TEST(MswpRows, ASkippableMemberBeforeTheFirstLeaderBelongsToNoRun) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "MSWP", 0);
  const auto record = fo4::test::begin_record(out, "MSWP", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("OrphanSwap"));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\Orphan.BGSM"));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto spans = fo4::subrecord_group_spans(plugin, key, substitutions());
  ASSERT_TRUE(spans.has_value());
  EXPECT_TRUE(spans->empty());
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, key, substitutions(), 0), fo4::SubrecordGroupMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_at(reread, "SNAM", 0), zstr("Props\\Orphan.BGSM"));
  EXPECT_EQ(subrecord_at(reread, "BNAM", 0), zstr(""));
  EXPECT_EQ(subrecord_at(reread, "CNAM", 0), real(0.0f));
}
TEST(MswpRows, OutOfOrderSubstitutionFailsClosedWithoutMutation) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto group = fo4::test::begin_group(out, "MSWP", 0);
  const auto record = fo4::test::begin_record(out, "MSWP", 0, 0x01000800u);
  fo4::test::write_subrecord(out, "EDID", zstr("OutOfOrder"));
  fo4::test::write_subrecord(out, "BNAM", zstr("Props\\Box.BGSM"));
  fo4::test::write_subrecord(out, "CNAM", real(0.5f));
  fo4::test::write_subrecord(out, "SNAM", zstr("Props\\BoxRust.BGSM"));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::insert_record_subrecord_group(plugin, key, substitutions(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::remove_record_subrecord_group(plugin, key, substitutions(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, row("MSWP\\ColorRemappingIndex"), 0, "0.25"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_mswp_rows

namespace sec_test_wp9_cobj_rows {
using fo4::test::esm::u16_bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
struct LinkRow {
  std::string_view path;
  std::string_view subrecord;
  bool nullable;
  std::string_view target;
  std::string_view rejected;
};
constexpr LinkRow k_link_rows[] = {
    {"COBJ\\CreatedObject", "CNAM", true, "ARMO", "KYWD"}, {"COBJ\\WorkbenchKeyword", "BNAM", false, "KYWD", "ARMO"},
    {"COBJ\\MenuArtObject", "ANAM", false, "ARTO", "KYWD"}, {"COBJ\\PickUpSound", "YNAM", false, "SNDR", "SOUN"},
    {"COBJ\\PutDownSound", "ZNAM", false, "SNDR", "SOUN"}, };
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes intv(std::uint16_t count, std::uint16_t priority) {
  ByteWriter out;
  out.u16(count);
  out.u16(priority);
  return out.bytes;
}
void add_cobj(ByteWriter& out, std::uint32_t local_id, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords) {
  const auto group = fo4::test::begin_group(out, "COBJ", 0);
  const auto record = fo4::test::begin_record(out, "COBJ", 0, 0x02000000u | local_id);
  for (const auto& [subrecord, data] : subrecords) { fo4::test::write_subrecord(out, subrecord, data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 6, 0x900, 1.0f, 0);
  add_cobj(out, 0xA01, {{"EDID", zstr("RadicleRecipe")}, {"CNAM", u32_bytes(0x01000A20)}, {"BNAM", u32_bytes(0x01000A21)}, {"FNAM", u32_words({0x01000A22})},
                        {"INTV", intv(5, 0x0102)}});
  add_cobj(out, 0xA02, {{"EDID", zstr("RadicleCount")}, {"INTV", Bytes{std::byte{0x03}, std::byte{0x00}}}});
  add_cobj(out, 0xA03, {{"EDID", zstr("RadicleBare")}, {"INTV", intv(1, 0)}});
  add_cobj(out, 0xA04, {{"EDID", zstr("RadicleCnam")}, {"CNAM", u32_bytes(0x01000A20)}, {"INTV", intv(1, 0)}});
  add_cobj(out, 0xA05, {{"EDID", zstr("RadicleSounds")}, {"YNAM", u32_bytes(0x01000A30)}, {"ZNAM", u32_bytes(0x01000A31)}, {"ANAM", u32_bytes(0x01000A40)},
                        {"INTV", intv(1, 0)}});
  return out;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
Bytes scalar_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("COBJ"), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return {};
  }
  const auto data = sub_bytes(plugin, key, field->scalar.subrecord.to_string());
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::string signature_list(const fo4::Plugin& plugin, std::string_view key) {
  std::string out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (std::size_t index = 0; index < record->subrecords.size(); ++index) {
    if (index != 0) out += ',';
    out += record->subrecords[index].signature.to_string();
  }
  return out;
}
fo4::schema::FormLinkListDescriptor category_list() {
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("COBJ"), "COBJ\\Category");
  if (!descriptor) throw std::invalid_argument("COBJ\\Category row is missing");
  return *descriptor;
}
fo4::schema::FormLinkFieldDescriptor link_field(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("COBJ"), path);
  if (!field) throw std::invalid_argument("COBJ link row is missing");
  return *field;
}
}  // namespace
TEST(WP9CobjRows, LinkRowsCarryXEditSubrecordTargetsAndNullability) {
  for (const auto& row : k_link_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("COBJ"), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_EQ(field->offset, 0u);
    EXPECT_EQ(field->nullable, row.nullable);
    ASSERT_EQ(field->payload_sizes[0], 4u);
    EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*field, fo4::Signature::from_string(row.target)));
    EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*field, fo4::Signature::from_string(row.rejected)));
  }
}
TEST(WP9CobjRows, CategoryListIsPackedKeywordsWithoutCounter) {
  const auto descriptor = category_list();
  EXPECT_EQ(descriptor.subrecord, fo4::Signature::from_string("FNAM"));
  EXPECT_EQ(descriptor.storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(descriptor.counter, fo4::Signature{});
  EXPECT_FALSE(descriptor.nullable);
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(descriptor, fo4::Signature::from_string("KYWD")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(descriptor, fo4::Signature::from_string("ARMO")));
}
TEST(WP9CobjRows, IntvScalarsReadTheCountAndGatePriorityOnPayloadSize) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  EXPECT_EQ(scalar_bytes(plugin, "000A01:Patch.esp", "COBJ\\CreatedObjectCount"), u16_bytes(5));
  EXPECT_EQ(scalar_bytes(plugin, "000A01:Patch.esp", "COBJ\\Priority"), u16_bytes(0x0102));
  EXPECT_EQ(scalar_bytes(plugin, "000A02:Patch.esp", "COBJ\\CreatedObjectCount"), u16_bytes(3));
  EXPECT_TRUE(scalar_bytes(plugin, "000A02:Patch.esp", "COBJ\\Priority").empty());
}
TEST(WP9CobjRows, IntvScalarsWriteAndRereadThroughTheirRows) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto priority = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("COBJ"), "COBJ\\Priority");
  ASSERT_TRUE(priority.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *priority, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000A01:Patch.esp", "INTV"), (intv(5, 9)));
}
TEST(WP9CobjRows, CreatedObjectAndWorkbenchKeywordRetargetAndNullRules) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto none = fo4::FormKey{};
  const auto created = link_field("COBJ\\CreatedObject");
  const auto workbench = link_field("COBJ\\WorkbenchKeyword");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, created, fo4::FormKey::parse("000A30:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, created, none), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, workbench, none), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, workbench, fo4::FormKey::parse("000A31:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000A01:Patch.esp", "CNAM"), u32_bytes(0));
  EXPECT_EQ(sub_bytes(reread, "000A01:Patch.esp", "BNAM"), u32_bytes(0x01000A31));
}
TEST(WP9CobjRows, SoundAndArtLinksRetargetAndRejectNull) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A05:Patch.esp");
  const auto none = fo4::FormKey{};
  const auto pick_up = link_field("COBJ\\PickUpSound");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, pick_up, fo4::FormKey::parse("000A32:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, link_field("COBJ\\MenuArtObject"), none), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000A05:Patch.esp", "YNAM"), u32_bytes(0x01000A32));
  EXPECT_EQ(sub_bytes(reread, "000A05:Patch.esp", "ANAM"), u32_bytes(0x01000A40));
}
TEST(WP9CobjRows, CategoryKeywordsInsertAndRemoveKeepPackedPayload) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto descriptor = category_list();
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 1, fo4::FormKey::parse("000A23:Objects.esp")), updated);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 0, fo4::FormKey::parse("000A21:Objects.esp")), updated);
  EXPECT_EQ(sub_bytes(plugin, "000A01:Patch.esp", "FNAM"), (u32_words({0x01000A21, 0x01000A22, 0x01000A23})));
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 0), updated);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 1), updated);
  EXPECT_EQ(sub_bytes(plugin, "000A01:Patch.esp", "FNAM"), u32_bytes(0x01000A22));
  EXPECT_EQ(signature_list(plugin, "000A01:Patch.esp"), "EDID,CNAM,BNAM,FNAM,INTV");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 1u);
}
TEST(WP9CobjRows, CategoryKeywordAnchorsAfterTheNearestPresentPredecessor) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto descriptor = category_list();
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  const auto bare = fo4::FormKey::parse("000A03:Patch.esp");
  const auto cnam = fo4::FormKey::parse("000A04:Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, bare, descriptor, 0, fo4::FormKey::parse("000A24:Objects.esp")), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), "EDID,FNAM,INTV");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, cnam, descriptor, 0, fo4::FormKey::parse("000A24:Objects.esp")), updated);
  EXPECT_EQ(signature_list(plugin, "000A04:Patch.esp"), "EDID,CNAM,FNAM,INTV");
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, bare, descriptor, 0), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), "EDID,INTV");
}
TEST(WP9CobjRows, CreateThroughGenericPathWritesEdidThenIntvInAuthoringOrder) {
  auto plugin = fo4::read_plugin(make_plugin().bytes, "Patch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string("COBJ"), "RadicleNew");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  EXPECT_EQ(created.key, fo4::FormKey::parse("000900:Patch.esp"));
  EXPECT_EQ(signature_list(plugin, "000900:Patch.esp"), "EDID,INTV");
  EXPECT_EQ(sub_bytes(plugin, "000900:Patch.esp", "INTV"), intv(1, 0));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, fo4::Signature::from_string("FVPA")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, fo4::Signature::from_string("CNAM")), fo4::SubrecordAddStatus::no_default);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, created.key, fo4::Signature::from_string("INTV"), 0), fo4::SubrecordRemoveStatus::below_minimum);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, created.key, category_list(), 0, fo4::FormKey::parse("000A25:Objects.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(signature_list(plugin, "000900:Patch.esp"), "EDID,FNAM,INTV");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(reread, "000900:Patch.esp"), "EDID,FNAM,INTV");
  EXPECT_EQ(sub_bytes(reread, "000900:Patch.esp", "INTV"), intv(1, 0));
}
}  // namespace sec_test_wp9_cobj_rows

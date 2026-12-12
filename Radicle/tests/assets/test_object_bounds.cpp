#include "fo4/forms/object_bounds.hpp"
#include "fo4/nif/model_bounds.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "condition_scope_fixture.hpp"
#include "mesh_plain_fixture.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using fo4::forms::ObjectBounds;
using fo4::forms::ObjectBoundsWrite;
using fo4::test::scope::zstring;

const fo4::FormKey k_key = fo4::FormKey::parse("000800:Cond.esp");

Bytes obnd(std::array<std::int16_t, 6> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u16(static_cast<std::uint16_t>(value));
  return out.bytes;
}

std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, k_key)->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}

void expect_bounds(const std::optional<ObjectBounds>& actual, std::array<std::int16_t, 6> expected) {
  ASSERT_TRUE(actual.has_value());
  EXPECT_EQ((std::array<std::int16_t, 6>{actual->min_x, actual->min_y, actual->min_z, actual->max_x, actual->max_y,
                                         actual->max_z}),
            expected);
}

}  // namespace

// Invariant: this test must fail when the plain mesh frame is not turned back into NIF axes or the units are not game units.
TEST(ObjectBounds, ModelBoundsCoverTheTransformedShapeInGameUnitsAndNifAxes) {
  const auto nif = fo4::nif::read_nif(mesh_plain_fixture::rigid_nif(mesh_plain_fixture::rotated_z_xf()));
  expect_bounds(fo4::nif::model_object_bounds(nif), {8, 20, 30, 10, 22, 30});
}

TEST(ObjectBounds, ExtentIsRoundedOutwardClampedAndRejectedWhenInvertedOrNotFinite) {
  expect_bounds(fo4::forms::object_bounds_from_extent({-1.5, 0.0, 2.1}, {3.2, 4.0, 2.9}), {-2, 0, 2, 4, 4, 3});
  expect_bounds(fo4::forms::object_bounds_from_extent({-1e9, 0.0, 0.0}, {1e9, 0.0, 0.0}), {-32768, 0, 0, 32767, 0, 0});
  EXPECT_FALSE(fo4::forms::object_bounds_from_extent({1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}).has_value());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(fo4::forms::object_bounds_from_extent({nan, 0.0, 0.0}, {0.0, 0.0, 0.0}).has_value());
}

// Invariant: this test must fail when an existing OBND moves or duplicates, when a missing one lands before EDID, or when a record type without OBND gains one.
TEST(ObjectBounds, WriterReplacesInsertsAndRefusesRecordsWithoutBounds) {
  auto existing = fo4::test::scope::make_plugin("STAT", {{"OBND", obnd({0, 0, 0, 1, 1, 1})}, {"MODL", zstring("a.nif")}});
  const ObjectBounds bounds{-5, -6, -7, 5, 6, 7};
  EXPECT_EQ(fo4::forms::set_object_bounds(existing, k_key, bounds), ObjectBoundsWrite::written);
  auto reread = fo4::read_plugin(fo4::write_plugin(existing), "Cond.esp");
  EXPECT_EQ(signatures(reread), (std::vector<std::string>{"EDID", "OBND", "MODL"}));
  expect_bounds(fo4::forms::read_object_bounds(*fo4::find_record(reread, k_key)), {-5, -6, -7, 5, 6, 7});
  EXPECT_EQ(fo4::forms::set_object_bounds(reread, k_key, bounds), ObjectBoundsWrite::unchanged);

  auto missing = fo4::test::scope::make_plugin("MISC", {{"FULL", zstring("Thing")}, {"MODL", zstring("b.nif")}});
  EXPECT_FALSE(fo4::forms::read_object_bounds(*fo4::find_record(missing, k_key)).has_value());
  EXPECT_EQ(fo4::forms::set_object_bounds(missing, k_key, bounds), ObjectBoundsWrite::written);
  EXPECT_EQ(signatures(fo4::read_plugin(fo4::write_plugin(missing), "Cond.esp")),
            (std::vector<std::string>{"EDID", "OBND", "FULL", "MODL"}));

  auto global = fo4::test::scope::make_plugin("GLOB", {{"FNAM", Bytes{std::byte{'f'}}}});
  EXPECT_FALSE(fo4::forms::takes_object_bounds(fo4::Signature::from_string("GLOB")));
  EXPECT_TRUE(fo4::forms::takes_object_bounds(fo4::Signature::from_string("STAT")));
  EXPECT_EQ(fo4::forms::set_object_bounds(global, k_key, bounds), ObjectBoundsWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_object_bounds(global, fo4::FormKey::parse("000900:Cond.esp"), bounds),
            ObjectBoundsWrite::record_missing);
}

TEST(ObjectBounds, ArmorUsesItsWorldModelAndOthersUseModl) {
  const auto armor = fo4::test::scope::make_plugin("ARMO", {{"MOD2", zstring("")}, {"MOD4", zstring("female.nif")}});
  EXPECT_EQ(fo4::forms::object_bounds_model(*fo4::find_record(armor, k_key)), std::optional<std::string>{"female.nif"});
  const auto weapon = fo4::test::scope::make_plugin("WEAP", {{"MODL", zstring("gun.nif")}});
  EXPECT_EQ(fo4::forms::object_bounds_model(*fo4::find_record(weapon, k_key)), std::optional<std::string>{"gun.nif"});
  const auto bare = fo4::test::scope::make_plugin("MISC", {{"FULL", zstring("x")}});
  EXPECT_FALSE(fo4::forms::object_bounds_model(*fo4::find_record(bare, k_key)).has_value());
}

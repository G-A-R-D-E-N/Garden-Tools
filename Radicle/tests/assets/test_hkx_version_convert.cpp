#include "fo4/hkx/version_convert.hpp"
#include "fo4/hkx/packfile.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using fo4::hkx::HkxClassSchema;
using fo4::hkx::HkxContainerKind;
using fo4::hkx::HkxConversionDiagnostic;
using fo4::hkx::HkxConversionMap;
using fo4::hkx::HkxConversionResult;
using fo4::hkx::HkxConvertStatus;
using fo4::hkx::HkxDiagnosticLevel;
using fo4::hkx::HkxSemanticDocument;
using fo4::hkx::HkxSemanticObject;
using fo4::hkx::HkxValue;
using fo4::hkx::HkxVersionPairSupport;

HkxValue int_val(std::int64_t value) {
  HkxValue out;
  out.kind = HkxValue::Kind::Integer;
  out.integer = value;
  return out;
}

HkxValue bool_val(bool value) {
  HkxValue out;
  out.kind = HkxValue::Kind::Bool;
  out.boolean = value;
  return out;
}

HkxValue str_val(std::string text) {
  HkxValue out;
  out.kind = HkxValue::Kind::String;
  out.text = std::move(text);
  return out;
}

HkxValue ref_val(std::uint64_t target) {
  HkxValue out;
  out.kind = HkxValue::Kind::Reference;
  out.target = target;
  return out;
}

void put_le32(std::vector<std::byte>& out, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    out[at + i] = static_cast<std::byte>((value >> (i * 8u)) & 0xFFu);
  }
}

void put_be32(std::vector<std::byte>& out, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) {
    out[at + i] = static_cast<std::byte>((value >> ((3u - i) * 8u)) & 0xFFu);
  }
}

void put_ascii(std::vector<std::byte>& out, std::size_t at, std::string_view text) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    out[at + i] = static_cast<std::byte>(text[i]);
  }
}

std::vector<std::byte> make_tag0_with_sdkv(std::string_view sdkv) {
  const std::uint32_t sdkv_size = static_cast<std::uint32_t>(8u + sdkv.size());
  const std::uint32_t total_size = 8u + sdkv_size;
  std::vector<std::byte> bytes(total_size, std::byte{0});
  put_be32(bytes, 0, 0x40000000u | total_size);
  put_ascii(bytes, 4, "TAG0");
  put_be32(bytes, 8, sdkv_size);
  put_ascii(bytes, 12, "SDKV");
  put_ascii(bytes, 16, sdkv);
  return bytes;
}

std::vector<std::byte> make_packfile_header(std::string_view version, std::int32_t file_version,
                                            std::uint8_t pointer_size) {
  std::vector<std::byte> bytes(64, std::byte{0});
  put_le32(bytes, 0x00, 0x57E0E057u);
  put_le32(bytes, 0x04, 0x10C0C010u);
  put_le32(bytes, 0x0C, static_cast<std::uint32_t>(file_version));
  bytes[0x10] = static_cast<std::byte>(pointer_size);
  put_ascii(bytes, 0x28, version);
  return bytes;
}

}  // namespace

TEST(HkxVersionConvert, ParsesPackfileAndTagfileSdkVersions) {
  const auto fo4 = fo4::hkx::parse_havok_version("hk_2014.1.0-r1");
  ASSERT_TRUE(fo4.has_value());
  EXPECT_EQ(fo4->year, 2014u);
  EXPECT_EQ(fo4->major, 1u);
  EXPECT_EQ(fo4->minor, 0u);
  EXPECT_EQ(fo4->release, "r1");
  EXPECT_EQ(fo4->raw, "hk_2014.1.0-r1");

  const auto fo76 = fo4::hkx::parse_havok_version("20150100");
  ASSERT_TRUE(fo76.has_value());
  EXPECT_EQ(fo76->year, 2015u);
  EXPECT_EQ(fo76->major, 1u);
  EXPECT_EQ(fo76->minor, 0u);
  EXPECT_TRUE(fo76->release.empty());
  EXPECT_EQ(fo76->raw, "20150100");

  EXPECT_FALSE(fo4::hkx::parse_havok_version("").has_value());
  EXPECT_FALSE(fo4::hkx::parse_havok_version("hk_2014.1").has_value());
  EXPECT_FALSE(fo4::hkx::parse_havok_version("hk_2014.1.0-").has_value());
  EXPECT_FALSE(fo4::hkx::parse_havok_version("2015010").has_value());
  EXPECT_FALSE(fo4::hkx::parse_havok_version("19990100").has_value());
}

TEST(HkxVersionConvert, ProbesPackfileAndTagfileContainersBounded) {
  const auto pack = fo4::hkx::probe_hkx_container(make_packfile_header("hk_2014.1.0-r1", 11, 8));
  EXPECT_EQ(pack.container, HkxContainerKind::Packfile);
  EXPECT_EQ(pack.file_version, 11);
  EXPECT_EQ(pack.pointer_size, 8u);
  EXPECT_EQ(pack.version, "hk_2014.1.0-r1");
  EXPECT_EQ(pack.version_offset, 0x28u);
  ASSERT_TRUE(pack.parsed.has_value());
  EXPECT_EQ(pack.parsed->year, 2014u);

  const auto tag = fo4::hkx::probe_hkx_container(make_tag0_with_sdkv("20150100"));
  EXPECT_EQ(tag.container, HkxContainerKind::Tagfile);
  EXPECT_EQ(tag.version, "20150100");
  EXPECT_EQ(tag.version_offset, 16u);
  ASSERT_TRUE(tag.parsed.has_value());
  EXPECT_EQ(tag.parsed->year, 2015u);
  EXPECT_EQ(tag.parsed->major, 1u);

  const std::vector<std::byte> junk(12, std::byte{0x5A});
  const auto unknown = fo4::hkx::probe_hkx_container(junk);
  EXPECT_EQ(unknown.container, HkxContainerKind::Unknown);
  EXPECT_TRUE(unknown.version.empty());
  EXPECT_FALSE(unknown.parsed.has_value());
}

TEST(HkxVersionConvert, KnownVersionPairsExposeIdentityAndFixtureGatedEntries) {
  ASSERT_FALSE(fo4::hkx::known_version_pairs().empty());

  const auto* fo4_same = fo4::hkx::find_version_pair("hk_2014.1.0-r1", "hk_2014.1.0-r1");
  ASSERT_NE(fo4_same, nullptr);
  EXPECT_EQ(fo4_same->support, HkxVersionPairSupport::VerifiedIdentity);
  EXPECT_EQ(fo4::hkx::version_pair_support_name(fo4_same->support), "verified-identity");
  EXPECT_FALSE(fo4_same->evidence.empty());

  const auto* fo76 = fo4::hkx::find_version_pair("20150100", "hk_2014.1.0-r1");
  ASSERT_NE(fo76, nullptr);
  EXPECT_EQ(fo76->source_container, HkxContainerKind::Tagfile);
  EXPECT_EQ(fo76->target_container, HkxContainerKind::Packfile);
  EXPECT_EQ(fo76->support, HkxVersionPairSupport::FixtureGated);

  EXPECT_EQ(fo4::hkx::find_version_pair("hk_2099.0.0-r1", "hk_2014.1.0-r1"), nullptr);

  const auto* verified = fo4::hkx::find_conversion_map(fo4::hkx::verified_conversion_maps(), "hk_2014.1.0-r1",
                                                       "hk_2014.1.0-r1");
  ASSERT_NE(verified, nullptr);
  EXPECT_FALSE(verified->evidence.empty());
}

TEST(HkxVersionConvert, SpecialConverterTransformsIncompatibleMembersAndPreservesExactAccounting) {
  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{1, "hkaBone", {{"name", str_val("Spine")}, {"lockTranslation", bool_val(false)}}};

  HkxConversionMap noop_map;
  noop_map.source_version = "hk_2015.1.0-r1";
  noop_map.target_version = "hk_2014.1.0-r1";
  noop_map.evidence = "synthetic special converter test";
  auto& noop_rule = noop_map.rules["hkaBone"];
  noop_rule.target_type = "hkaBone";
  noop_rule.special_converter = [](const HkxSemanticObject&, HkxSemanticObject&, std::vector<HkxConversionDiagnostic>&) {
    return false;
  };

  HkxConversionResult unchanged;
  ASSERT_EQ(fo4::hkx::convert_document(doc, noop_map, unchanged), HkxConvertStatus::Ok);
  EXPECT_EQ(unchanged.report.exact_objects, 1u);
  EXPECT_EQ(unchanged.report.patched_objects, 0u);

  HkxConversionMap patch_map = noop_map;
  patch_map.rules["hkaBone"].special_converter = [](const HkxSemanticObject& source, HkxSemanticObject& converted,
                                                    std::vector<HkxConversionDiagnostic>&) {
    if (source.members.at("name").text == "Spine") {
      converted.members["lockTranslation"] = bool_val(true);
      return true;
    }
    return false;
  };

  HkxConversionResult patched;
  ASSERT_EQ(fo4::hkx::convert_document(doc, patch_map, patched), HkxConvertStatus::Ok);
  EXPECT_EQ(patched.report.exact_objects, 0u);
  EXPECT_EQ(patched.report.patched_objects, 1u);
  EXPECT_TRUE(patched.document.objects.at(1).members.at("lockTranslation").boolean);
}

TEST(HkxVersionConvert, SpecialConverterDanglingReferenceFailsClosed) {
  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{1, "hkaSkeleton", {{"name", str_val("Rig")}}};

  HkxConversionMap map;
  map.source_version = "hk_2015.1.0-r1";
  map.target_version = "hk_2014.1.0-r1";
  map.evidence = "synthetic dangling ref test";
  auto& rule = map.rules["hkaSkeleton"];
  rule.target_type = "hkaSkeleton";
  rule.special_converter = [](const HkxSemanticObject&, HkxSemanticObject& converted,
                              std::vector<HkxConversionDiagnostic>&) {
    HkxValue array;
    array.kind = HkxValue::Kind::Array;
    array.items.push_back(ref_val(999));
    converted.members["children"] = std::move(array);
    return true;
  };

  HkxConversionResult result;
  EXPECT_EQ(fo4::hkx::convert_document(doc, map, result), HkxConvertStatus::Refused);
  EXPECT_TRUE(result.document.objects.empty());
  EXPECT_EQ(result.report.dropped_references, 1u);
  const bool found_error = std::any_of(result.diagnostics.begin(), result.diagnostics.end(), [](const auto& diag) {
    return diag.level == HkxDiagnosticLevel::Error && diag.member == "children[0]" &&
           diag.message.find("999") != std::string::npos;
  });
  EXPECT_TRUE(found_error);
}

TEST(HkxVersionConvert, ValidateConvertedDocumentCatchesMissingLayoutRootAndDanglingReferences) {
  HkxSemanticDocument doc;
  doc.root = 42;
  HkxValue nested_struct;
  nested_struct.kind = HkxValue::Kind::Struct;
  nested_struct.names = {"target"};
  nested_struct.items = {ref_val(77)};
  doc.objects[1] = HkxSemanticObject{1, "hkaUnknownClass", {{"link", std::move(nested_struct)}}};

  const auto diagnostics = fo4::hkx::validate_converted_document(doc);
  ASSERT_EQ(diagnostics.size(), 3u);
  EXPECT_NE(diagnostics[0].message.find("no verified layout"), std::string::npos);
  EXPECT_EQ(diagnostics[1].member, "link.target");
  EXPECT_NE(diagnostics[1].message.find("77"), std::string::npos);
  EXPECT_NE(diagnostics[2].message.find("42"), std::string::npos);
}

TEST(HkxVersionConvert, PlanClassMigrationDiffsAgainstFallout4Layouts) {
  HkxClassSchema source;
  source.name = "hkaBone";
  source.members = {
      {"name", "stringptr", 0},
      {"lockTranslation", "int32", 8},
      {"new2015Flag", "bool", 12},
  };

  const auto plan = fo4::hkx::plan_class_migration(source);
  EXPECT_TRUE(plan.layout_found);
  EXPECT_EQ(plan.exact_members, std::vector<std::string>{"name"});
  EXPECT_EQ(plan.type_changed_members, std::vector<std::string>{"lockTranslation"});
  EXPECT_EQ(plan.dropped_members, std::vector<std::string>{"new2015Flag"});
  EXPECT_TRUE(plan.missing_target_members.empty());

  HkxClassSchema unknown;
  unknown.name = "hkaFutureClass";
  EXPECT_FALSE(fo4::hkx::plan_class_migration(unknown).layout_found);
}

TEST(HkxVersionConvert, DeriveConversionMapBuildsIdentityAndExplicitDropRulesAndOmitsIncompatibleTypes) {
  HkxClassSchema exact_bone;
  exact_bone.name = "hkaBone";
  exact_bone.members = {{"name", "stringptr", 0}, {"lockTranslation", "bool", 8}};

  HkxClassSchema binding_with_extra;
  binding_with_extra.name = "hkaAnimationBinding";
  binding_with_extra.members = {
      {"originalSkeletonName", "stringptr", 16},
      {"animation", "pointer of struct", 24},
      {"transformTrackToBoneIndices", "array of int16", 32},
      {"floatTrackToFloatSlotIndices", "array of int16", 48},
      {"partitionIndices", "array of int16", 64},
      {"blendHint", "enum of int8", 80},
      {"extra2015Meta", "int32", 84},
  };

  HkxClassSchema incompatible_class;
  incompatible_class.name = "hkaSkeleton";
  incompatible_class.members = {{"name", "int32", 16}};

  const std::vector<HkxClassSchema> schemas{exact_bone, binding_with_extra, incompatible_class};
  const HkxConversionMap map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "synthetic TAG0 schema", schemas);

  EXPECT_TRUE(map.identity.contains("hkaBone"));
  ASSERT_TRUE(map.rules.contains("hkaAnimationBinding"));
  EXPECT_TRUE(map.rules.at("hkaAnimationBinding").dropped.contains("extra2015Meta"));
  EXPECT_FALSE(map.identity.contains("hkaSkeleton"));
  EXPECT_FALSE(map.rules.contains("hkaSkeleton"));

  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{
      1,
      "hkaAnimationBinding",
      {{"originalSkeletonName", str_val("Rig")}, {"blendHint", int_val(0)}, {"extra2015Meta", int_val(12)}}};
  doc.objects[2] = HkxSemanticObject{2, "hkaBone", {{"name", str_val("Root")}, {"lockTranslation", bool_val(false)}}};

  HkxConversionResult result;
  ASSERT_EQ(fo4::hkx::convert_document(doc, map, result), HkxConvertStatus::Ok);
  EXPECT_EQ(result.report.exact_objects, 1u);
  EXPECT_EQ(result.report.patched_objects, 1u);
  EXPECT_EQ(result.report.dropped_fields, 1u);
  EXPECT_EQ(result.document.objects.at(1).members.count("extra2015Meta"), 0u);
}

TEST(HkxVersionConvert, DeriveConversionMapOmitsClassesWithMissingTargetMembers) {
  HkxClassSchema incomplete_bone;
  incomplete_bone.name = "hkaBone";
  incomplete_bone.members = {{"name", "stringptr", 0}};

  const auto plan = fo4::hkx::plan_class_migration(incomplete_bone);
  ASSERT_TRUE(plan.layout_found);
  EXPECT_EQ(plan.missing_target_members, std::vector<std::string>{"lockTranslation"});

  const std::vector<HkxClassSchema> schemas{incomplete_bone};
  const HkxConversionMap map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "synthetic missing-member schema", schemas);

  EXPECT_FALSE(map.identity.contains("hkaBone"));
  EXPECT_FALSE(map.rules.contains("hkaBone"));

  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{1, "hkaBone", {{"name", str_val("Root")}}};

  HkxConversionResult result;
  EXPECT_EQ(fo4::hkx::convert_document(doc, map, result), HkxConvertStatus::Refused);
  EXPECT_TRUE(result.document.objects.empty());
}

TEST(HkxVersionConvert, DeriveConversionMapRejectsEmptyMemberTypes) {
  HkxClassSchema untyped_bone;
  untyped_bone.name = "hkaBone";
  untyped_bone.members = {{"name", "", 0}, {"lockTranslation", "", 8}};

  const auto plan = fo4::hkx::plan_class_migration(untyped_bone);
  ASSERT_TRUE(plan.layout_found);
  EXPECT_TRUE(plan.exact_members.empty());
  EXPECT_EQ(plan.type_changed_members, (std::vector<std::string>{"lockTranslation", "name"}));

  const std::vector<HkxClassSchema> schemas{untyped_bone};
  const HkxConversionMap map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "synthetic untyped schema", schemas);
  EXPECT_FALSE(map.identity.contains("hkaBone"));
  EXPECT_FALSE(map.rules.contains("hkaBone"));

  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{1, "hkaBone", {{"name", int_val(7)}, {"lockTranslation", bool_val(false)}}};

  HkxConversionResult result;
  EXPECT_EQ(fo4::hkx::convert_document(doc, map, result), HkxConvertStatus::Refused);
  EXPECT_TRUE(result.document.objects.empty());
}

TEST(HkxVersionConvert, DeriveConversionMapChecksEmbeddedArrayStructCompatibility) {
  HkxClassSchema skeleton;
  skeleton.name = "hkaSkeleton";
  skeleton.members = {
      {"name", "stringptr", 16},
      {"parentIndices", "array of int16", 24},
      {"bones", "array of struct", 40},
      {"referencePose", "array of qstransform", 56},
      {"referenceFloats", "array of real", 72},
      {"floatSlots", "array of stringptr", 88},
      {"localFrames", "array of struct", 104},
      {"partitions", "array of struct", 120},
  };
  HkxClassSchema local_frame{"hkaSkeletonLocalFrameOnBone",
                             0,
                             0,
                             {{"localFrame", "pointer of struct", 0}, {"boneIndex", "int16", 8}}};
  HkxClassSchema partition{
      "hkaSkeletonPartition", 0, 0, {{"name", "stringptr", 0}, {"startBoneIndex", "int16", 8}, {"numBones", "int16", 10}}};
  HkxClassSchema incomplete_bone{"hkaBone", 0, 0, {{"name", "stringptr", 0}}};
  HkxClassSchema valid_bone{"hkaBone", 0, 0, {{"name", "stringptr", 0}, {"lockTranslation", "bool", 8}}};

  const std::vector<HkxClassSchema> bad_schemas{skeleton, local_frame, partition, incomplete_bone};
  const HkxConversionMap bad_map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "incompatible embedded array struct", bad_schemas);
  EXPECT_FALSE(bad_map.identity.contains("hkaSkeleton"));
  EXPECT_FALSE(bad_map.rules.contains("hkaSkeleton"));

  HkxSemanticDocument doc;
  doc.root = 1;
  doc.objects[1] = HkxSemanticObject{1, "hkaSkeleton", {{"name", str_val("Rig")}}};
  HkxConversionResult refused;
  EXPECT_EQ(fo4::hkx::convert_document(doc, bad_map, refused), HkxConvertStatus::Refused);

  const std::vector<HkxClassSchema> good_schemas{skeleton, local_frame, partition, valid_bone};
  const HkxConversionMap good_map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "compatible embedded array struct", good_schemas);
  EXPECT_TRUE(good_map.identity.contains("hkaSkeleton"));
  HkxConversionResult ok;
  EXPECT_EQ(fo4::hkx::convert_document(doc, good_map, ok), HkxConvertStatus::Ok);
}

TEST(HkxVersionConvert, DeriveConversionMapChecksDirectEmbeddedStructCompatibility) {
  HkxClassSchema control_data{
      "hkbAiControlControlData", 0, 0, {{"blendable", "struct", 0}, {"nonBlendable", "struct", 8}}};
  HkxClassSchema non_blendable{"hkbAiControlControlDataNonBlendable", 0, 0, {{"canControl", "bool", 0}}};
  HkxClassSchema incomplete_blendable{"hkbAiControlControlDataBlendable", 0, 0, {{"desiredSpeed", "real", 0}}};
  HkxClassSchema dropped_blendable{
      "hkbAiControlControlDataBlendable",
      0,
      0,
      {{"desiredSpeed", "real", 0}, {"maximumSpeed", "real", 4}, {"extra2015", "int32", 8}}};
  HkxClassSchema valid_blendable{
      "hkbAiControlControlDataBlendable", 0, 0, {{"desiredSpeed", "real", 0}, {"maximumSpeed", "real", 4}}};

  const std::vector<HkxClassSchema> missing_field{control_data, non_blendable, incomplete_blendable};
  const HkxConversionMap missing_map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "incomplete direct struct", missing_field);
  EXPECT_FALSE(missing_map.identity.contains("hkbAiControlControlData"));
  EXPECT_FALSE(missing_map.rules.contains("hkbAiControlControlData"));

  const std::vector<HkxClassSchema> non_identity_dep{control_data, non_blendable, dropped_blendable};
  const HkxConversionMap non_identity_map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "non-identity direct struct", non_identity_dep);
  EXPECT_FALSE(non_identity_map.identity.contains("hkbAiControlControlData"));
  EXPECT_FALSE(non_identity_map.rules.contains("hkbAiControlControlData"));

  const std::vector<HkxClassSchema> valid_all{control_data, non_blendable, valid_blendable};
  const HkxConversionMap valid_map =
      fo4::hkx::derive_conversion_map("20150100", "hk_2014.1.0-r1", "compatible direct struct", valid_all);
  EXPECT_TRUE(valid_map.identity.contains("hkbAiControlControlData"));
}

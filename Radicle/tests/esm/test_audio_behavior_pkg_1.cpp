#include "esm_test_helpers.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "esm_record_schema_fixture.hpp"
#include "quest_plugin_fixture.hpp"
#include <filesystem>

namespace sec_test_package_tree {
namespace {
using namespace fo4;
using Status = fo4::env::PackageTreeMutationStatus;
namespace fixture = fo4::test::packtree;
Plugin read_fixture() { return read_plugin(fixture::plugin(), "Pack.esp"); }
FormKey key(std::uint32_t local) { return FormKey{PluginKey::from_filename("Pack.esp"), LocalFormId{local}}; }
std::vector<std::pair<std::string, std::vector<std::byte>>> subs_of(const Plugin& plugin, std::uint32_t local) {
  std::vector<std::pair<std::string, std::vector<std::byte>>> out;
  const auto* record = find_record(plugin, key(local));
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.emplace_back(sub.signature.to_string(), sub.data);
  return out;
}
std::vector<std::uint8_t> leaf_input_ids(const Record& record, const env::PackageProcedureNode& node) {
  std::vector<std::uint8_t> ids;
  for (std::size_t at = node.opaque_begin; at < node.opaque_end; ++at) {
    const auto& sub = record.subrecords[at];
    if (sub.signature == Signature::from_string("PKC2") && sub.data.size() == 1) { ids.push_back(std::to_integer<std::uint8_t>(sub.data[0])); }
  }
  return ids;
}
std::uint32_t pkcu_input_count(const Plugin& plugin, std::uint32_t local) {
  const auto* record = find_record(plugin, key(local));
  if (record == nullptr) return 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("PKCU") && sub.data.size() == 12) {
      std::uint32_t value = 0;
      std::memcpy(&value, sub.data.data(), 4);
      return value;
    }
  }
  return 0;
}
const std::vector<std::byte>* subrecord_data(const Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature == Signature::from_string(signature)) return &sub.data; }
  return nullptr;
}
std::uint32_t word_at(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
std::vector<std::string> signatures_of(const Record& record) {
  std::vector<std::string> out;
  for (const auto& sub : record.subrecords) out.push_back(sub.signature.to_string());
  return out;
}
env::TravelPackageOptions travel(env::PackageLocationType type, std::optional<FormKey> form = std::nullopt) {
  env::TravelPackageOptions options;
  options.location_type = type;
  options.location_form = form;
  return options;
}
}  // namespace
TEST(PackageTree, AddsLeafNodesAndRebuildsEveryBranchCount) {
  auto plugin = read_fixture();
  const auto before = env::decode_package_procedure(*find_record(plugin, key(0x800)));
  ASSERT_TRUE(before.decoded);
  ASSERT_EQ(before.nodes.size(), 4u);
  ASSERT_EQ(before.nodes[1].child_count, 2u);
  const auto original = subs_of(plugin, 0x800);
  std::size_t added = 99;
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 1, "Activate", &added), Status::updated);
  auto nested = env::decode_package_procedure(*find_record(plugin, key(0x800)));
  ASSERT_TRUE(nested.decoded);
  ASSERT_EQ(nested.nodes.size(), 5u);
  EXPECT_EQ(nested.nodes[1].child_count, 3u);
  EXPECT_EQ(nested.nodes[1].children.size(), 3u);
  ASSERT_LT(added, nested.nodes.size());
  EXPECT_EQ(nested.nodes[added].name, "Activate");
  std::size_t root_added = 99;
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 0, "Wander", &root_added), Status::updated);
  auto rooted = env::decode_package_procedure(*find_record(plugin, key(0x800)));
  ASSERT_TRUE(rooted.decoded);
  ASSERT_EQ(rooted.nodes.size(), 6u);
  EXPECT_EQ(rooted.nodes[0].child_count, 2u);
  EXPECT_EQ(rooted.nodes[root_added].name, "Wander");
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), root_added), Status::updated);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), added), Status::updated);
  EXPECT_EQ(subs_of(plugin, 0x800), original);
  const auto reloaded = read_plugin(write_plugin(plugin), "Pack.esp");
  EXPECT_EQ(subs_of(reloaded, 0x800), original);
}
TEST(PackageTree, AddsAnEmptyBranchAndRemovesItAgain) {
  auto plugin = read_fixture();
  const auto original = subs_of(plugin, 0x800);
  for (const std::string_view branch : {"Sequence", "Stacked", "Simultaneous", "Random", "RandomPercent"}) {
    std::size_t added = 99;
    EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 1, branch, &added), Status::updated) << branch;
    const auto grown = env::decode_package_procedure(*find_record(plugin, key(0x800)));
    ASSERT_TRUE(grown.decoded) << branch;
    ASSERT_EQ(grown.nodes.size(), 5u) << branch;
    ASSERT_LT(added, grown.nodes.size());
    EXPECT_EQ(grown.nodes[added].kind, env::PackageProcedureKind::container) << branch;
    EXPECT_EQ(grown.nodes[added].name, branch);
    EXPECT_EQ(grown.nodes[added].child_count, 0u);
    EXPECT_EQ(grown.nodes[1].child_count, 3u);
    EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), added), Status::updated) << branch;
    EXPECT_EQ(subs_of(plugin, 0x800), original) << branch;
  }
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 1, "Procedure"), Status::unknown_procedure);
  EXPECT_EQ(subs_of(plugin, 0x800), original);
}
TEST(PackageTree, RemovesABranchTogetherWithEveryStepBelowIt) {
  auto plugin = read_fixture();
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), 1), Status::updated);
  const auto left = env::decode_package_procedure(*find_record(plugin, key(0x800)));
  ASSERT_TRUE(left.decoded);
  ASSERT_EQ(left.nodes.size(), 1u);
  EXPECT_EQ(left.nodes[0].child_count, 0u);
  const auto reloaded = read_plugin(write_plugin(plugin), "Pack.esp");
  EXPECT_TRUE(env::decode_package_procedure(*find_record(reloaded, key(0x800))).decoded);
}
TEST(PackageTree, RemovingABranchDropsTheInputsOnlyItsStepsUsed) {
  auto plugin = read_fixture();
  const auto original = subs_of(plugin, 0x800);
  std::size_t branch = 99;
  ASSERT_EQ(env::add_package_procedure_node(plugin, key(0x800), 0, "Sequence", &branch), Status::updated);
  std::size_t inner = 99;
  ASSERT_EQ(env::add_package_procedure_node(plugin, key(0x800), branch, "Travel", &inner), Status::updated);
  ASSERT_EQ(pkcu_input_count(plugin, 0x800), 8u);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), branch), Status::updated);
  EXPECT_EQ(pkcu_input_count(plugin, 0x800), 0u);
  EXPECT_EQ(subs_of(plugin, 0x800), original);
}
TEST(PackageTree, AddsDefaultInputsForAProcedureAndRemovalRestoresTheBytes) {
  auto plugin = read_fixture();
  const auto original = subs_of(plugin, 0x800);
  std::size_t added = 99;
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 1, "Travel", &added), Status::updated);
  const auto* record = find_record(plugin, key(0x800));
  ASSERT_NE(record, nullptr);
  const auto grown = env::decode_package_procedure(*record);
  ASSERT_TRUE(grown.decoded);
  ASSERT_EQ(grown.nodes.size(), 5u);
  ASSERT_LT(added, grown.nodes.size());
  EXPECT_EQ(grown.nodes[added].name, "Travel");
  ASSERT_EQ(grown.inputs.size(), 8u);
  ASSERT_EQ(pkcu_input_count(plugin, 0x800), 8u);
  const auto payload_ids = leaf_input_ids(*record, grown.nodes[added]);
  ASSERT_EQ(payload_ids.size(), 8u);
  for (std::size_t slot = 0; slot < payload_ids.size(); ++slot) { EXPECT_EQ(payload_ids[slot], grown.inputs[slot].index); }
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), added), Status::updated);
  EXPECT_EQ(pkcu_input_count(plugin, 0x800), 0u);
  EXPECT_EQ(subs_of(plugin, 0x800), original);
  const auto reloaded = read_plugin(write_plugin(plugin), "Pack.esp");
  EXPECT_EQ(subs_of(reloaded, 0x800), original);
}
TEST(PackageTree, RemovesALeafAndDropsTheInputsOnlyItUsedThenReindexes) {
  auto plugin = read_fixture();
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x805), 1), Status::updated);
  const auto* record = find_record(plugin, key(0x805));
  ASSERT_NE(record, nullptr);
  const auto decoded = env::decode_package_procedure(*record);
  ASSERT_TRUE(decoded.decoded);
  ASSERT_EQ(decoded.nodes.size(), 2u);
  EXPECT_EQ(decoded.nodes[1].name, "Wander");
  EXPECT_EQ(pkcu_input_count(plugin, 0x805), 1u);
  ASSERT_EQ(decoded.inputs.size(), 1u);
  EXPECT_EQ(decoded.inputs[0].index, 0);
  ASSERT_TRUE(decoded.next_input_id);
  EXPECT_EQ(*decoded.next_input_id, 1);
  const auto kept_ids = leaf_input_ids(*record, decoded.nodes[1]);
  ASSERT_EQ(kept_ids.size(), 1u);
  EXPECT_EQ(kept_ids[0], 0);
  const auto reloaded = read_plugin(write_plugin(plugin), "Pack.esp");
  EXPECT_TRUE(env::decode_package_procedure(*find_record(reloaded, key(0x805))).decoded);
}
TEST(PackageTree, KeepsAnInputThatAnotherLeafStillReferences) {
  auto plugin = read_fixture();
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x804), 1), Status::updated);
  const auto* record = find_record(plugin, key(0x804));
  ASSERT_NE(record, nullptr);
  const auto decoded = env::decode_package_procedure(*record);
  ASSERT_TRUE(decoded.decoded);
  ASSERT_EQ(decoded.nodes.size(), 2u);
  ASSERT_EQ(decoded.inputs.size(), 2u);
  EXPECT_EQ(decoded.inputs[0].index, 1);
  EXPECT_EQ(decoded.inputs[1].index, 3);
  EXPECT_EQ(pkcu_input_count(plugin, 0x804), 2u);
  const auto kept_ids = leaf_input_ids(*record, decoded.nodes[1]);
  ASSERT_EQ(kept_ids.size(), 2u);
  EXPECT_EQ(kept_ids[0], 3);
  EXPECT_EQ(kept_ids[1], 1);
}
TEST(PackageTree, RefusesOnlyWhenSomethingElseRefersOrThePayloadIsUnknown) {
  auto plugin = read_fixture();
  const auto original = write_plugin(plugin);
  std::size_t out = 99;
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 2, "Activate", &out), Status::not_a_container);
  EXPECT_EQ(out, 0u);
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 0, "Fly", &out), Status::unknown_procedure);
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x800), 9, "Activate", &out), Status::index_out_of_range);
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x802), 0, "Activate", &out), Status::not_a_package);
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x803), 0, "Activate", &out), Status::undecodable);
  EXPECT_EQ(env::add_package_procedure_node(plugin, key(0x807), 0, "Travel", &out), Status::templated_package);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), 0), Status::root_node);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), 9), Status::index_out_of_range);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x801), 2), Status::leaf_payload_undetermined);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x806), 1), Status::reference_orphaned);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x808), 1), Status::input_id_conflict);
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x802), 0), Status::not_a_package);
  EXPECT_EQ(write_plugin(plugin), original);
}
TEST(PackageTree, RemovesALeafAndKeepsTheRestOfTheTreeStable) {
  auto plugin = read_fixture();
  EXPECT_EQ(env::remove_package_procedure_node(plugin, key(0x800), 3), Status::updated);
  const auto decoded = env::decode_package_procedure(*find_record(plugin, key(0x800)));
  ASSERT_TRUE(decoded.decoded);
  ASSERT_EQ(decoded.nodes.size(), 3u);
  EXPECT_EQ(decoded.nodes[1].child_count, 1u);
  EXPECT_EQ(decoded.nodes[2].name, "Activate");
  const auto reloaded = read_plugin(write_plugin(plugin), "Pack.esp");
  EXPECT_TRUE(env::decode_package_procedure(*find_record(reloaded, key(0x800))).decoded);
}
TEST(PackageTree, CreatesATravelPackageThatDecodesWithFourInputsAndOneTravelLeaf) {
  auto plugin = read_fixture();
  const auto created = env::create_travel_package(plugin, "TravelTest", travel(env::PackageLocationType::near_reference, key(0x800)));
  ASSERT_EQ(created.status, env::TravelPackageStatus::created);
  const auto* record = find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  const auto tree = env::decode_package_procedure(*record);
  ASSERT_TRUE(tree.decoded);
  ASSERT_EQ(tree.inputs.size(), 4u);
  EXPECT_EQ(tree.inputs[0].index, 1);
  EXPECT_EQ(tree.inputs[1].index, 3);
  EXPECT_EQ(tree.inputs[2].index, 5);
  EXPECT_EQ(tree.inputs[3].index, 7);
  ASSERT_EQ(tree.nodes.size(), 2u);
  EXPECT_EQ(tree.nodes[0].name, "Sequence");
  EXPECT_EQ(tree.nodes[0].kind, env::PackageProcedureKind::container);
  EXPECT_EQ(tree.nodes[1].name, "Travel");
  EXPECT_EQ(tree.nodes[1].kind, env::PackageProcedureKind::leaf);
  EXPECT_EQ(leaf_input_ids(*record, tree.nodes[1]), (std::vector<std::uint8_t>{1, 0xFF, 3, 5, 7, 0xFF, 0xFF, 0xFF}));
  const auto* pkcu = subrecord_data(*record, "PKCU");
  ASSERT_NE(pkcu, nullptr);
  ASSERT_EQ(pkcu->size(), 12u);
  EXPECT_EQ(word_at(*pkcu, 0), 4u);
  EXPECT_EQ(word_at(*pkcu, 4), 0u);
  EXPECT_EQ(word_at(*pkcu, 8), 1u);
  const auto* xnam = subrecord_data(*record, "XNAM");
  ASSERT_NE(xnam, nullptr);
  EXPECT_EQ(*xnam, std::vector<std::byte>{std::byte{8}});
  const auto* pldt = subrecord_data(*record, "PLDT");
  ASSERT_NE(pldt, nullptr);
  ASSERT_EQ(pldt->size(), 16u);
  EXPECT_EQ(word_at(*pldt, 0), 0u);
  EXPECT_EQ(word_at(*pldt, 4), encode_plugin_form_id(key(0x800), plugin_form_id_context(plugin)).value());
}
TEST(PackageTree, CreatesATravelPackageWithTheVanillaSubrecordOrderAndRereadsByteIdentically) {
  auto plugin = read_fixture();
  const auto created = env::create_travel_package(plugin, "TravelTest", travel(env::PackageLocationType::near_self));
  ASSERT_EQ(created.status, env::TravelPackageStatus::created);
  const std::vector<std::string> vanilla_order = {
      "EDID", "PKDT", "PSDT", "PKCU", "ANAM", "PLDT", "ANAM", "CNAM", "ANAM", "CNAM", "ANAM", "CNAM",
      "UNAM", "UNAM", "UNAM", "UNAM", "XNAM", "ANAM", "CITC", "PRCB", "ANAM", "CITC", "PNAM", "FNAM",
      "PKC2", "PKC2", "PKC2", "PKC2", "PKC2", "PKC2", "PKC2", "PKC2",
      "UNAM", "BNAM", "PNAM", "UNAM", "BNAM", "PNAM", "UNAM", "BNAM", "PNAM", "UNAM", "BNAM", "PNAM",
      "POBA", "INAM", "PDTO", "POEA", "INAM", "PDTO", "POCA", "INAM", "PDTO"};
  const auto* record = find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures_of(*record), vanilla_order);
  const auto bytes = write_plugin(plugin);
  const auto reread = read_plugin(bytes, "Pack.esp");
  EXPECT_EQ(write_plugin(reread), bytes);
  const auto* reloaded = find_record(reread, created.key);
  ASSERT_NE(reloaded, nullptr);
  EXPECT_EQ(signatures_of(*reloaded), vanilla_order);
}
TEST(PackageTree, TravelNonDefaultOptionsDetectSwappedFlagsWrongSpeedAndIgnoredRadius) {
  auto plugin = read_fixture();
  auto options = travel(env::PackageLocationType::in_cell, key(0x800));
  options.radius = 300;
  options.preferred_speed = 0;
  options.prefer_preferred_path = true;
  options.use_soft_radius = false;
  options.ignore_marker_orientation = true;
  const auto created = env::create_travel_package(plugin, "TravelOptions", options);
  ASSERT_EQ(created.status, env::TravelPackageStatus::created);
  const auto* record = find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  const auto* pkdt = subrecord_data(*record, "PKDT");
  ASSERT_NE(pkdt, nullptr);
  ASSERT_EQ(pkdt->size(), 12u);
  EXPECT_EQ(std::to_integer<std::uint8_t>((*pkdt)[6]), 0u);
  std::vector<std::uint8_t> flag_bytes;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("CNAM") && sub.data.size() == 1) { flag_bytes.push_back(std::to_integer<std::uint8_t>(sub.data[0])); }
  }
  EXPECT_EQ(flag_bytes, (std::vector<std::uint8_t>{1, 0, 1}));
  const auto* pldt = subrecord_data(*record, "PLDT");
  ASSERT_NE(pldt, nullptr);
  ASSERT_EQ(pldt->size(), 16u);
  EXPECT_EQ(word_at(*pldt, 0), 1u);
  EXPECT_EQ(word_at(*pldt, 8), 300u);
}
TEST(PackageTree, RefusesABadTravelPayloadWithoutTouchingThePlugin) {
  auto plugin = read_fixture();
  const auto original = write_plugin(plugin);
  EXPECT_EQ(env::create_travel_package(plugin, std::string_view("Tra\0vel", 7), travel(env::PackageLocationType::near_self)).status,
            env::TravelPackageStatus::invalid_editor_id);
  EXPECT_EQ(env::create_travel_package(plugin, "", travel(env::PackageLocationType::near_self)).status, env::TravelPackageStatus::invalid_editor_id);
  EXPECT_EQ(env::create_travel_package(plugin, "Travel", travel(env::PackageLocationType::near_reference,
                                              FormKey{PluginKey::from_filename("Missing.esp"), LocalFormId{0x800}})) .status,
            env::TravelPackageStatus::form_unresolvable);
  EXPECT_EQ(env::create_travel_package(plugin, "Travel", travel(env::PackageLocationType::near_reference)).status,
            env::TravelPackageStatus::location_form_missing);
  EXPECT_EQ(env::create_travel_package(plugin, "Travel", travel(env::PackageLocationType::near_self, key(0x800))).status,
            env::TravelPackageStatus::location_form_unexpected);
  auto fast = travel(env::PackageLocationType::near_self);
  fast.preferred_speed = 4;
  EXPECT_EQ(env::create_travel_package(plugin, "Travel", fast).status, env::TravelPackageStatus::speed_invalid);
  EXPECT_EQ(write_plugin(plugin), original);
}
TEST(PackageTree, DecodesFullExecutableSemanticsBindingsTypedInputsConditionsAndTemplateInheritance) {
  using namespace fo4::test;
  ByteWriter out;
  fixture::header(out);
  const auto pack_group = begin_group(out, "PACK", 0);
  const auto tmpl = begin_record(out, "PACK", 0, 0x810);
  {
    ByteWriter pkdt;
    pkdt.u32(0);
    pkdt.u8(0x13);
    pkdt.u8(0);
    pkdt.u8(1);
    pkdt.u8(0);
    pkdt.u16(0);
    pkdt.u16(0);
    write_subrecord(out, "PKDT", pkdt.bytes);
  }
  {
    ByteWriter pkcu;
    pkcu.u32(5);
    pkcu.u32(0);
    pkcu.u32(2);
    write_subrecord(out, "PKCU", pkcu.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Location"));
  {
    ByteWriter pldt;
    pldt.u32(0);
    pldt.u32(0x820);
    pldt.u32(128);
    pldt.u32(0);
    write_subrecord(out, "PLDT", pldt.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("SingleRef"));
  {
    ByteWriter ptda;
    ptda.u32(0);
    ptda.u32(0x821);
    ptda.u32(1);
    write_subrecord(out, "PTDA", ptda.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Bool"));
  write_subrecord(out, "CNAM", fixture::u8(1));
  write_subrecord(out, "ANAM", fixture::z("Float"));
  {
    ByteWriter cnam;
    cnam.f32(3.5f);
    write_subrecord(out, "CNAM", cnam.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Topic"));
  {
    ByteWriter pdto;
    pdto.u8(1);
    pdto.u8(0);
    pdto.u8(0);
    pdto.u8(0);
    pdto.u8('H');
    pdto.u8('E');
    pdto.u8('L');
    pdto.u8('O');
    write_subrecord(out, "PDTO", pdto.bytes);
  }
  fixture::unam(out, 1);
  fixture::unam(out, 3);
  fixture::unam(out, 5);
  fixture::unam(out, 7);
  fixture::unam(out, 9);
  fixture::xnam(out, 10);
  write_subrecord(out, "ANAM", fixture::z("Sequence"));
  write_subrecord(out, "CITC", fixture::d(1));
  {
    ByteWriter ctda;
    ctda.u8(0x21);
    ctda.u8(0);
    ctda.u8(0);
    ctda.u8(0);
    ctda.f32(1.0f);
    ctda.u16(36);
    ctda.u16(0);
    ctda.u32(0x822);
    ctda.u32(0);
    ctda.u32(0);
    ctda.u32(0);
    ctda.u32(0xFFFFFFFFu);
    write_subrecord(out, "CTDA", ctda.bytes);
    write_subrecord(out, "CIS1", fixture::z("BranchParam1"));
  }
  {
    ByteWriter prcb;
    prcb.u32(2);
    prcb.u32(0x03);
    write_subrecord(out, "PRCB", prcb.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Simultaneous"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 1);
  write_subrecord(out, "ANAM", fixture::z("Procedure"));
  write_subrecord(out, "CITC", fixture::d(1));
  {
    ByteWriter ctda;
    ctda.u8(0x00);
    ctda.u8(0);
    ctda.u8(0);
    ctda.u8(0);
    ctda.f32(2.0f);
    ctda.u16(47);
    ctda.u16(0);
    ctda.u32(0);
    ctda.u32(0);
    ctda.u32(1);
    ctda.u32(0);
    ctda.u32(0xFFFFFFFFu);
    write_subrecord(out, "CTDA", ctda.bytes);
    write_subrecord(out, "CIS2", fixture::z("LeafParam2"));
  }
  write_subrecord(out, "PNAM", fixture::z("Travel"));
  write_subrecord(out, "FNAM", fixture::d(1));
  write_subrecord(out, "PKC2", fixture::u8(1));
  write_subrecord(out, "PKC2", fixture::u8(0xFF));
  write_subrecord(out, "PKC2", fixture::u8(5));
  {
    ByteWriter pfo2;
    pfo2.u32(0x00000010);
    pfo2.u32(0x00000020);
    pfo2.u16(0x0004);
    pfo2.u16(0x0008);
    pfo2.u8(2);
    pfo2.u8(0);
    pfo2.u8(0);
    pfo2.u8(0);
    write_subrecord(out, "PFO2", pfo2.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Stacked"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 1);
  write_subrecord(out, "ANAM", fixture::z("Procedure"));
  write_subrecord(out, "CITC", fixture::d(0));
  write_subrecord(out, "PNAM", fixture::z("UseItemAt"));
  write_subrecord(out, "FNAM", fixture::d(1));
  write_subrecord(out, "PKC2", fixture::u8(1));
  write_subrecord(out, "PKC2", fixture::u8(3));
  write_subrecord(out, "PKC2", fixture::u8(7));
  write_subrecord(out, "UNAM", fixture::u8(1));
  write_subrecord(out, "BNAM", fixture::z("Place to Travel"));
  write_subrecord(out, "PNAM", fixture::d(1));
  write_subrecord(out, "UNAM", fixture::u8(3));
  write_subrecord(out, "BNAM", fixture::z("Item Target"));
  write_subrecord(out, "PNAM", fixture::d(1));
  write_subrecord(out, "UNAM", fixture::u8(5));
  write_subrecord(out, "BNAM", fixture::z("Prefer Path"));
  write_subrecord(out, "PNAM", fixture::d(1));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, tmpl);
  const auto instance = begin_record(out, "PACK", 0, 0x811);
  {
    ByteWriter pkdt;
    pkdt.u32(0);
    pkdt.u8(0x12);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u16(0);
    pkdt.u16(0);
    write_subrecord(out, "PKDT", pkdt.bytes);
  }
  {
    ByteWriter pkcu;
    pkcu.u32(1);
    pkcu.u32(0x810);
    pkcu.u32(2);
    write_subrecord(out, "PKCU", pkcu.bytes);
  }
  write_subrecord(out, "ANAM", fixture::z("Location"));
  {
    ByteWriter pldt;
    pldt.u32(0);
    pldt.u32(0x825);
    pldt.u32(64);
    pldt.u32(0);
    write_subrecord(out, "PLDT", pldt.bytes);
  }
  fixture::unam(out, 1);
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, instance);
  end_group(out, pack_group);
  std::vector<Plugin> plugins;
  plugins.push_back(read_plugin(out.bytes, "Pack.esp"));
  const auto loaded_env = env::Environment::from_plugins(std::move(plugins));
  const auto* tmpl_ref = loaded_env.winner(key(0x810));
  ASSERT_NE(tmpl_ref, nullptr);
  const auto decoded = env::decode_package_procedure(loaded_env, *tmpl_ref);
  ASSERT_TRUE(decoded.decoded);
  EXPECT_EQ(decoded.version, 2u);
  EXPECT_FALSE(decoded.template_package.has_value());
  EXPECT_FALSE(decoded.resolved_from_template);
  ASSERT_EQ(decoded.inputs.size(), 5u);
  EXPECT_EQ(decoded.inputs[0].display_name, "Place to Travel");
  EXPECT_EQ(decoded.inputs[0].input_flags, 1u);
  ASSERT_TRUE(decoded.inputs[0].location.has_value());
  EXPECT_EQ(decoded.inputs[0].location->type, 0);
  EXPECT_EQ(decoded.inputs[0].location->radius, 128);
  EXPECT_EQ(decoded.inputs[0].location->form, key(0x820));
  EXPECT_EQ(decoded.inputs[1].display_name, "Item Target");
  ASSERT_TRUE(decoded.inputs[1].target.has_value());
  EXPECT_EQ(decoded.inputs[1].target->type, 0);
  EXPECT_EQ(decoded.inputs[1].target->count_or_distance, 1);
  EXPECT_EQ(decoded.inputs[1].target->form, key(0x821));
  EXPECT_EQ(decoded.inputs[2].display_name, "Prefer Path");
  EXPECT_TRUE(decoded.inputs[2].boolean);
  EXPECT_FLOAT_EQ(decoded.inputs[3].real, 3.5f);
  ASSERT_TRUE(decoded.inputs[4].topic.has_value());
  EXPECT_EQ(decoded.inputs[4].topic->type, 1u);
  EXPECT_EQ(decoded.inputs[4].topic->subtype, "HELO");
  ASSERT_EQ(decoded.nodes.size(), 5u);
  EXPECT_EQ(decoded.nodes[0].branch_type, env::PackageBranchType::sequence);
  EXPECT_EQ(decoded.nodes[0].flags, 3u);
  ASSERT_EQ(decoded.nodes[0].conditions.size(), 1u);
  EXPECT_EQ(decoded.nodes[0].conditions[0].function, 36u);
  EXPECT_EQ(decoded.nodes[0].conditions[0].parameter1_string, "BranchParam1");
  EXPECT_EQ(decoded.nodes[1].branch_type, env::PackageBranchType::simultaneous);
  EXPECT_EQ(decoded.nodes[2].branch_type, env::PackageBranchType::procedure);
  EXPECT_EQ(decoded.nodes[2].name, "Travel");
  EXPECT_EQ(decoded.nodes[2].leaf_flags, 1u);
  EXPECT_EQ(decoded.nodes[2].input_bindings, (std::vector<std::uint8_t>{1, 0xFF, 5}));
  ASSERT_TRUE(decoded.nodes[2].flag_override.has_value());
  EXPECT_EQ(decoded.nodes[2].flag_override->set_flags, 0x10u);
  EXPECT_EQ(decoded.nodes[2].flag_override->clear_flags, 0x20u);
  EXPECT_EQ(decoded.nodes[2].flag_override->set_interrupt_flags, 4u);
  EXPECT_EQ(decoded.nodes[2].flag_override->clear_interrupt_flags, 8u);
  EXPECT_EQ(decoded.nodes[2].flag_override->preferred_speed, 2u);
  ASSERT_EQ(decoded.nodes[2].conditions.size(), 1u);
  EXPECT_EQ(decoded.nodes[2].conditions[0].function, 47u);
  EXPECT_EQ(decoded.nodes[2].conditions[0].parameter2_string, "LeafParam2");
  EXPECT_EQ(decoded.nodes[3].branch_type, env::PackageBranchType::stacked);
  EXPECT_EQ(decoded.nodes[4].name, "UseItemAt");
  EXPECT_EQ(decoded.nodes[4].leaf_flags, 1u);
  EXPECT_EQ(decoded.nodes[4].input_bindings, (std::vector<std::uint8_t>{1, 3, 7}));
  const auto* inst_ref = loaded_env.winner(key(0x811));
  ASSERT_NE(inst_ref, nullptr);
  const auto resolved = env::resolve_package_procedure(loaded_env, *inst_ref);
  ASSERT_TRUE(resolved.decoded);
  EXPECT_TRUE(resolved.resolved_from_template);
  EXPECT_EQ(resolved.template_package, key(0x810));
  ASSERT_EQ(resolved.nodes.size(), 5u);
  EXPECT_EQ(resolved.nodes[4].name, "UseItemAt");
  ASSERT_EQ(resolved.inputs.size(), 5u);
  EXPECT_FALSE(resolved.inputs[0].from_template);
  EXPECT_GT(resolved.inputs[0].subrecord_end, resolved.inputs[0].subrecord_begin);
  EXPECT_EQ(resolved.inputs[0].display_name, "Place to Travel");
  ASSERT_TRUE(resolved.inputs[0].location.has_value());
  EXPECT_EQ(resolved.inputs[0].location->form, key(0x825));
  EXPECT_EQ(resolved.inputs[0].location->radius, 64);
  EXPECT_TRUE(resolved.inputs[1].from_template);
  EXPECT_EQ(resolved.inputs[1].subrecord_begin, 0u);
  EXPECT_EQ(resolved.inputs[1].subrecord_end, 0u);
  EXPECT_EQ(resolved.inputs[1].value_index, 0u);
  ASSERT_TRUE(resolved.inputs[1].target.has_value());
  EXPECT_EQ(resolved.inputs[1].target->form, key(0x821));
  EXPECT_EQ(resolved.inputs[1].target->subrecord_index, 0u);
  EXPECT_EQ(resolved.nodes[2].opaque_begin, 0u);
  EXPECT_EQ(resolved.nodes[2].opaque_end, 0u);
}
TEST(PackageTree, RejectsHugeConditionCountAndTruncatedFlagOverridesWithoutThrowing) {
  using namespace fo4::test;
  ByteWriter out;
  fixture::header(out);
  const auto pack_group = begin_group(out, "PACK", 0);
  const auto huge_citc = begin_record(out, "PACK", 0, 0x830);
  fixture::pku(out, 0);
  write_subrecord(out, "ANAM", fixture::z("Procedure"));
  write_subrecord(out, "CITC", fixture::d(0xFFFFFFFFu));
  write_subrecord(out, "PNAM", fixture::z("Travel"));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, huge_citc);
  const auto short_pfo2 = begin_record(out, "PACK", 0, 0x831);
  fixture::pku(out, 0);
  write_subrecord(out, "ANAM", fixture::z("Procedure"));
  write_subrecord(out, "CITC", fixture::d(0));
  write_subrecord(out, "PNAM", fixture::z("Travel"));
  write_subrecord(out, "PFO2", std::vector<std::byte>(8, std::byte{0}));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, short_pfo2);
  const auto short_pfor = begin_record(out, "PACK", 0, 0x832);
  fixture::pku(out, 0);
  write_subrecord(out, "ANAM", fixture::z("Sequence"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 1);
  fixture::leaf_without_payload(out, "Wait");
  write_subrecord(out, "PFOR", std::vector<std::byte>(8, std::byte{0}));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, short_pfor);
  end_group(out, pack_group);
  const auto plugin = read_plugin(out.bytes, "Pack.esp");
  EXPECT_FALSE(env::decode_package_procedure(*find_record(plugin, key(0x830))).decoded);
  EXPECT_FALSE(env::decode_package_procedure(*find_record(plugin, key(0x831))).decoded);
  EXPECT_FALSE(env::decode_package_procedure(*find_record(plugin, key(0x832))).decoded);
}
TEST(PackageTree, ResolvePackageProcedureRefusesInvalidTemplatesAndCycles) {
  using namespace fo4::test;
  const auto make_pkdt = [](std::uint8_t type) {
    ByteWriter pkdt;
    pkdt.u32(0);
    pkdt.u8(type);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u8(0);
    pkdt.u16(0);
    pkdt.u16(0);
    return pkdt.bytes;
  };
  const auto make_pkcu = [](std::uint32_t inputs, std::uint32_t tmpl, std::uint32_t version) {
    ByteWriter pkcu;
    pkcu.u32(inputs);
    pkcu.u32(tmpl);
    pkcu.u32(version);
    return pkcu.bytes;
  };
  ByteWriter out;
  fixture::header(out);
  const auto pack_group = begin_group(out, "PACK", 0);
  const auto valid_template = begin_record(out, "PACK", 0, 0x840);
  write_subrecord(out, "PKDT", make_pkdt(0x13));
  write_subrecord(out, "PKCU", make_pkcu(0, 0, 5));
  write_subrecord(out, "ANAM", fixture::z("Sequence"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 1);
  fixture::leaf_without_payload(out, "Travel");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, valid_template);
  const auto non_template = begin_record(out, "PACK", 0, 0x841);
  write_subrecord(out, "PKDT", make_pkdt(0x12));
  write_subrecord(out, "PKCU", make_pkcu(0, 0, 1));
  write_subrecord(out, "ANAM", fixture::z("Sequence"));
  write_subrecord(out, "CITC", fixture::d(0));
  fixture::prcb(out, 1);
  fixture::leaf_without_payload(out, "Wait");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, non_template);
  const auto missing_target = begin_record(out, "PACK", 0, 0x842);
  write_subrecord(out, "PKDT", make_pkdt(0x12));
  write_subrecord(out, "PKCU", make_pkcu(0, 0x899, 5));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, missing_target);
  const auto wrong_type_ref = begin_record(out, "PACK", 0, 0x843);
  write_subrecord(out, "PKDT", make_pkdt(0x12));
  write_subrecord(out, "PKCU", make_pkcu(0, 0x841, 5));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, wrong_type_ref);
  const auto stale_version = begin_record(out, "PACK", 0, 0x844);
  write_subrecord(out, "PKDT", make_pkdt(0x12));
  write_subrecord(out, "PKCU", make_pkcu(0, 0x840, 4));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, stale_version);
  const auto self_cycle = begin_record(out, "PACK", 0, 0x845);
  write_subrecord(out, "PKDT", make_pkdt(0x13));
  write_subrecord(out, "PKCU", make_pkcu(0, 0x845, 5));
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, self_cycle);
  end_group(out, pack_group);
  std::vector<Plugin> plugins;
  plugins.push_back(read_plugin(out.bytes, "Pack.esp"));
  const auto loaded_env = env::Environment::from_plugins(std::move(plugins));
  for (const std::uint32_t id : {0x842u, 0x843u, 0x844u, 0x845u}) {
    const auto* ref = loaded_env.winner(key(id));
    ASSERT_NE(ref, nullptr);
    const auto resolved = env::resolve_package_procedure(loaded_env, *ref);
    EXPECT_TRUE(resolved.decoded) << std::hex << id;
    EXPECT_FALSE(resolved.resolved_from_template) << std::hex << id;
    EXPECT_TRUE(resolved.nodes.empty()) << std::hex << id;
  }
}
}  // namespace sec_test_package_tree

namespace sec_test_package_kind_rows {
using fo4::test::esm::words;
using namespace object_base_fixture;
namespace {
const fo4::FormKey k_pack = fo4::FormKey::parse("000850:Patch.esp");
const fo4::Subrecord* only_sub(const fo4::Plugin& plugin, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, k_pack);
  return record == nullptr ? nullptr : object_base_fixture::find_subrecord(*record, fo4::Signature::from_string(signature));
}
}  // namespace
TEST(PackageKindRows, LocationAndTargetKindReadAndWriteLeaveTheRestOfTheStructAlone) {
  auto plugin = template_record_plugin( "PACK", 0x850,
      {{"EDID", zstr("RadiclePack")}, {"PLDT", words({3, 0xAABBCCDDu, 25, 2})}, {"PTDA", words({7, 0xA01u, 4})}});
  EXPECT_EQ(read_row(plugin, k_pack, "PACK\\LocationType", 0), "3");
  EXPECT_EQ(read_row(plugin, k_pack, "PACK\\TargetType", 0), "7");
  const auto location = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("PACK"), "PACK\\LocationType");
  const auto target = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("PACK"), "PACK\\TargetType");
  ASSERT_TRUE(location.has_value());
  ASSERT_TRUE(target.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, k_pack, *location, 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, k_pack, *target, 0, "2"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_NE(only_sub(reread, "PLDT"), nullptr);
  ASSERT_NE(only_sub(reread, "PTDA"), nullptr);
  EXPECT_EQ(only_sub(reread, "PLDT")->data, words({1, 0xAABBCCDDu, 25, 2}));
  EXPECT_EQ(only_sub(reread, "PTDA")->data, words({2, 0xA01u, 4}));
}
}  // namespace sec_test_package_kind_rows

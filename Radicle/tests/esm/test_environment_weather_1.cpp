#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/vmad.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <limits>

namespace sec_test_environment_ref_fields {
using fo4::test::esm::words; using fo4::test::esm::floats;
namespace {
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Node {
  bool group{false};
  std::string signature;
  std::uint32_t form_id{0};
  std::vector<Sub> subrecords;
  std::uint32_t label{0};
  std::int32_t group_type{0};
  std::vector<Node> children;
};
Node rec(std::string signature, std::uint32_t form_id, std::vector<Sub> subrecords = {}) {
  Node node;
  node.signature = std::move(signature);
  node.form_id = form_id;
  node.subrecords = std::move(subrecords);
  return node;
}
Node grp(std::uint32_t label, std::int32_t type, std::vector<Node> children) {
  Node node;
  node.group = true;
  node.label = label;
  node.group_type = type;
  node.children = std::move(children);
  return node;
}
Node top(std::string_view signature, std::vector<Node> children) {
  std::uint32_t label = 0;
  std::memcpy(&label, signature.data(), 4);
  return grp(label, 0, std::move(children));
}
std::vector<std::byte> id_then_float(std::uint32_t id, float value) {
  fo4::test::ByteWriter out;
  out.u32(id);
  out.f32(value);
  return out.bytes;
}
void write_node(fo4::test::ByteWriter& out, const Node& node) {
  if (node.group) {
    std::string label(4, '\0');
    std::memcpy(label.data(), &node.label, 4);
    const auto header = fo4::test::begin_group(out, label, node.group_type);
    for (const auto& child : node.children) write_node(out, child);
    fo4::test::end_group(out, header);
    return;
  }
  const auto header = fo4::test::begin_record(out, node.signature, 0, node.form_id);
  for (const auto& sub : node.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, header);
}
std::vector<std::byte> make_plugin(std::uint32_t flags, const std::vector<std::string>& masters, const std::vector<Node>& groups) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  for (const auto& group : groups) write_node(out, group);
  return out.bytes;
}
fo4::FormKey key(std::string_view plugin, std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename(plugin), fo4::LocalFormId{local}};
}
std::vector<std::byte> bytes(std::initializer_list<std::uint8_t> values) {
  std::vector<std::byte> out;
  for (const auto value : values) out.push_back(std::byte{value});
  return out;
}
std::vector<std::byte> make_master() {
  fo4::test::ByteWriter xtel;
  xtel.u32(0x823);
  for (float v : {1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.5f}) xtel.f32(v);
  xtel.u32(0x7);
  xtel.u32(0);
  fo4::test::ByteWriter xprm;
  for (float v : {10.0f, 20.0f, 30.0f, 0.1f, 0.2f, 0.3f, 0.0f}) xprm.f32(v);
  xprm.u32(1);
  std::vector<std::byte> xown = words({0x830, 0xAABBCCDD});
  auto crime = bytes({0x00, 0x11, 0x22, 0x33});
  xown.insert(xown.end(), crime.begin(), crime.end());
  auto xesp = words({0x823});
  auto esp_tail = bytes({0x01, 0x44, 0x55, 0x66});
  xesp.insert(xesp.end(), esp_tail.begin(), esp_tail.end());
  return make_plugin(0x1, {}, {top("FACT", {rec("FACT", 0x830)}), top("KYWD", {rec("KYWD", 0x812)}), top("LCTN", {rec("LCTN", 0x813)}),
                      top("LGTM", {rec("LGTM", 0x814)}), top("IMGS", {rec("IMGS", 0x815)}),
                      top("CELL", {grp(0, 2, {grp(0, 3, {rec("CELL", 0x820, {{"DATA", {std::byte{1}}}}), grp(0x820, 6, {grp(0x820, 9, {
                                                              rec("REFR", 0x821, {{"EDID", {std::byte{'A'}, std::byte{0}}}, {"NAME", words({0x823})},
                                                                   {"XPRM", xprm.bytes}, {"XTEL", xtel.bytes}, {"XAPD", {std::byte{1}}},
                                                                   {"XAPR", id_then_float(0x823, 0.25f)}, {"XAPR", id_then_float(0x822, 0.75f)}, {"XOWN", xown},
                                                                   {"XRNK", words({3})}, {"XESP", xesp}, {"XLKR", words({0x812, 0x823})},
                                                                   {"XLKR", words({0, 0x822})}, {"DATA", floats({0, 0, 0, 0, 0, 0})}}), rec("ACHR", 0x822,
                                                                  {{"NAME", words({0x823})}, {"ONAM", {}}, {"DATA", floats({0, 0, 0, 0, 0, 0})}}),
                                                              rec("REFR", 0x823, {{"NAME", words({0x823})}, {"DATA", floats({0, 0, 0, 0, 0, 0})}})})})})})})});
}
std::vector<std::byte> make_dlc() {
  return make_plugin(0x1, {"Master.esm"}, {top("FACT", {rec("FACT", 0x01000831)})});
}
class RefFieldsTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_ref_fields_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    paths_ = {write("Master.esm", make_master()), write("DLC.esm", make_dlc())};
    env_ = fo4::env::Environment::load(paths_);
    patch_ = fo4::make_empty_plugin("Patch.esp");
    for (const std::uint32_t form : {0x821u, 0x822u}) { fo4::forms::copy_placed_reference_as_override(patch_, env_.plugin(0), key("Master.esm", form)); }
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& data) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return path;
  }
  fo4::env::Environment reload(const fo4::Plugin& patch) {
    const auto patch_path = root_ / "Patch.esp";
    fo4::write_plugin_file(patch, patch_path);
    auto with_patch = paths_;
    with_patch.push_back(patch_path);
    return fo4::env::Environment::load(with_patch);
  }
  std::filesystem::path root_;
  std::vector<std::filesystem::path> paths_;
  fo4::env::Environment env_;
  fo4::Plugin patch_;
};
std::vector<std::string> order_of(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& sub : record.subrecords) out.push_back(sub.signature.to_string());
  return out;
}
const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature == fo4::Signature::from_string(signature)) return &sub; }
  return nullptr;
}
fo4::env::PlacedReferenceData decoded(const fo4::env::Environment& env, const fo4::FormKey& form) {
  return fo4::env::decode_placed_reference(env, *env.winner(form));
}
}  // namespace
TEST_F(RefFieldsTest, EditsEveryWritebackFieldAndReloads) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto achr = key("Master.esm", 0x822);
  ASSERT_TRUE(f::set_placed_reference_editor_id(patch_, refr, "Moved"));
  ASSERT_TRUE(f::set_placed_reference_editor_id(patch_, achr, "NewNpc"));
  ASSERT_TRUE(f::set_placed_reference_record_flags(patch_, refr, 0x800 | fo4::RecordFlags::persistent));
  ASSERT_TRUE(f::set_placed_reference_comments(patch_, refr, std::string_view{"note"}));
  ASSERT_TRUE(f::set_placed_reference_location_reference(patch_, refr, key("Master.esm", 0x813)));
  ASSERT_TRUE(f::set_placed_reference_ownership(patch_, refr, key("Master.esm", 0x830), true, std::nullopt));
  ASSERT_TRUE(f::set_placed_reference_ownership(patch_, achr, key("Master.esm", 0x830), false, 2));
  ASSERT_TRUE(f::set_placed_reference_enable_parent(patch_, refr, key("Master.esm", 0x822), 0x00));
  ASSERT_TRUE(f::set_placed_reference_enable_parent(patch_, achr, key("Master.esm", 0x823), 0x01));
  const std::vector<f::LinkedReferenceEdit> links{{std::nullopt, key("Master.esm", 0x822)}, {key("Master.esm", 0x812), key("Master.esm", 0x823)},
                                                  {std::nullopt, key("Master.esm", 0x821)}};
  ASSERT_TRUE(f::set_placed_reference_linked_references(patch_, refr, links));
  ASSERT_TRUE(f::set_placed_reference_linked_references(patch_, achr, std::span(links).first(1)));
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, refr, key("Master.esm", 0x822), {4, 5, 6, 0, 0, 1}), f::PresentFieldEdit::updated);
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, achr, key("Master.esm", 0x821), {}), f::PresentFieldEdit::field_absent);
  EXPECT_EQ(f::set_placed_reference_primitive(patch_, refr, {1, 2, 3}, 2), f::PresentFieldEdit::updated);
  EXPECT_EQ(f::set_placed_reference_activate_parent_delay(patch_, refr, 1, 2.5f), f::PresentFieldEdit::updated);
  EXPECT_EQ(f::set_placed_reference_activate_parent_delay(patch_, refr, 2, 1.0f), f::PresentFieldEdit::field_absent);
  EXPECT_EQ(f::set_placed_reference_activate_parent_delay(patch_, key("Master.esm", 0x823), 0, 1.0f), f::PresentFieldEdit::record_missing);
  ASSERT_TRUE(f::set_placed_reference_scale(patch_, achr, 1.25f));
  const auto* r = fo4::find_record(patch_, refr);
  ASSERT_NE(r, nullptr);
  EXPECT_EQ(order_of(*r), (std::vector<std::string>{"EDID", "NAME", "XPRM", "XTEL", "XAPD", "XAPR", "XAPR", "XLRL",
                                                    "XOWN", "XESP", "XLKR", "XLKR", "XLKR", "DATA", "MNAM"}));
  EXPECT_EQ(std::vector<std::byte>(find_sub(*r, "XOWN")->data.begin() + 4, find_sub(*r, "XOWN")->data.end()),
            (bytes({0xDD, 0xCC, 0xBB, 0xAA, 0x01, 0x11, 0x22, 0x33})));
  EXPECT_EQ(std::vector<std::byte>(find_sub(*r, "XESP")->data.begin() + 4, find_sub(*r, "XESP")->data.end()), (bytes({0x00, 0x44, 0x55, 0x66})));
  const auto* a = fo4::find_record(patch_, achr);
  EXPECT_EQ(order_of(*a), (std::vector<std::string>{"EDID", "NAME", "XLKR", "XESP", "XOWN", "XRNK", "XSCL", "ONAM", "DATA"}));
  const auto reloaded = reload(patch_);
  const auto* winner = reloaded.winner(refr);
  ASSERT_EQ(winner->plugin, 2u);
  EXPECT_EQ(reloaded.metadata(*winner).editor_id, std::optional<std::string_view>{"Moved"});
  EXPECT_EQ(winner->record->header.flags.value(), 0x800u);
  const auto placed = fo4::env::decode_placed_reference(reloaded, *winner);
  EXPECT_EQ(placed.comments, std::optional<std::string_view>{"note"});
  EXPECT_EQ(placed.location_reference, key("Master.esm", 0x813));
  ASSERT_TRUE(placed.ownership.has_value());
  EXPECT_EQ(placed.ownership->owner, key("Master.esm", 0x830));
  EXPECT_EQ(placed.ownership->no_crime, std::optional<bool>{true});
  EXPECT_FALSE(placed.faction_rank.has_value());
  EXPECT_EQ(placed.enable_parent->reference, key("Master.esm", 0x822));
  ASSERT_EQ(placed.linked_references.size(), 3u);
  EXPECT_TRUE(placed.linked_references[0].keyword.owner().empty());
  EXPECT_EQ(placed.linked_references[1].keyword, key("Master.esm", 0x812));
  EXPECT_EQ(placed.linked_references[2].reference, refr);
  EXPECT_EQ(placed.teleport->door, key("Master.esm", 0x822));
  EXPECT_EQ(placed.teleport->position, (fo4::env::Vec3{4, 5, 6}));
  EXPECT_EQ(placed.teleport->flags, 7u);
  EXPECT_EQ(placed.primitive->bounds, (fo4::env::Vec3{1, 2, 3}));
  EXPECT_EQ(placed.primitive->type, 2u);
  EXPECT_EQ(placed.activate_parents.at(0).delay, 0.25f);
  EXPECT_EQ(placed.activate_parents.at(1).delay, 2.5f);
  const auto npc = fo4::env::decode_placed_reference(reloaded, *reloaded.winner(achr));
  EXPECT_EQ(npc.faction_rank, std::optional<std::int32_t>{2});
  EXPECT_EQ(npc.scale, std::optional<float>{1.25f});
  EXPECT_EQ(npc.enable_parent->flags, std::optional<std::uint8_t>{1});
  ASSERT_TRUE(f::set_placed_reference_ownership(patch_, achr, std::nullopt, false, std::nullopt));
  ASSERT_TRUE(f::set_placed_reference_comments(patch_, refr, std::nullopt));
  ASSERT_TRUE(f::set_placed_reference_location_reference(patch_, refr, std::nullopt));
  ASSERT_TRUE(f::set_placed_reference_enable_parent(patch_, refr, std::nullopt, 0));
  ASSERT_TRUE(f::set_placed_reference_editor_id(patch_, refr, ""));
  ASSERT_TRUE(f::set_placed_reference_linked_references(patch_, refr, {}));
  EXPECT_EQ(order_of(*fo4::find_record(patch_, refr)), (std::vector<std::string>{"NAME", "XPRM", "XTEL", "XAPD", "XAPR", "XAPR", "XOWN", "DATA"}));
  EXPECT_EQ(find_sub(*fo4::find_record(patch_, achr), "XRNK"), nullptr);
}
TEST_F(RefFieldsTest, TeleportWritesFlagsAndInteriorAndKeepsTheStoredLength) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto door = key("Master.esm", 0x822);
  const auto tail = [&](std::size_t size) {
    const auto* xtel = find_sub(*fo4::find_record(patch_, refr), "XTEL");
    EXPECT_EQ(xtel->data.size(), size);
    return std::vector<std::byte>(xtel->data.begin() + 28, xtel->data.end());
  };
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, refr, door, {1, 2, 3, 0, 0, 0}, 2u, std::optional<std::optional<fo4::FormKey>>{key("Master.esm", 0x820)}),
            f::PresentFieldEdit::updated);
  EXPECT_EQ(tail(36), (bytes({0x02, 0x00, 0x00, 0x00, 0x20, 0x08, 0x00, 0x00})));
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, refr, door, {1, 2, 3, 0, 0, 0}, std::nullopt,
                                              std::optional<std::optional<fo4::FormKey>>{std::optional<fo4::FormKey>{}}), f::PresentFieldEdit::updated);
  EXPECT_EQ(tail(36), (bytes({0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00})));
  const_cast<fo4::Subrecord*>(find_sub(*fo4::find_record(patch_, refr), "XTEL"))->data.resize(32);
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, refr, door, {1, 2, 3, 0, 0, 0}, 4u,
                                              std::optional<std::optional<fo4::FormKey>>{std::optional<fo4::FormKey>{}}), f::PresentFieldEdit::updated);
  EXPECT_EQ(tail(32), (bytes({0x04, 0x00, 0x00, 0x00})));
  EXPECT_EQ(f::set_placed_reference_teleport(patch_, refr, door, {1, 2, 3, 0, 0, 0}, std::nullopt,
                                              std::optional<std::optional<fo4::FormKey>>{key("Master.esm", 0x820)}), f::PresentFieldEdit::updated);
  EXPECT_EQ(tail(36), (bytes({0x04, 0x00, 0x00, 0x00, 0x20, 0x08, 0x00, 0x00})));
}
TEST_F(RefFieldsTest, FieldGroupsInsertReplaceAndRemoveRuns) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const f::PlacedLinkSignature signature_of = [&](const fo4::Plugin& plugin, const fo4::FormKey& form) -> std::optional<fo4::Signature> {
    if (const auto* record = fo4::find_record(plugin, form)) return record->header.signature;
    if (const auto* winner = env_.winner(form)) return winner->record->header.signature;
    return std::nullopt;
  };
  const auto apply = [&](std::string group, std::vector<f::PlacedFieldSub> subs) {
    return f::set_placed_reference_field_group(patch_, refr, {std::move(group), std::move(subs)}, signature_of);
  };
  const auto record = [&]() -> const fo4::Record& { return *fo4::find_record(patch_, refr); };
  const auto link = [&](std::uint32_t local) { return f::PlacedFieldToken{key("Master.esm", local).to_string()}; };
  ASSERT_TRUE(apply("count", {{"XCNT", {-3.0}}}));
  const auto order = order_of(record());
  const auto at = [&](std::string_view name) {
    return std::find(order.begin(), order.end(), std::string(name)) - order.begin();
  };
  EXPECT_EQ(at("XCNT"), at("XRNK") + 1);
  EXPECT_EQ(find_sub(record(), "XCNT")->data, (bytes({0xFD, 0xFF, 0xFF, 0xFF})));
  ASSERT_TRUE(apply("activateParents", {{"XAPR", {link(0x822), 1.5}}}));
  std::size_t apr = 0;
  for (const auto& sub : record().subrecords) apr += sub.signature == fo4::Signature::from_string("XAPR") ? 1 : 0;
  EXPECT_EQ(apr, 1u);
  EXPECT_EQ(find_sub(record(), "XAPD")->data.size(), 1u);
  ASSERT_TRUE(apply("room", {{"XRMR", {0.0, 3.0}}, {"XLRM", {link(0x823)}}, {"XLRM", {link(0x822)}}}));
  const auto* xrmr = find_sub(record(), "XRMR");
  ASSERT_EQ(xrmr->data.size(), 4u);
  EXPECT_EQ(xrmr->data, (bytes({0x02, 0x00, 0x00, 0x00})));
  ASSERT_TRUE(apply("room", {{"XRMR", {9.0, 63.0}}, {"LNAM", {link(0x814)}}, {"INAM", {std::monostate{}}}, {"XLRM", {link(0x823)}}}));
  EXPECT_EQ(find_sub(record(), "XRMR")->data, (bytes({0x01, 0x80, 0x00, 0x00})));
  EXPECT_EQ(find_sub(record(), "INAM"), nullptr);
  ASSERT_TRUE(apply("room", {{"XRMR", {0.0, 0.0}}, {"LNAM", {std::monostate{}}}, {"INAM", {link(0x815)}}}));
  EXPECT_EQ(find_sub(record(), "XRMR")->data, (bytes({0x00, 0x40, 0x00, 0x00})));
  EXPECT_EQ(find_sub(record(), "LNAM"), nullptr);
  ASSERT_TRUE(apply("room", {{"XRMR", {0.0, 0.0}}, {"LNAM", {link(0x814)}}, {"INAM", {link(0x815)}}, {"XLRM", {link(0x823)}}}));
  EXPECT_EQ(find_sub(record(), "XRMR")->data, (bytes({0x01, 0xC0, 0x00, 0x00})));
  ASSERT_TRUE(f::set_placed_reference_room(patch_, refr, false));
  for (const auto* gone : {"XRMR", "LNAM", "INAM", "XLRM"}) EXPECT_EQ(find_sub(record(), gone), nullptr) << gone;
  ASSERT_TRUE(apply("room", {{"XRMR", {0.0, 0.0}}}));
  ASSERT_TRUE(apply("room", {}));
  EXPECT_EQ(find_sub(record(), "XRMR"), nullptr);
  EXPECT_EQ(find_sub(record(), "XLRM"), nullptr);
  ASSERT_TRUE(apply("patrol", {{"XPRD", {2.5}}, {"XPPA", {}}, {"PDTO", {1.0, std::string("ABCD")}}, {"XPRD", {0.5}}, {"XPPA", {}}, {"PDTO", {0.0, std::monostate{}}}}));
  const auto after_patrol = order_of(record());
  EXPECT_EQ(std::count(after_patrol.begin(), after_patrol.end(), "XPRD"), 2);
  const auto* pdto = find_sub(record(), "PDTO");
  EXPECT_EQ(pdto->data, (bytes({0x01, 0x00, 0x00, 0x00, 'A', 'B', 'C', 'D'})));
  ASSERT_TRUE(apply("health", {{"XHLT", {50.0}}}));
  ASSERT_TRUE(apply("headTracking", {{"XHTW", {0.5}}}));
  ASSERT_TRUE(apply("actionFlags", {{"XACT", {3.0}}}));
  ASSERT_TRUE(apply("alpha", {{"XALP", {7.0, 9.0}}}));
  ASSERT_TRUE(apply("multibound", {{"XMBR", {link(0x823)}}}));
  ASSERT_TRUE(apply("multiboundPrimitive", {{"XMBP", {}}}));
  const auto data = decoded(reload(patch_), refr);
  EXPECT_EQ(data.patrols.size(), 2u);
  EXPECT_EQ(data.health, 50u);
  EXPECT_FLOAT_EQ(*data.head_tracking_weight, 0.5f);
  EXPECT_EQ(data.action_flags, 3u);
  EXPECT_EQ(data.alpha, (std::array<std::uint8_t, 2>{7, 9}));
  EXPECT_EQ(data.multibound_reference, key("Master.esm", 0x823));
  EXPECT_TRUE(data.multi_bound_primitive);
  ASSERT_TRUE(apply("multiboundPrimitive", {}));
  EXPECT_FALSE(decoded(reload(patch_), refr).multi_bound_primitive);
  ASSERT_TRUE(apply("spline", {{"XBSD", {0.25, 2.0, 100.0, -50.0, 10.0, 1.0}}}));
  EXPECT_EQ(find_sub(record(), "XBSD")->data.size(), 24u);
  ASSERT_TRUE(apply("spline", {{"XBSD", {0.5, 3.0, 64.0, 0.0, -8.0}}}));
  ASSERT_EQ(find_sub(record(), "XBSD")->data.size(), 24u);
  EXPECT_EQ(find_sub(record(), "XBSD")->data[20], std::byte{1});
  const auto spline = decoded(reload(patch_), refr).spline;
  ASSERT_TRUE(spline.has_value());
  EXPECT_FLOAT_EQ(spline->slack, 0.5f);
  EXPECT_FLOAT_EQ(spline->thickness, 3.0f);
  EXPECT_EQ(spline->half_extents, (fo4::env::Vec3{64.0f, 0.0f, -8.0f}));
  const_cast<fo4::Record&>(record()).header.form_version = 130;
  ASSERT_TRUE(apply("spline", {{"XBSD", {0.5, 3.0, 64.0, 0.0, -8.0}}}));
  ASSERT_EQ(find_sub(record(), "XBSD")->data.size(), 32u);
  EXPECT_EQ(find_sub(record(), "XBSD")->data[20], std::byte{0});
  ASSERT_TRUE(apply("spline", {{"XBSD", {0.25, 2.0, 100.0, -50.0, 10.0, 1.0}}}));
  ASSERT_TRUE(apply("spline", {{"XBSD", {0.5, 3.0, 64.0, 0.0, -8.0}}}));
  ASSERT_EQ(find_sub(record(), "XBSD")->data.size(), 32u);
  EXPECT_EQ(find_sub(record(), "XBSD")->data[20], std::byte{0});
  EXPECT_EQ(find_sub(record(), "XBSD")->data[28], std::byte{1});
  EXPECT_EQ(decoded(reload(patch_), refr).spline->wind_detached_end, std::optional<bool>{true});
  const_cast<fo4::Record&>(record()).header.form_version = 131;
  EXPECT_EQ(spline->wind_detached_end, std::optional<bool>{true});
  ASSERT_TRUE(apply("spline", {}));
  EXPECT_EQ(find_sub(record(), "XBSD"), nullptr);
  const auto before = fo4::write_plugin(patch_);
  EXPECT_THROW(apply("nonsense", {}), f::PlacedReferenceError);
  EXPECT_THROW(apply("count", {{"XHLT", {1.0}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("count", {{"XCNT", {1.5}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("count", {{"XCNT", {1.0}}, {"XCNT", {2.0}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("emittance", {{"XEMI", {link(0x823)}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("encounterZone", {{"XEZN", {std::string("000999:Master.esm")}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("room", {{"XLRM", {link(0x823)}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("alpha", {{"XALP", {300.0, 1.0}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("patrol", {{"XPRD", {1.0}}, {"PDTO", {1.0, std::string("ABC")}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("patrol", {{"XPRD", {1.0}}, {"TNAM", {std::monostate{}}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("patrol", {{"XPRD", {1.0}}, {"XPPA", {}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("patrol", {{"XPRD", {1.0}}, {"XPPA", {}}, {"XPRD", {1.0}}, {"XPPA", {}}, {"PDTO", {0.0, std::monostate{}}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("spline", {{"XBSD", {0.5, 3.0, 64.0, 0.0}}}), f::PlacedReferenceError);
  EXPECT_THROW(apply("spline", {{"XBSD", {0.5, 3.0, 64.0, 0.0, 1.0, 300.0}}}), f::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(patch_), before);
}
TEST_F(RefFieldsTest, ScriptValuesEditScalarPropertiesOnTheOverride) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto text = [](fo4::test::ByteWriter& out, std::string_view value) {
    out.u16(static_cast<std::uint16_t>(value.size()));
    for (const char ch : value) out.u8(static_cast<std::uint8_t>(ch));
  };
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(1);
  text(vmad, "Door");
  vmad.u8(0);
  vmad.u16(3);
  text(vmad, "Count");
  vmad.u8(3);
  vmad.u8(1);
  vmad.i32(5);
  text(vmad, "Label");
  vmad.u8(2);
  vmad.u8(1);
  text(vmad, "old");
  text(vmad, "Armed");
  vmad.u8(5);
  vmad.u8(1);
  vmad.u8(0);
  fo4::visit_records(patch_, [&](fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("REFR")) return;
    record.subrecords.push_back({fo4::Signature::from_string("VMAD"), vmad.bytes, false});
    record.original_range.clear();
  });
  patch_.original_range.clear();
  const auto read = [&](std::size_t property) {
    return fo4::read_vmad_scripts(find_sub(*fo4::find_record(patch_, refr), "VMAD")->data).scripts[0].properties[property];
  };
  f::PlacedReferenceEdit edit;
  edit.script_values = {{0, 0, 0, std::int32_t{7}}, {0, 1, 0, std::string("new")}, {0, 2, 0, true}};
  EXPECT_EQ(f::edit_placed_reference(patch_, env_, refr, edit).status, f::PlacedReferenceEditStatus::edited);
  EXPECT_EQ(read(0).integer, 7);
  EXPECT_EQ(read(1).text, "new");
  EXPECT_EQ(read(2).boolean, true);
  const auto before = fo4::write_plugin(patch_);
  edit.script_values = {{0, 0, 0, 1.5f}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  edit.script_values = {{0, 9, 0, std::int32_t{1}}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  edit.script_values = {{1, 0, 0, std::int32_t{1}}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(patch_), before);
}
TEST_F(RefFieldsTest, ScriptValuePathsEditStructMembersAndNestedElements) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto text = [](fo4::test::ByteWriter& out, std::string_view value) {
    out.u16(static_cast<std::uint16_t>(value.size()));
    for (const char ch : value) out.u8(static_cast<std::uint8_t>(ch));
  };
  const auto member = [&](fo4::test::ByteWriter& out, std::string_view name, std::uint8_t type) {
    text(out, name);
    out.u8(type);
    out.u8(1);
  };
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(1);
  text(vmad, "Door");
  vmad.u8(0);
  vmad.u16(2);
  text(vmad, "Pair");
  vmad.u8(7);
  vmad.u8(1);
  vmad.u32(3);
  member(vmad, "Name", 2);
  text(vmad, "old");
  member(vmad, "Ids", 13);
  vmad.u32(2);
  vmad.i32(10);
  vmad.i32(20);
  member(vmad, "On", 5);
  vmad.u8(0);
  text(vmad, "Rows");
  vmad.u8(17);
  vmad.u8(1);
  vmad.u32(2);
  for (int row = 0; row < 2; ++row) {
    vmad.u32(1);
    member(vmad, "Weight", 4);
    vmad.f32(1.0f + static_cast<float>(row));
  }
  fo4::visit_records(patch_, [&](fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("REFR")) return;
    record.subrecords.push_back({fo4::Signature::from_string("VMAD"), vmad.bytes, false});
    record.original_range.clear();
  });
  patch_.original_range.clear();
  const auto props = [&] {
    return fo4::read_vmad_scripts(find_sub(*fo4::find_record(patch_, refr), "VMAD")->data).scripts[0].properties;
  };
  f::PlacedScriptValueEdit name{0, 0, 0, std::string("renamed"), {0}};
  f::PlacedScriptValueEdit id{0, 0, 0, std::int32_t{99}, {1, 1}};
  f::PlacedScriptValueEdit on{0, 0, 0, true, {2}};
  f::PlacedScriptValueEdit weight{0, 1, 0, 7.5f, {1, 0}};
  f::PlacedReferenceEdit edit;
  edit.script_values = {name, id, on, weight};
  EXPECT_EQ(f::edit_placed_reference(patch_, env_, refr, edit).status, f::PlacedReferenceEditStatus::edited);
  const auto after = props();
  ASSERT_TRUE(after[0].value_tree.has_value());
  const auto& members = after[0].value_tree->children;
  EXPECT_EQ(members[0].text, "renamed");
  EXPECT_EQ(members[1].children[0].integer, 10);
  EXPECT_EQ(members[1].children[1].integer, 99);
  EXPECT_EQ(members[2].boolean, true);
  const auto& rows = after[1].value_tree->children;
  EXPECT_EQ(rows[0].children[0].real, 1.0f);
  EXPECT_EQ(rows[1].children[0].real, 7.5f);
  const auto before = fo4::write_plugin(patch_);
  edit.script_values = {{0, 0, 0, std::int32_t{1}, {0}}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  edit.script_values = {{0, 0, 0, std::int32_t{1}, {1}}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  edit.script_values = {{0, 0, 0, std::int32_t{1}, {1, 5}}};
  EXPECT_THROW(f::edit_placed_reference(patch_, env_, refr, edit), f::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(patch_), before);
}
TEST_F(RefFieldsTest, ScriptArraysAppendAndRemoveElementsAndRewriteCounts) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto text = [](fo4::test::ByteWriter& out, std::string_view value) {
    out.u16(static_cast<std::uint16_t>(value.size()));
    for (const char ch : value) out.u8(static_cast<std::uint8_t>(ch));
  };
  const auto member = [&](fo4::test::ByteWriter& out, std::string_view name, std::uint8_t type) {
    text(out, name);
    out.u8(type);
    out.u8(1);
  };
  fo4::test::ByteWriter vmad;
  vmad.u16(5);
  vmad.u16(2);
  vmad.u16(1);
  text(vmad, "Door");
  vmad.u8(0);
  vmad.u16(4);
  text(vmad, "Names");
  vmad.u8(12);
  vmad.u8(1);
  vmad.u32(2);
  text(vmad, "a");
  text(vmad, "bb");
  text(vmad, "Pair");
  vmad.u8(7);
  vmad.u8(1);
  vmad.u32(1);
  member(vmad, "Ids", 13);
  vmad.u32(1);
  vmad.i32(10);
  text(vmad, "Rows");
  vmad.u8(17);
  vmad.u8(1);
  vmad.u32(1);
  vmad.u32(1);
  member(vmad, "Weight", 4);
  vmad.f32(1.0f);
  text(vmad, "Tail");
  vmad.u8(3);
  vmad.u8(1);
  vmad.i32(77);
  fo4::visit_records(patch_, [&](fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("REFR")) return;
    record.subrecords.push_back({fo4::Signature::from_string("VMAD"), vmad.bytes, false});
    record.original_range.clear();
  });
  patch_.original_range.clear();
  const auto props = [&] {
    return fo4::read_vmad_scripts(find_sub(*fo4::find_record(patch_, refr), "VMAD")->data).scripts[0].properties;
  };
  const auto run = [&](std::size_t property, std::vector<std::size_t> path, fo4::VmadArrayEdit array) {
    f::PlacedReferenceEdit edit;
    edit.script_arrays = {{0, property, std::move(path), std::move(array)}};
    return f::edit_placed_reference(patch_, env_, refr, edit).status;
  };
  const auto edited = f::PlacedReferenceEditStatus::edited;
  EXPECT_EQ(run(0, {}, {false, 0, std::string("ccc")}), edited);
  EXPECT_EQ(*props()[0].text_elements, (std::vector<std::string>{"a", "bb", "ccc"}));
  EXPECT_EQ(run(0, {}, {true, 0, std::nullopt}), edited);
  EXPECT_EQ(*props()[0].text_elements, (std::vector<std::string>{"bb", "ccc"}));
  EXPECT_EQ(run(1, {0}, {false, 0, std::int32_t{11}}), edited);
  EXPECT_EQ(props()[1].value_tree->children[0].children.size(), 2u);
  EXPECT_EQ(props()[1].value_tree->children[0].children[1].integer, 11);
  EXPECT_EQ(run(2, {}, {false, 0, std::nullopt}), edited);
  EXPECT_EQ(props()[2].value_tree->children.size(), 2u);
  EXPECT_EQ(props()[2].value_tree->children[1].children[0].real, 1.0f);
  EXPECT_EQ(run(2, {}, {true, 0, std::nullopt}), edited);
  EXPECT_EQ(props()[2].value_tree->children.size(), 1u);
  EXPECT_EQ(props()[3].integer, 77);
  EXPECT_EQ(run(1, {0}, {true, 0, std::nullopt}), edited);
  EXPECT_EQ(run(1, {0}, {true, 0, std::nullopt}), edited);
  EXPECT_TRUE(props()[1].value_tree->children[0].children.empty());
  EXPECT_EQ(props()[3].integer, 77);
  const auto before = fo4::write_plugin(patch_);
  EXPECT_THROW(run(0, {}, {false, 0, std::int32_t{1}}), f::PlacedReferenceError);
  EXPECT_THROW(run(0, {}, {false, 0, std::nullopt}), f::PlacedReferenceError);
  EXPECT_THROW(run(3, {}, {true, 0, std::nullopt}), f::PlacedReferenceError);
  EXPECT_THROW(run(0, {}, {true, 9, std::nullopt}), f::PlacedReferenceError);
  EXPECT_THROW(run(1, {}, {true, 0, std::nullopt}), f::PlacedReferenceError);
  EXPECT_THROW(run(1, {0}, {true, 0, std::nullopt}), f::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(patch_), before);
}
TEST_F(RefFieldsTest, RecordFlagsNeverToggleDeleted) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  ASSERT_TRUE(f::set_placed_reference_record_flags(patch_, refr, 0x800 | fo4::RecordFlags::deleted));
  const auto* r = fo4::find_record(patch_, refr);
  ASSERT_NE(r, nullptr);
  EXPECT_FALSE(r->header.flags.is_deleted());
  EXPECT_NE(r->header.flags.value() & 0x800u, 0u);
}
TEST_F(RefFieldsTest, RejectsBadInputWithoutChangingThePlugin) {
  namespace f = fo4::forms;
  const auto refr = key("Master.esm", 0x821);
  const auto before = fo4::write_plugin(patch_);
  EXPECT_THROW(f::set_placed_reference_ownership(patch_, refr, key("DLC.esm", 0x831), false, std::nullopt), f::PlacedReferenceError);
  EXPECT_THROW(f::set_placed_reference_editor_id(patch_, refr, std::string_view("a\0b", 3)), f::PlacedReferenceError);
  EXPECT_THROW(f::set_placed_reference_scale(patch_, refr, std::numeric_limits<float>::infinity()), f::PlacedReferenceError);
  auto duplicate = patch_;
  fo4::visit_records(duplicate, [](fo4::Record& record) {
    if (record.header.signature == fo4::Signature::from_string("REFR")) {
      record.subrecords.push_back({fo4::Signature::from_string("XESP"), words({0x823, 0}), false});
    }
  });
  EXPECT_THROW(f::set_placed_reference_enable_parent(duplicate, refr, std::nullopt, 0), f::PlacedReferenceError);
  EXPECT_FALSE(f::set_placed_reference_comments(patch_, key("Master.esm", 0x823), std::string_view{"x"}));
  auto cell_edit = patch_;
  EXPECT_THROW(f::set_placed_reference_comments(cell_edit, key("Master.esm", 0x820), std::string_view{"x"}), f::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(patch_), before);
}
TEST_F(RefFieldsTest, NoCrimeWritesAWholeBoolByte) {
  const auto refr = key("Master.esm", 0x821);
  fo4::visit_records(patch_, [](fo4::Record& record) {
    for (auto& sub : record.subrecords) {
      if (sub.signature == fo4::Signature::from_string("XOWN")) sub.data[8] = std::byte{0x03};
    }
  });
  ASSERT_TRUE(fo4::forms::set_placed_reference_ownership(patch_, refr, key("Master.esm", 0x830), false, std::nullopt));
  EXPECT_EQ(std::vector<std::byte>(find_sub(*fo4::find_record(patch_, refr), "XOWN")->data.begin() + 8,
                                   find_sub(*fo4::find_record(patch_, refr), "XOWN")->data.end()), (bytes({0x00, 0x11, 0x22, 0x33})));
}
TEST_F(RefFieldsTest, EmptyCommentsRemoveMnamAndSurviveReload) {
  const auto refr = key("Master.esm", 0x821);
  ASSERT_TRUE(fo4::forms::set_placed_reference_comments(patch_, refr, std::string_view{"note"}));
  ASSERT_TRUE(fo4::forms::set_placed_reference_comments(patch_, refr, std::string_view{}));
  EXPECT_EQ(find_sub(*fo4::find_record(patch_, refr), "MNAM"), nullptr);
  ASSERT_TRUE(fo4::forms::set_placed_reference_comments(patch_, refr, std::string_view{"note"}));
  const auto path = (root_ / "Patch.esp").string();
  fo4::write_plugin_file(patch_, path);
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.c_str(), &patch), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_comments(patch, {"Master.esm", 0x821}, ""), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_write_file(patch, path.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(patch);
  const auto reloaded = reload(fo4::read_plugin_file(path));
  EXPECT_FALSE(fo4::env::decode_placed_reference(reloaded, *reloaded.winner(refr)).comments.has_value());
}
TEST_F(RefFieldsTest, CApiWritesTextAsWindows1252) {
  const auto path = (root_ / "Patch.esp").string();
  fo4::write_plugin_file(patch_, path);
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.c_str(), &patch), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_comments(patch, {"Master.esm", 0x821}, "Caf\xC3\xA9"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_placed_editor_id(patch, {"Master.esm", 0x821}, "\xD0\xB6"), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_write_file(patch, path.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(patch);
  const auto written = fo4::read_plugin_file(path);
  const auto* mnam = find_sub(*fo4::find_record(written, key("Master.esm", 0x821)), "MNAM");
  ASSERT_NE(mnam, nullptr);
  EXPECT_EQ(mnam->data, bytes({'C', 'a', 'f', 0xE9, 0}));
}
TEST_F(RefFieldsTest, CApiRejectsOwnersItCannotWriteFaithfully) {
  const auto light = write("Light.esl", make_plugin(0x201, {"Master.esm"}, {top("FACT", {rec("FACT", 0x01000801)})}));
  const auto later = write("Later.esp", make_plugin(0, {"Master.esm"}, {top("FACT", {rec("FACT", 0x01000900)})}));
  const auto patch_path = root_ / "Patch.esp";
  fo4::write_plugin_file(patch_, patch_path);
  const auto stray_path = root_ / "Stray.esp";
  fo4::write_plugin_file(fo4::remap_plugin_masters(patch_, {{fo4::PluginKey::from_filename("Master.esm"), fo4::PluginKind::full},
                                                           {fo4::PluginKey::from_filename("Other.esm"), fo4::PluginKind::full}}), stray_path);
  std::vector<std::string> utf8;
  for (const auto& path : {paths_[0], paths_[1], light, patch_path, later}) utf8.push_back(path.string());
  std::vector<const char*> raw;
  for (const auto& path : utf8) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(patch_path.string().c_str(), &patch), RADICLE_STATUS_OK);
  const radicle_form_key ref{"Master.esm", 0x821};
  EXPECT_EQ(radicle_plugin_set_placed_enable_parent(patch, env, ref, {"Light.esl", 0x1801}, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_placed_location_reference(patch, env, ref, {"Data/", 0x813}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_placed_ownership(patch, env, ref, {"Later.esp", 0x900}, 0, 0, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_placed_enable_parent(patch, env, ref, {"Light.esl", 0x801}, 0), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_ownership(patch, env, ref, {"dlc.ESM", 0x831}, 0, 0, 0), RADICLE_STATUS_OK);
  const auto out = (root_ / "Out.esp").string();
  ASSERT_EQ(radicle_plugin_write_file(patch, out.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(patch);
  std::vector<std::string> masters;
  for (const auto& master : fo4::read_plugin_file(out).header.masters) masters.emplace_back(master.key.filename());
  EXPECT_EQ(masters, (std::vector<std::string>{"Master.esm", "DLC.esm", "Light.esl"}));
  ASSERT_EQ(radicle_plugin_read_file(stray_path.string().c_str(), &patch), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_placed_ownership(patch, env, ref, {"DLC.esm", 0x831}, 0, 0, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(patch);
  radicle_env_destroy(env);
}
TEST_F(RefFieldsTest, CApiAddsMastersForNewLinksAndKeepsLoadOrder) {
  std::vector<std::string> utf8;
  for (const auto& path : paths_) utf8.push_back(path.string());
  std::vector<const char*> raw;
  for (const auto& path : utf8) raw.push_back(path.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
  radicle_plugin* patch = nullptr;
  ASSERT_EQ(radicle_plugin_create("Patch.esp", &patch), RADICLE_STATUS_OK);
  const radicle_record* refr = nullptr;
  ASSERT_EQ(radicle_env_winner(env, {"Master.esm", 0x821}, &refr), RADICLE_STATUS_OK);
  radicle_placed_copy_status status{};
  ASSERT_EQ(radicle_plugin_copy_placed_ref_override(patch, env, refr, 0, &status), RADICLE_STATUS_OK);
  const radicle_form_key ref{"Master.esm", 0x821};
  ASSERT_EQ(radicle_plugin_set_placed_ownership(patch, env, ref, {"DLC.esm", 0x831}, 0, 1, 4), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_placed_ownership(patch, env, ref, {"Nope.esm", 0x1}, 0, 0, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_linked_ref links[] = {{{nullptr, 0}, {"Master.esm", 0x822}}};
  ASSERT_EQ(radicle_plugin_set_placed_linked_refs(patch, env, ref, links, 1), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_editor_id(patch, ref, "CApi"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_comments(patch, ref, "c"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_record_flags(patch, ref, 0x800), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_location_reference(patch, env, ref, {"Master.esm", 0x813}), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_enable_parent(patch, env, ref, {nullptr, 0}, 0), RADICLE_STATUS_OK);
  const float position[3] = {9, 9, 9};
  const float rotation[3] = {0, 0, 0};
  ASSERT_EQ(radicle_plugin_set_placed_teleport(patch, env, ref, {"Master.esm", 0x823}, position, rotation), RADICLE_STATUS_OK);
  const float bounds[3] = {5, 5, 5};
  ASSERT_EQ(radicle_plugin_set_placed_primitive(patch, ref, bounds, 3), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_placed_activate_parent_delay(patch, ref, 0, 9.0f), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_placed_activate_parent_delay(patch, ref, 5, 9.0f), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_placed_comments(patch, {"Master.esm", 0x820}, "x"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_placed_comments(patch, {"Master.esm", 0x999}, "x"), RADICLE_STATUS_NOT_FOUND);
  const auto path = (root_ / "Patch.esp").string();
  ASSERT_EQ(radicle_plugin_write_file(patch, path.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(patch);
  const auto written = fo4::read_plugin_file(path);
  ASSERT_EQ(written.header.masters.size(), 2u);
  EXPECT_EQ(written.header.masters[0].key, fo4::PluginKey::from_filename("Master.esm"));
  EXPECT_EQ(written.header.masters[1].key, fo4::PluginKey::from_filename("DLC.esm"));
  radicle_env_destroy(env);
  raw.push_back(path.c_str());
  ASSERT_EQ(radicle_env_load(raw.data(), raw.size(), &env), RADICLE_STATUS_OK);
  const radicle_record* winner = nullptr;
  ASSERT_EQ(radicle_env_winner(env, ref, &winner), RADICLE_STATUS_OK);
  radicle_placed_ref* placed = nullptr;
  ASSERT_EQ(radicle_placed_ref_decode(env, winner, &placed), RADICLE_STATUS_OK);
  EXPECT_STREQ(placed->owner.plugin, "DLC.esm");
  EXPECT_EQ(placed->owner.local_id, 0x831u);
  EXPECT_EQ(placed->faction_rank, 4);
  EXPECT_EQ(placed->linked_ref_count, 1u);
  EXPECT_STREQ(placed->comments, "c");
  EXPECT_EQ(placed->has_enable_parent, 0);
  EXPECT_EQ(placed->teleport_position[0], 9.0f);
  EXPECT_EQ(placed->primitive_type, 3u);
  EXPECT_EQ(placed->activate_parents[0].delay, 9.0f);
  radicle_placed_ref_free(placed);
  radicle_record_info info{};
  ASSERT_EQ(radicle_record_get_info(env, winner, &info), RADICLE_STATUS_OK);
  EXPECT_STREQ(info.editor_id, "CApi");
  EXPECT_EQ(info.record_flags, 0x800u);
  radicle_env_destroy(env);
}
}  // namespace sec_test_environment_ref_fields

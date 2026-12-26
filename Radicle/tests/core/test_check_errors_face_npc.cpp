#include "core_test_common.hpp"

#include "fo4/checks/plugin_validation.hpp"

#include <optional>

namespace {

constexpr std::uint16_t k_template_traits = 0x1;

struct NpcSpec {
  std::uint32_t form_id;
  std::uint16_t template_flags;
  std::optional<std::uint32_t> tplt;
  std::optional<std::uint32_t> tpta_traits;
};

fo4::Plugin make_plugin(const std::vector<NpcSpec>& npcs) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(npcs.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  for (const auto& npc : npcs) {
    const auto record = fo4::test::begin_record(out, "NPC_", 0, npc.form_id);
    fo4::test::ByteWriter acbs;
    acbs.u32(0);
    acbs.u32(0);
    acbs.u32(0);
    acbs.u16(0);
    acbs.u16(npc.template_flags);
    acbs.u32(0);
    fo4::test::write_subrecord(out, "ACBS", acbs.bytes);
    if (npc.tplt) {
      fo4::test::ByteWriter tplt;
      tplt.u32(*npc.tplt);
      fo4::test::write_subrecord(out, "TPLT", tplt.bytes);
    }
    if (npc.tpta_traits) {
      fo4::test::ByteWriter tpta;
      tpta.u32(*npc.tpta_traits);
      for (int i = 0; i < 12; ++i) tpta.u32(0);
      fo4::test::write_subrecord(out, "TPTA", tpta.bytes);
    }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Faces.esp");
}

std::vector<fo4::CheckFinding> cycles_of(const fo4::Plugin& plugin) {
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  std::vector<fo4::CheckFinding> out;
  for (auto& finding : fo4::check_load_order(load_order)) {
    if (finding.code == fo4::CheckCode::face_npc_cycle) out.push_back(std::move(finding));
  }
  return out;
}

}  // namespace

TEST(CheckErrorsFaceNpc, TwoNpcTraitsCycleReportsOnceWithTheWholeChain) {
  const auto plugin = make_plugin({{0x800, k_template_traits, 0x801, {}},
                                   {0x801, k_template_traits, 0x800, {}},
                                   {0x802, k_template_traits, 0x800, {}}});
  const auto findings = cycles_of(plugin);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(findings[0].plugin, fo4::PluginKey::from_filename("Faces.esp"));
  EXPECT_EQ(findings[0].message,
            "NPC_ face template cycle: 000800:Faces.esp -> 000801:Faces.esp -> 000800:Faces.esp");
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Faces.esp"));
}

TEST(CheckErrorsFaceNpc, RecordScopedCycleReportsTheMemberInsideTheScope) {
  const auto plugin = make_plugin({{0x800, k_template_traits, 0x801, {}}, {0x801, k_template_traits, 0x800, {}}});
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  fo4::CheckOptions options;
  options.records = {fo4::FormKey::parse("000801:Faces.esp")};
  std::vector<fo4::CheckFinding> cycles;
  for (auto& finding : fo4::check_load_order(load_order, options)) {
    if (finding.code == fo4::CheckCode::face_npc_cycle) cycles.push_back(std::move(finding));
  }
  ASSERT_EQ(cycles.size(), 1u);
  EXPECT_EQ(cycles[0].record, fo4::FormKey::parse("000801:Faces.esp"));
}

TEST(CheckErrorsFaceNpc, SelfTemplateIsACycle) {
  const auto findings = cycles_of(make_plugin({{0x800, k_template_traits, 0x800, {}}}));
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].message, "NPC_ face template cycle: 000800:Faces.esp -> 000800:Faces.esp");
}

TEST(CheckErrorsFaceNpc, LongChainAndUnflaggedLoopAreClean) {
  EXPECT_TRUE(cycles_of(make_plugin({{0x800, k_template_traits, 0x801, {}},
                                     {0x801, k_template_traits, 0x802, {}},
                                     {0x802, k_template_traits, {}, {}}}))
                  .empty());
  EXPECT_TRUE(cycles_of(make_plugin({{0x800, k_template_traits, 0x801, {}},
                                     {0x801, 0, 0x800, {}}}))
                  .empty());
  EXPECT_TRUE(cycles_of(make_plugin({{0x800, 0x100, 0x801, {}}, {0x801, 0x100, 0x800, {}}})).empty());
}

TEST(CheckErrorsFaceNpc, TptaTraitsEntryOverridesTplt) {
  const auto looping = make_plugin({{0x800, k_template_traits, 0x802, 0x801},
                                    {0x801, k_template_traits, 0x800, {}},
                                    {0x802, k_template_traits, {}, {}}});
  ASSERT_EQ(cycles_of(looping).size(), 1u);
  const auto clean = make_plugin({{0x800, k_template_traits, 0x801, 0x802},
                                  {0x801, k_template_traits, 0x800, {}},
                                  {0x802, k_template_traits, {}, {}}});
  EXPECT_TRUE(cycles_of(clean).empty());
}

TEST(CheckErrorsFaceNpc, CodeNameIsStable) {
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::face_npc_cycle), "face_npc_cycle");
}

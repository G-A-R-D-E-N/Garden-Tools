#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx_edit.h"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/io/sha256.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_mapper_fixture.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace part_test_c_api_hkx_behavior_authoring {
using namespace fo4::test::hkx;
using fo4::capi_test::as_u8;
using Json = nlohmann::json;

namespace {

struct Out {
  uint8_t* data{nullptr};
  size_t size{0};
  ~Out() { radicle_free_bytes(data); }
  Json json() const { return data ? Json::parse(data, data + size) : Json(); }
};

}  // namespace

TEST(CApiHkxBehaviorAuthoring, ListsEveryRowOfTheModelWithTheValidateReport) {
  const auto file = behavior_graph_packfile();
  fo4::hkx::HkxPackfile packfile;
  ASSERT_EQ(fo4::hkx::read_packfile(file, packfile), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxGraphModel model;
  ASSERT_EQ(fo4::hkx::read_behavior_model(packfile, model), fo4::hkx::HkxStatus::Ok);

  Out out;
  ASSERT_EQ(radicle_hkx_behavior_authoring_json(as_u8(file), file.size(), &out.data, &out.size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const Json reply = out.json();
  EXPECT_EQ(reply["graph_name"], model.graph_name);
  EXPECT_EQ(reply["events"].size(), model.events.size());
  EXPECT_EQ(reply["variables"].size(), model.variables.size());
  EXPECT_EQ(reply["nodes"].size(), model.nodes.size());
  EXPECT_EQ(reply["state_machines"].size(), model.state_machines.size());
  EXPECT_EQ(reply["states"].size(), model.states.size());
  ASSERT_EQ(reply["transitions"].size(), model.transitions.size());
  EXPECT_EQ(reply["transitions"][0]["index"], 0);
  EXPECT_EQ(reply["transitions"][0]["to_state_id"], model.transitions[0].to_state_id);
  EXPECT_EQ(reply["clips"].size(), model.clips.size());
  EXPECT_EQ(reply["edges"].size(), model.edges.size());
  EXPECT_EQ(reply["bindings"].size(), model.bindings.size());

  Out report;
  ASSERT_EQ(radicle_hkx_behavior_validate(as_u8(file), file.size(), &report.data, &report.size), RADICLE_STATUS_OK);
  EXPECT_EQ(reply["validation"], report.json());
}

TEST(CApiHkxBehaviorAuthoring, RefusesMissingInputsAndAFileWithNoGraph) {
  const auto mapper = mapper_packfile(default_mapper_spec());
  Out refused;
  EXPECT_EQ(radicle_hkx_behavior_authoring_json(nullptr, 0, &refused.data, &refused.size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_authoring_json(as_u8(mapper), mapper.size(), nullptr, &refused.size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(radicle_hkx_behavior_authoring_json(as_u8(mapper), mapper.size(), &refused.data, &refused.size), RADICLE_STATUS_OK);
  EXPECT_EQ(refused.data, nullptr);
}

TEST(CApiHkxBehaviorAuthoring, MappersJsonCarriesTheHashOfTheBytesItRead) {
  const auto source = mapper_packfile(default_mapper_spec());
  Out out;
  ASSERT_EQ(radicle_hkx_mappers_json(as_u8(source), source.size(), 0, &out.data, &out.size), RADICLE_STATUS_OK);
  EXPECT_EQ(out.json()["source_sha256"], fo4::io::sha256_hex(source));
}

}  // namespace part_test_c_api_hkx_behavior_authoring

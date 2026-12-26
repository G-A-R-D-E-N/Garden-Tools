#include "fo4/c_api_navmesh.h"
#include "fo4/core/error.hpp"
#include "fo4/environment/navmesh.hpp"
#include "navmesh_read_fixture.hpp"

namespace sec_test_navmesh {
namespace {
ByteWriter geometry_with_covers() {
  ByteWriter b;
  b.u32(15); b.u32(0x12345678); b.u32(0); b.u32(0x811);
  b.u32(3);
  for (int i = 0; i < 3; ++i) { b.f32(static_cast<float>(i)); b.f32(0); b.f32(0); }
  b.u32(1); b.u16(0); b.u16(1); b.u16(2); b.u16(0xFFFF); b.u16(0xFFFF); b.u16(0xFFFF);
  b.f32(4.5f); b.u8(0xAA); b.u32(0);
  b.u32(0);
  b.u32(0);
  b.u32(2);
  b.u16(0); b.u16(1); b.u8(16); b.u8(9); b.u8(0); b.u8(0x80);
  b.u16(1); b.u16(2); b.u8(16); b.u8(9); b.u8(1); b.u8(0);
  b.u32(2);
  b.u16(5); b.u16(1);
  b.u16(2); b.u16(0);
  b.u32(0);
  b.u32(0);
  for (int i = 0; i < 8; ++i) b.f32(0);
  return b;
}
TEST_F(NavmeshRead, CoverTablesKeepStoredKeyThenCoverOrderViaCppAndCAbi) {
  write(geometry_with_covers(), info(false));
  const auto env = load();
  const auto data = fo4::env::decode_navmesh_covers(env, record(env, 0x800));
  ASSERT_TRUE(data);
  ASSERT_EQ(data->covers.size(), 2u);
  EXPECT_EQ(data->covers[0].vertices[1], 1u);
  EXPECT_EQ(data->covers[0].data[3], 0x80u);
  EXPECT_EQ(data->covers[1].vertices[0], 1u);
  ASSERT_EQ(data->cover_map.size(), 2u);
  EXPECT_EQ(data->cover_map[0].key, 5u);
  EXPECT_EQ(data->cover_map[0].cover, 1u);
  const auto name = path.string(); const char* paths[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* navm = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, {"Navigation.esm", 0x800u}, &navm), RADICLE_STATUS_OK);
  const radicle_navmesh_covers* covers = nullptr;
  ASSERT_EQ(radicle_navmesh_covers_decode(abi, navm, &covers), RADICLE_STATUS_OK);
  ASSERT_NE(covers, nullptr);
  ASSERT_EQ(covers->cover_count, 2u);
  EXPECT_EQ(covers->covers[0].vertices[0], 0u);
  EXPECT_EQ(covers->covers[0].vertices[1], 1u);
  EXPECT_EQ(covers->covers[0].data[0], 16u);
  EXPECT_EQ(covers->covers[0].data[1], 9u);
  EXPECT_NE(covers->covers[0].data[3] & RADICLE_NAVMESH_COVER_CHAIN_START, 0u);
  EXPECT_EQ(covers->covers[1].data[2], 1u);
  EXPECT_EQ(covers->covers[1].data[3] & RADICLE_NAVMESH_COVER_CHAIN_START, 0u);
  ASSERT_EQ(covers->link_count, 2u);
  EXPECT_EQ(covers->links[0].key, 5u);
  EXPECT_EQ(covers->links[0].cover, 1u);
  EXPECT_EQ(covers->links[1].key, 2u);
  EXPECT_EQ(covers->links[1].cover, 0u);
  radicle_navmesh_covers_free(covers);
  const radicle_navmesh_covers* none = nullptr;
  EXPECT_EQ(radicle_navmesh_covers_decode(nullptr, navm, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_covers_decode(abi, nullptr, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_navmesh_covers_decode(abi, navm, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(none, nullptr);
  const radicle_record* navi = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, {"Navigation.esm", 0x801u}, &navi), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_navmesh_covers_decode(abi, navi, &none), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(none, nullptr);
  radicle_navmesh_covers_free(nullptr);
  radicle_env_destroy(abi);
}
TEST_F(NavmeshRead, CoverTablesAreAbsentWithoutNvnmAndRejectTruncation) {
  write(ByteWriter{}, info(false));
  auto env = load();
  EXPECT_FALSE(fo4::env::decode_navmesh_covers(env, record(env, 0x800)));
  auto bad = geometry_with_covers(); bad.bytes.pop_back();
  write(bad, info(false));
  env = load();
  EXPECT_THROW(fo4::env::decode_navmesh_covers(env, record(env, 0x800)), fo4::env::WorldDecodeError);
}
}  // namespace
}  // namespace sec_test_navmesh

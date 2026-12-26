#include "fo4/c_api_env.h"
#include "material_asset_test_support.hpp"

#include <gtest/gtest.h>

namespace {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::general;

TEST_F(Ba2ReaderTest, CApiFindTellsAnAmbiguousMatchFromAMissingPath) {
  const auto path = write_general("Ambiguous.ba2",
                                  {general("meshes/a.abcde", "first"),
                                   general("meshes/a.abcdf", "second"),
                                   general("meshes/unique.nif", "third")},
                                  false);
  radicle_ba2* ba2 = nullptr;
  ASSERT_EQ(radicle_ba2_open(path.string().c_str(), &ba2), RADICLE_STATUS_OK) << radicle_last_error();
  size_t index = 9;
  EXPECT_EQ(radicle_ba2_find(ba2, "meshes/a.abcde", &index), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_ba2_find(ba2, "meshes/none.nif", &index), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_ba2_find(ba2, "meshes/unique.nif", &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 2u);
  radicle_ba2_close(ba2);
}

}  // namespace

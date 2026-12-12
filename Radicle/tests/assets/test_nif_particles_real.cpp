#include "fo4/archive/assets.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/particles.hpp"
#include "real_data.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool is_particle_family(std::string_view type) {
  return type.starts_with("NiPSys") || type.starts_with("BSPSys") || type.starts_with("NiParticle") ||
         type.starts_with("NiMeshP") || type.starts_with("BSStripP") || type.starts_with("BSMasterParticle") ||
         type == "BSWindModifier" || type == "BSParentVelocityModifier";
}

bool is_nif_path(std::string path) {
  std::transform(path.begin(), path.end(), path.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return path.ends_with(".nif");
}

TEST(NifParticlesRealData, EveryNiPSysAndBSPSysBlockInVanillaAndDlcDecodesWithNoLeftoverBytes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, std::size_t> decoded;
  std::map<std::string, std::string> unhandled;
  std::vector<std::string> unreadable;
  std::size_t nifs = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif_path(path)) continue;
      std::optional<fo4::nif::NifFile> parsed;
      try {
        parsed.emplace(fo4::nif::read_nif(reader.extract(i)));
      } catch (const std::exception& error) {
        unreadable.push_back(path + ": " + error.what());
        continue;
      }
      const auto& nif = *parsed;
      ++nifs;
      for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
        const auto& type = nif.blocks()[block].type;
        if (!is_particle_family(type)) continue;
        if (!fo4::nif::is_particle_block_type(type)) {
          unhandled.emplace(type, path);
          continue;
        }
        EXPECT_NO_THROW(fo4::nif::read_particle_block(nif, block)) << path << " block " << block << " " << type;
        if (type.ends_with("Ctlr") && type != "NiPSysUpdateCtlr" && type != "NiPSysResetOnLoopCtlr") {
          EXPECT_NO_THROW(fo4::nif::read_particle_tracks(nif, block)) << path << " block " << block;
        }
        ++decoded[type];
      }
    }
  }
  ASSERT_GT(nifs, 0U);
  for (const auto& [type, path] : unhandled) ADD_FAILURE() << "unhandled particle block " << type << " first seen in " << path;
  for (const auto& entry : unreadable) ADD_FAILURE() << "NIF did not parse: " << entry;
  for (const char* type : {"NiParticleSystem", "NiPSysData", "NiPSysAgeDeathModifier", "NiPSysPositionModifier",
                           "NiPSysBoundUpdateModifier", "BSPSysSimpleColorModifier", "NiPSysEmitterCtlr",
                           "NiPSysUpdateCtlr"}) {
    EXPECT_GT(decoded[type], 0U) << type;
  }
}

}

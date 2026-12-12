#include "fo4/forms/effect_visuals.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <string>
#include <vector>

TEST(EffectVisualsRealData, EveryShippedArtObjectAndEffectShaderDecodes) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  record_game_build(detect_game_build(dir));

  const auto arto = fo4::Signature::from_string("ARTO");
  const auto efsh = fo4::Signature::from_string("EFSH");
  std::size_t art_objects = 0;
  std::size_t shaders = 0;
  std::size_t old_shaders = 0;
  std::size_t shaders_with_fill_texture = 0;
  std::vector<std::string> failures;
  int files = 0;

  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm",
                           "DLCworkshop01.esm", "DLCworkshop02.esm", "DLCworkshop03.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    auto plugin = fo4::read_plugin_file(path);
    fo4::assign_record_form_keys(plugin);

    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature;
      if (signature != arto && signature != efsh) continue;
      try {
        if (signature == arto) {
          const auto art = fo4::forms::decode_art_object(plugin, record->form_key);
          ++art_objects;
          if (art.has_art_type && !art.art_type.has_value()) {
            failures.push_back(std::string{name} + " " + record->form_key.to_string() +
                               " ARTO art type " + std::to_string(art.art_type_raw) +
                               " is outside 0..2");
          }
        } else {
          if (record->header.form_version < fo4::forms::k_efsh_dnam_min_form_version) {
            ++old_shaders;
            continue;
          }
          const auto shader = fo4::forms::decode_effect_shader(plugin, record->form_key);
          ++shaders;
          if (!shader.fill_texture.empty()) ++shaders_with_fill_texture;
        }
      } catch (const std::exception& error) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " +
                           error.what());
      }
    }
  }

  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " record(s) failed to decode";
  EXPECT_GT(art_objects, 50u);
  EXPECT_GT(shaders + old_shaders, 30u);
  EXPECT_GT(shaders, 0u);
  EXPECT_GT(shaders_with_fill_texture, 0u);
}

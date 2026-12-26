#pragma once

#include "fo4/c_api_authoring.h"
#include "fo4/c_api_destructible.h"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::capi_test::destructible {

struct Plugin {
  radicle_plugin* handle{nullptr};
  explicit Plugin(const char* filename = "Destructible.esp") {
    EXPECT_EQ(radicle_plugin_create(filename, &handle), RADICLE_STATUS_OK);
  }
  ~Plugin() { radicle_plugin_destroy(handle); }
  Plugin(const Plugin&) = delete;
  Plugin& operator=(const Plugin&) = delete;

  fo4::Plugin snapshot() const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(handle, &bytes, &size), RADICLE_STATUS_OK);
    std::vector<std::byte> copy(reinterpret_cast<std::byte*>(bytes),
                               reinterpret_cast<std::byte*>(bytes) + size);
    radicle_free_bytes(bytes);
    return fo4::read_plugin(copy, "Destructible.esp");
  }
};

inline radicle_form_key make_armor(Plugin& plugin) {
  radicle_form_key key{};
  EXPECT_EQ(radicle_plugin_create_record(plugin.handle, "ARMO", "DestrArmor", &key),
            RADICLE_STATUS_OK);
  return key;
}

using Members = std::vector<std::pair<const char*, std::vector<std::byte>>>;

inline std::filesystem::path scratch_root() {
  return std::filesystem::temp_directory_path() /
         ("radicle_c_destructible_" +
          std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
}

inline radicle_plugin* load_tangled(const std::filesystem::path& root, std::uint8_t stages,
                             const Members& members, std::int32_t health = 0,
                             std::uint8_t flags = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8));
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, "PROJ", 0);
  const auto record = fo4::test::begin_record(out, "PROJ", 0, 0x01000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Tangled\0", 8});
  std::vector<std::byte> dest(8);
  dest[0] = static_cast<std::byte>(health & 0xFF);
  dest[1] = static_cast<std::byte>((health >> 8) & 0xFF);
  dest[2] = static_cast<std::byte>((health >> 16) & 0xFF);
  dest[3] = static_cast<std::byte>((health >> 24) & 0xFF);
  dest[4] = static_cast<std::byte>(stages);
  dest[5] = static_cast<std::byte>(flags);
  fo4::test::write_subrecord(out, "DEST", dest);
  for (const auto& [name, data] : members) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);

  std::filesystem::create_directories(root);
  const auto path = root / "Tangled.esp";
  {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(out.bytes.data()),
                 static_cast<std::streamsize>(out.bytes.size()));
  }
  radicle_plugin* handle = nullptr;
  EXPECT_EQ(radicle_plugin_read_file(path.string().c_str(), &handle), RADICLE_STATUS_OK)
      << radicle_last_error();
  return handle;
}

inline std::vector<std::byte> write_bytes(radicle_plugin* handle) {
  std::uint8_t* raw = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_plugin_write_bytes(handle, &raw, &size), RADICLE_STATUS_OK);
  std::vector<std::byte> out(reinterpret_cast<std::byte*>(raw),
                             reinterpret_cast<std::byte*>(raw) + size);
  radicle_free_bytes(raw);
  return out;
}

}  // namespace fo4::capi_test::destructible

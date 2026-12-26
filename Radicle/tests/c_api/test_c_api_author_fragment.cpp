#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_vmad.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

struct PerkPlugin {
  radicle_plugin* handle{nullptr};
  std::string owner;
  std::uint32_t local_id{0};
  PerkPlugin() {
    EXPECT_EQ(radicle_plugin_create("Fragment.esp", &handle), RADICLE_STATUS_OK);
    radicle_form_key key{};
    EXPECT_EQ(radicle_plugin_create_raw_record(handle, "PERK", 0, &key), RADICLE_STATUS_OK);
    if (key.plugin != nullptr) owner = key.plugin;
    local_id = key.local_id;
  }
  ~PerkPlugin() { radicle_plugin_destroy(handle); }
  PerkPlugin(const PerkPlugin&) = delete;
  PerkPlugin& operator=(const PerkPlugin&) = delete;

  std::vector<std::uint8_t> bytes() const {
    std::uint8_t* raw = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(handle, &raw, &size), RADICLE_STATUS_OK);
    std::vector<std::uint8_t> copy(raw, raw + size);
    radicle_free_bytes(raw);
    return copy;
  }
};

struct Authored {
  radicle_status status{};
  std::string source;
  std::string pex;
  std::string function;
  std::string error;
};

std::string take(std::uint8_t* bytes, std::size_t size) {
  std::string out = bytes == nullptr ? std::string() : std::string(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return out;
}

Authored author(PerkPlugin& plugin, const std::string& code, const std::string* current) {
  const auto stubs = std::filesystem::path(FO4_TESTDATA_DIR) / "graph" / "BaseStubs";
  const auto request = nlohmann::json{{"kind", "perk"},           {"script", "PRKF_Test"},
                                      {"sourceName", "PRKF_Test.psc"}, {"imports", nlohmann::json::array({stubs.string()})},
                                      {"slot", 0},                {"code", code},
                                      {"kmyQuest", nullptr}}
                           .dump();
  std::uint8_t* source = nullptr;
  std::uint8_t* pex = nullptr;
  std::uint8_t* function = nullptr;
  std::size_t source_size = 0;
  std::size_t pex_size = 0;
  std::size_t function_size = 0;
  Authored out;
  out.status = radicle_plugin_author_fragment(
      plugin.handle, radicle_form_key{plugin.owner.c_str(), plugin.local_id}, request.c_str(),
      current == nullptr ? nullptr : reinterpret_cast<const std::uint8_t*>(current->data()),
      current == nullptr ? 0 : current->size(), &source, &source_size, &pex, &pex_size, &function, &function_size);
  if (out.status != RADICLE_STATUS_OK) out.error = radicle_last_error();
  out.source = take(source, source_size);
  out.pex = take(pex, pex_size);
  out.function = take(function, function_size);
  return out;
}

}  // namespace

TEST(CApiAuthorFragment, BindsTheRecordAndReturnsSourceAndPex) {
  PerkPlugin plugin;
  const auto before = plugin.bytes();
  const auto first = author(plugin, "; first", nullptr);
  ASSERT_EQ(first.status, RADICLE_STATUS_OK) << first.error;
  EXPECT_EQ(first.function, "Fragment_Entry_00");
  EXPECT_NE(first.source.find("; first"), std::string::npos);
  EXPECT_FALSE(first.pex.empty());
  EXPECT_NE(plugin.bytes(), before);

  const auto second = author(plugin, "; second", &first.source);
  ASSERT_EQ(second.status, RADICLE_STATUS_OK) << second.error;
  EXPECT_NE(second.source.find("; second"), std::string::npos);
  EXPECT_EQ(second.source.find("; first"), std::string::npos);
}

TEST(CApiAuthorFragment, RefusesFilesTheRecordIsNotBoundTo) {
  PerkPlugin donor;
  const auto written = author(donor, "; left behind", nullptr);
  ASSERT_EQ(written.status, RADICLE_STATUS_OK) << written.error;

  PerkPlugin plugin;
  const auto before = plugin.bytes();
  const auto refused = author(plugin, "; next", &written.source);
  EXPECT_NE(refused.status, RADICLE_STATUS_OK);
  EXPECT_NE(refused.error.find("files are not bound to this"), std::string::npos) << refused.error;
  EXPECT_TRUE(refused.source.empty());
  EXPECT_TRUE(refused.pex.empty());
  EXPECT_EQ(plugin.bytes(), before);
}

TEST(CApiAuthorFragment, LeavesThePluginAloneWhenTheCodeDoesNotCompile) {
  PerkPlugin plugin;
  const auto before = plugin.bytes();
  const auto refused = author(plugin, "NoSuchFunction()", nullptr);
  EXPECT_NE(refused.status, RADICLE_STATUS_OK);
  EXPECT_NE(refused.error.find("Papyrus compilation failed"), std::string::npos) << refused.error;
  EXPECT_EQ(plugin.bytes(), before);
}

TEST(CApiAuthorFragment, RejectsMissingPointers) {
  EXPECT_EQ(radicle_plugin_author_fragment(nullptr, radicle_form_key{"Fragment.esp", 0x800}, "{}", nullptr, 0, nullptr,
                                           nullptr, nullptr, nullptr, nullptr, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_records.h"
#include "fo4/c_api_vmad.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin/info_responses.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace test_dialogue_shared {
using fo4::test::esm::words; using fo4::test::esm::floats;
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec { std::string signature; std::uint32_t id; std::vector<Sub> subs; };
inline std::vector<std::byte> text(const char* value) { fo4::test::ByteWriter out; out.raw(value); out.u8(0); return out.bytes; }
inline std::vector<std::byte> half(std::uint16_t value) { fo4::test::ByteWriter out; out.u16(value); return out.bytes; }
inline std::vector<std::byte> response(std::uint8_t number) {
  fo4::test::ByteWriter out; out.u32(0x810); out.u8(number); out.u32(0x811); out.u8(0xAB); out.u16(90);
  out.u32(0xFFFFFFFF); out.u32(42); return out.bytes;
}
inline std::vector<std::byte> condition(std::uint16_t function) {
  fo4::CtdaCondition c; c.function = function; c.flags_byte = 0xE1; c.comparison_raw = 0x80000000;
  c.param1 = -7; c.param2 = 99; return fo4::serialize_ctda_condition(c);
}
template <class Call> void expect_decode_error(Call&& call, std::string_view part) {
  try { call(); ADD_FAILURE() << "no WorldDecodeError, wanted: " << part; }
  catch (const fo4::env::WorldDecodeError& error) { EXPECT_NE(std::string_view(error.what()).find(part), std::string_view::npos) << error.what(); }
}
class DialogueRead : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_dialogue_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root); path = root / "Dialogue.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const std::vector<Rec>& records, std::uint32_t flags = 1) {
    fo4::test::ByteWriter out; const auto h = fo4::test::begin_record(out, "TES4", flags, 0);
    fo4::test::ByteWriter hedr; hedr.f32(1); hedr.u32(static_cast<std::uint32_t>(records.size())); hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes); fo4::test::end_record(out, h);
    for (const auto& rec : records) {
      const auto group = fo4::test::begin_group(out, rec.signature, 0);
      const auto at = fo4::test::begin_record(out, rec.signature, 0, rec.id, 131);
      for (const auto& [tag, bytes] : rec.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, at); fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() { const std::filesystem::path paths[] = {path}; return fo4::env::Environment::load(paths); }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id = 0x800) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Dialogue.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root, path;
};
// Detects: a response body that swallows the conditions or the prompt after it, and a header field read from the wrong offset.
// Detects: a decoder that throws or drops the row on a short header, which a read tool must still be able to show.
inline std::vector<std::byte> halves(std::initializer_list<std::uint16_t> values) {
  fo4::test::ByteWriter out; for (const auto value : values) out.u16(value); return out.bytes;
}
inline std::vector<std::byte> wname(std::string_view value) {
  fo4::test::ByteWriter out; out.u16(static_cast<std::uint16_t>(value.size())); out.raw(value); return out.bytes;
}
inline std::vector<Sub> action(std::uint16_t type, std::vector<Sub> payload) {
  std::vector<Sub> out{{"ANAM", half(type)}, {"ALID", words({1})}, {"INAM", words({0})}, {"FNAM", words({0x10000})},
                       {"SNAM", words({0})}, {"ENAM", words({1})}};
  out.insert(out.end(), payload.begin(), payload.end()); out.push_back({"ANAM", {}}); return out;
}
inline std::vector<std::byte> info_vmad(std::uint8_t flags, std::initializer_list<std::pair<std::uint8_t, const char*>> rows) {
  fo4::test::ByteWriter out; out.u16(5); out.u16(2); out.u16(0); out.u8(3); out.u8(flags);
  out.raw(wname("PF_Info")); out.u8(0); out.u16(1);
  out.raw(wname("Caps")); out.u8(1); out.u8(1); out.u16(0); out.u16(0xFFFF); out.u32(0xF);
  for (const auto& [unknown, function] : rows) { out.u8(unknown); out.raw(wname("PF_Info")); out.raw(wname(function)); }
  return out.bytes;
}
inline std::uint32_t link_id(const fo4::env::SceneActionTarget& target, fo4::env::SceneLinkSlot wanted) {
  for (const auto& [at, key] : target.links) if (at == wanted) return key.local().value();
  return 0xFFFFFFFFu;
}
inline std::vector<std::byte> term_vmad(std::initializer_list<std::pair<std::uint32_t, const char*>> rows, std::uint16_t declared) {
  fo4::test::ByteWriter out; out.u16(5); out.u16(2); out.u16(0); out.u8(3);
  out.raw(wname("PF_Term")); out.u8(0); out.u16(1);
  out.raw(wname("Caps")); out.u8(1); out.u8(1); out.u16(0); out.u16(0xFFFF); out.u32(0xF);
  out.u16(declared);
  for (const auto& [index, function] : rows) { out.u32(index); out.u8(0); out.raw(wname("PF_Term")); out.raw(wname(function)); }
  return out.bytes;
}
// Regression: a TERM fragment section was written but never read back, so the engine could not name the function behind a menu item; rows must keep stored order and the full 32-bit index.
inline std::vector<std::byte> pack_vmad(std::uint8_t flags, std::initializer_list<const char*> functions) {
  fo4::test::ByteWriter out; out.u16(5); out.u16(2); out.u16(0); out.u8(3); out.u8(flags);
  out.raw(wname("PF_Pack")); out.u8(0); out.u16(1);
  out.raw(wname("Scared")); out.u8(1); out.u8(1); out.u16(0); out.u16(0xFFFF); out.u32(0xF);
  for (const auto* function : functions) { out.u8(0); out.raw(wname("PF_Pack")); out.raw(wname(function)); }
  return out.bytes;
}
// Regression: PACK fragments were readable only as script names, so no package could run its OnBegin, OnEnd or OnChange code; rows must carry the flag bit they belong to and the script must keep its properties.
inline std::vector<std::byte> scene_vmad(std::uint8_t flags, std::initializer_list<std::pair<std::uint8_t, const char*>> calls,
                                  std::initializer_list<std::tuple<std::uint8_t, std::uint32_t, const char*>> phases) {
  fo4::test::ByteWriter out;
  out.u16(5); out.u16(2); out.u16(0);
  out.u8(3); out.u8(flags);
  out.raw(wname("SF_TestScene")); out.u8(0); out.u16(1);
  out.raw(wname("TargetAlias")); out.u8(1); out.u8(1); out.u16(0); out.u16(4); out.u32(0x800);
  for (const auto& [unk, fn] : calls) { out.u8(unk); out.raw(wname("SF_TestScene")); out.raw(wname(fn)); }
  out.u16(static_cast<std::uint16_t>(phases.size()));
  for (const auto& [flag, index, fn] : phases) { out.u8(flag); out.u32(index); out.u8(1); out.raw(wname("SF_TestScene")); out.raw(wname(fn)); }
  return out.bytes;
}
}  // namespace test_dialogue_shared

#pragma once

#include "esm_support_common.hpp"
#include "fo4/environment/base_records.hpp"
#include <exception>
#include <map>

// --- climate_record_fixture.hpp ---
namespace fo4::test::sky {

using Bytes = std::vector<std::byte>;
using Sub = std::pair<std::string, Bytes>;
using Order = std::vector<std::string>;
struct Entry { std::string signature; std::uint32_t id; std::vector<Sub> subs; std::uint16_t version; };

inline constexpr const char* k_plugin = "Sky.esp";
inline constexpr std::uint32_t k_clmt = 0x800, k_wthr = 0x801, k_wthr_old = 0x802, k_clmt_bare = 0x803;
inline constexpr std::uint32_t k_glob = 0x810, k_sndr = 0x811, k_stat = 0x812, k_lens = 0x813, k_spgd = 0x814, k_imgs = 0x815;
inline constexpr std::uint32_t k_spel = 0x816, k_misc = 0x817, k_rfct = 0x818, k_gdry = 0x819, k_soun = 0x81A;
inline constexpr std::uint32_t k_local = 0x01000000;

inline Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) { out.u32(value); }
  return out.bytes;
}

inline Bytes f32s(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) { out.f32(value); }
  return out.bytes;
}

using fo4::test::zstr;

inline Bytes filled(std::size_t size, std::uint8_t value) { return Bytes(size, std::byte{value}); }

inline Bytes hex(std::string_view text) {
  Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    out.push_back(std::byte{static_cast<std::uint8_t>(std::stoi(std::string(text.substr(i, 2)), nullptr, 16))});
  }
  return out;
}

inline Bytes build(const std::vector<Entry>& entries, bool master) {
  ByteWriter out;
  const auto tes4 = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes);
  if (master) {
    write_subrecord(out, "MAST", std::string_view("Master.esm\0", 11));
    write_subrecord(out, "DATA", words({0, 0}));
  }
  end_record(out, tes4);
  std::vector<std::string> done;
  for (const auto& top : entries) {
    if (std::find(done.begin(), done.end(), top.signature) != done.end()) { continue; }
    done.push_back(top.signature);
    const auto group = begin_group(out, top.signature, 0);
    for (const auto& entry : entries) {
      if (entry.signature != top.signature) { continue; }
      const auto record = begin_record(out, entry.signature, 0, entry.id, entry.version);
      for (const auto& [name, data] : entry.subs) { write_subrecord(out, name, data); }
      end_record(out, record);
    }
    end_group(out, group);
  }
  return out.bytes;
}

inline std::vector<Sub> weather_subrecords(bool modern, std::uint32_t local) {
  std::vector<Sub> subs{{"EDID", zstr(modern ? "Modern" : "Legacy")}};
  if (modern) { subs.push_back({"00TX", zstr("sky\\a.dds")}); }
  subs.push_back({"LNAM", words({16})});
  subs.push_back({"MNAM", words({0})});
  subs.push_back({"NNAM", words({0})});
  subs.push_back({"RNAM", filled(32, 127)});
  subs.push_back({"QNAM", filled(32, 127)});
  subs.push_back({"PNAM", filled(modern ? 1024 : 512, 0)});
  subs.push_back({"JNAM", filled(modern ? 1024 : 512, 0)});
  subs.push_back({"NAM0", filled(modern ? 608 : 272, 0)});
  if (modern) { subs.push_back({"NAM4", filled(128, 0)}); }
  subs.push_back({"FNAM", filled(modern ? 72 : 32, 0)});
  subs.push_back({"DATA", filled(modern ? 20 : 19, 0)});
  subs.push_back({"NAM1", words({0xFFFFFFFFu})});
  if (modern) {
    subs.push_back({"SNAM", words({local | k_sndr, 1})});
    subs.push_back({"TNAM", words({local | k_stat})});
    subs.push_back({"TNAM", words({0})});
  }
  subs.push_back({"IMSP", filled(modern ? 32 : 16, 0)});
  if (modern) { subs.push_back({"WGDR", filled(32, 0)}); }
  if (modern) {
    for (int i = 0; i < 8; ++i) { subs.push_back({"DALC", filled(32, 0)}); }
    subs.push_back({"GNAM", words({local | k_lens})});
  } else {
    for (const std::size_t size : {24u, 28u, 32u, 32u}) { subs.push_back({"DALC", filled(size, 0)}); }
  }
  subs.push_back({"UNAM", filled(modern ? 24 : 12, 0)});
  if (modern) {
    subs.push_back({"VNAM", f32s({1.0f})});
    subs.push_back({"WNAM", f32s({1.0f})});
  }
  return subs;
}

inline std::vector<Entry> fixture(bool master_present = true) {
  const std::uint32_t local = master_present ? k_local : 0u;
  const Sub edid{"EDID", zstr("Sky")};
  std::vector<Entry> out{
      {"CLMT", local | k_clmt,
       {{"EDID", zstr("Clim")}, {"WLST", words({local | k_wthr, 60, 0, local | k_wthr_old, 40, local | k_glob})}, {"FNAM", zstr("sun.dds")},
        {"GNAM", zstr("glare.dds")}, {"MODL", zstr("m.nif")}, {"MODT", filled(12, 3)}, {"TNAM", hex("1e36667e0044")}}, 131},
      {"CLMT", local | k_clmt_bare, {{"EDID", zstr("Bare")}, {"TNAM", hex("1e36667e0044")}}, 131},
      {"WTHR", local | k_wthr, weather_subrecords(true, local), 131},
      {"WTHR", local | k_wthr_old, weather_subrecords(false, local), 40},
  };
  const std::pair<const char*, std::uint32_t> others[] = {{"GLOB", k_glob}, {"SNDR", k_sndr}, {"STAT", k_stat}, {"LENS", k_lens},
                                                          {"SPGD", k_spgd}, {"IMGS", k_imgs}, {"SPEL", k_spel}, {"MISC", k_misc},
                                                          {"RFCT", k_rfct}, {"GDRY", k_gdry}, {"SOUN", k_soun}};
  for (const auto& [signature, id] : others) { out.push_back({signature, local | id, {edid}, 131}); }
  return out;
}

inline fo4::FormKey key(std::uint32_t local) { return fo4::FormKey{fo4::PluginKey::from_filename(k_plugin), fo4::LocalFormId{local & 0xFFFFFF}}; }
inline fo4::Signature sig(const char* text) { return fo4::Signature::from_string(text); }

inline fo4::Plugin read(const Bytes& bytes) {
  auto plugin = fo4::read_plugin(bytes, k_plugin);
  fo4::assign_record_form_keys(plugin);
  return plugin;
}

inline fo4::Plugin reload(const fo4::Plugin& plugin) { return read(fo4::write_plugin(plugin)); }

inline Order order(const fo4::Plugin& plugin, std::uint32_t local) {
  Order out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) { return out; }
  for (const auto& subrecord : record->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}

inline std::vector<Bytes> payloads(const fo4::Plugin& plugin, const fo4::FormKey& record_key, const char* name) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, record_key);
  if (record == nullptr) { return out; }
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == sig(name)) { out.push_back(subrecord.data); }
  }
  return out;
}

inline std::map<fo4::FormKey, Bytes> snapshot(const fo4::Plugin& plugin) {
  std::map<fo4::FormKey, Bytes> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == fo4::Signature::from_string("TES4")) { return; }
    out[record.form_key] = fo4::test::record_original_bytes(plugin, record);
  });
  return out;
}

}

// --- climate_weather_fixture.hpp ---
namespace fo4::test::sky {

inline fo4::FormLinkFieldMutationStatus link(fo4::Plugin& plugin, std::uint32_t id, const char* path, std::size_t index, const fo4::FormKey& target) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return fo4::set_record_formlink_field(plugin, key(id), *field, index, target);
}

inline bool refused(fo4::Plugin& plugin, std::uint32_t id, const char* path, std::size_t index, const fo4::FormKey& target) {
  const auto before = fo4::write_plugin(plugin);
  bool threw = false;
  try {
    link(plugin, id, path, index, target);
  } catch (const std::exception&) {
    threw = true;
  }
  return threw && fo4::write_plugin(plugin) == before;
}

inline bool authoring_clean(const fo4::Plugin& plugin, const fo4::FormKey& record) {
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record)) {
    if (issue.severity == fo4::schema::PreflightSeverity::error) { return false; }
  }
  return true;
}

}

// --- vegetation_record_fixture.hpp ---
namespace fo4::test::vegetation {

using Bytes = std::vector<std::byte>;
using Sub = std::pair<std::string, Bytes>;
struct Entry { std::string signature; std::uint32_t id; std::vector<Sub> subs; };

constexpr const char* k_plugin = "Vegetation.esp";
constexpr std::uint32_t k_gras = 0x800, k_tree = 0x801, k_tree_bare = 0x802, k_flor = 0x803, k_ltex = 0x804, k_ltex_bare = 0x805;
constexpr std::uint32_t k_gras_no_data = 0x806, k_sndr = 0x810, k_misc = 0x811, k_stat = 0x812;
constexpr std::uint32_t k_master_local = 0x01000000, k_master_ingredient = 0x900, k_master_sound = 0x901;

inline Bytes words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) { out.u32(value); }
  return out.bytes;
}

using fo4::test::zstr;

inline Bytes filled(std::size_t size, std::uint8_t value) { return Bytes(size, std::byte{value}); }

inline Bytes hex(std::string_view text) {
  Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    out.push_back(std::byte{static_cast<std::uint8_t>(std::stoi(std::string(text.substr(i, 2)), nullptr, 16))});
  }
  return out;
}

inline Bytes build(const std::vector<Entry>& entries, bool master, bool localized = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", localized ? 0x80u : 0u, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view("Master.esm\0", 11));
    fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  std::vector<std::string> done;
  for (const auto& top : entries) {
    if (std::find(done.begin(), done.end(), top.signature) != done.end()) { continue; }
    done.push_back(top.signature);
    const auto group = fo4::test::begin_group(out, top.signature, 0);
    for (const auto& entry : entries) {
      if (entry.signature != top.signature) { continue; }
      const auto record = fo4::test::begin_record(out, entry.signature, 0, entry.id);
      for (const auto& [name, data] : entry.subs) { fo4::test::write_subrecord(out, name, data); }
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

inline Bytes gras_data() { return hex("1e005a00000000000000000000000042cdcc4c3e0000003f0000204100000000"); }
inline Bytes tree_cnam() { return hex("0000803f0000803f00000000000000000000000000000000000000000000000000000000000000000000803f0000803f"); }

inline std::vector<Entry> fixture(bool master_present = true) {
  const std::uint32_t k_local = master_present ? 0x01000000u : 0u;
  const Sub edid{"EDID", zstr("Veg")};
  const Sub obnd{"OBND", filled(12, 0)};
  const Sub modl{"MODL", zstr("m.nif")};
  const Sub modt{"MODT", filled(8, 3)};
  const Sub gnam_local{"GNAM", words({k_local | k_gras})};
  return {
      {"GRAS", k_local | k_gras, {edid, obnd, modl, modt, {"DATA", gras_data()}}},
      {"GRAS", k_local | k_gras_no_data, {edid, obnd, modl}},
      {"TREE", k_local | k_tree, {edid, obnd, modl, modt, {"PFPC", {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}}}, {"CNAM", tree_cnam()}}},
      {"TREE", k_local | k_tree_bare, {edid, obnd, modl, {"CNAM", tree_cnam()}}},
      {"FLOR", k_local | k_flor,
       {edid, obnd, {"FULL", zstr("Fla")}, modl, {"KSIZ", words({1})}, {"KWDA", words({k_master_ingredient})}, {"PNAM", filled(4, 255)},
        {"FNAM", filled(2, 0)}, {"PFIG", words({k_master_ingredient})}, {"SNAM", words({k_master_sound})},
        {"PFPC", {std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}}}}},
      {"LTEX", k_local | k_ltex, {edid, {"TNAM", words({0})}, {"MNAM", words({0})}, {"HNAM", hex("1e1e")}, {"SNAM", hex("1e")}, gnam_local, {"GNAM", words({k_master_ingredient})}}},
      {"LTEX", k_local | k_ltex_bare, {edid, {"MNAM", words({0})}, {"HNAM", hex("1e1e")}, {"SNAM", hex("1e")}}},
      {"SNDR", k_local | k_sndr, {edid}},
      {"MISC", k_local | k_misc, {edid}},
      {"STAT", k_local | k_stat, {edid}},
  };
}

inline fo4::FormKey key(std::uint32_t local) { return fo4::FormKey{fo4::PluginKey::from_filename(k_plugin), fo4::LocalFormId{local & 0xFFFFFF}}; }
inline fo4::FormKey master(std::uint32_t local) { return fo4::FormKey{fo4::PluginKey::from_filename("Master.esm"), fo4::LocalFormId{local}}; }
inline fo4::Signature sig(const char* text) { return fo4::Signature::from_string(text); }

inline fo4::Plugin read(const Bytes& bytes) {
  auto plugin = fo4::read_plugin(bytes, k_plugin);
  fo4::assign_record_form_keys(plugin);
  return plugin;
}

inline fo4::Plugin reload(const fo4::Plugin& plugin) { return read(fo4::write_plugin(plugin)); }

inline std::vector<std::string> order(const fo4::Plugin& plugin, std::uint32_t local) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) { return out; }
  for (const auto& subrecord : record->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}

using Order = std::vector<std::string>;

inline std::vector<Bytes> payloads(const fo4::Plugin& plugin, const fo4::FormKey& record_key, const char* name) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, record_key);
  if (record == nullptr) { return out; }
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == sig(name)) { out.push_back(subrecord.data); }
  }
  return out;
}

}

// --- water_record_fixture.hpp ---
namespace fo4::test::water {

using Bytes = std::vector<std::byte>;
using Sub = std::pair<std::string, Bytes>;
using Order = std::vector<std::string>;
struct Entry { std::string signature; std::uint32_t id; std::vector<Sub> subs; std::uint16_t version; };

inline constexpr const char* k_plugin = "Water.esp";
inline constexpr std::uint32_t k_full = 0x800, k_short = 0x801, k_bare = 0x802;
inline constexpr std::uint32_t k_matt = 0x810, k_sndr = 0x811, k_spel = 0x812, k_imgs = 0x813, k_misc = 0x814;
inline constexpr std::uint32_t k_tes4_localized = 0x80;

inline Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) { out.u32(value); }
  return out.bytes;
}

inline Bytes f32s(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) { out.f32(value); }
  return out.bytes;
}

using fo4::test::zstr;

inline Bytes filled(std::size_t size, std::uint8_t value) { return Bytes(size, std::byte{value}); }

inline Bytes hex(std::string_view text) {
  Bytes out;
  for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
    out.push_back(std::byte{static_cast<std::uint8_t>(std::stoi(std::string(text.substr(i, 2)), nullptr, 16))});
  }
  return out;
}

inline void put_f32(Bytes& data, std::size_t offset, float value) {
  ByteWriter out;
  out.f32(value);
  std::copy(out.bytes.begin(), out.bytes.end(), data.begin() + static_cast<std::ptrdiff_t>(offset));
}

inline Bytes visual(std::size_t size) {
  Bytes out(size, std::byte{0});
  for (std::size_t offset = 0; offset + 4 <= std::min<std::size_t>(size, 200); offset += 4) {
    put_f32(out, offset, static_cast<float>(offset) + 0.5f);
  }
  for (const std::size_t color : {4u, 8u, 36u, 96u, 192u, 196u}) {
    if (color + 4 > size) { continue; }
    out[color] = std::byte{0x10};
    out[color + 1] = std::byte{0x20};
    out[color + 2] = std::byte{0x30};
    out[color + 3] = std::byte{0xFF};
  }
  if (size > 200) { out[200] = std::byte{1}; }
  return out;
}

inline Bytes build(const std::vector<Entry>& entries, std::uint32_t tes4_flags = 0) {
  ByteWriter out;
  std::vector<std::string> tops;
  for (const auto& entry : entries) {
    if (std::find(tops.begin(), tops.end(), entry.signature) == tops.end()) { tops.push_back(entry.signature); }
  }
  const auto tes4 = begin_record(out, "TES4", tes4_flags, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(tops.size() + entries.size()));
  hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes);
  end_record(out, tes4);
  for (const auto& top : tops) {
    const auto group = begin_group(out, top, 0);
    for (const auto& entry : entries) {
      if (entry.signature != top) { continue; }
      const auto record = begin_record(out, entry.signature, 0, entry.id, entry.version);
      for (const auto& [name, data] : entry.subs) { write_subrecord(out, name, data); }
      end_record(out, record);
    }
    end_group(out, group);
  }
  return out.bytes;
}

inline std::vector<Sub> full_water() {
  return {{"EDID", zstr("Lake")}, {"FULL", zstr("Lake water")}, {"ANAM", hex("50")}, {"FNAM", hex("01")},
          {"TNAM", words({k_matt})}, {"SNAM", words({k_sndr})}, {"XNAM", words({k_spel})}, {"YNAM", words({k_spel})},
          {"INAM", words({k_imgs})}, {"DATA", {}}, {"DNAM", visual(201)}, {"GNAM", filled(12, 0xAB)},
          {"NAM0", f32s({1.0f, 2.0f, 3.0f})}, {"NAM1", f32s({4.0f, 5.0f, 6.0f})}, {"NAM2", zstr("water\\n1.dds")},
          {"NAM3", zstr("water\\n2.dds")}, {"NAM4", zstr("water\\n3.dds")}};
}

inline std::vector<Sub> short_water() {
  return {{"EDID", zstr("Old")}, {"ANAM", hex("27")}, {"FNAM", hex("00")}, {"XNAM", words({k_spel})},
          {"INAM", words({k_imgs})}, {"DATA", {}}, {"DNAM", visual(188)}, {"GNAM", filled(12, 0)},
          {"NAM0", f32s({0.0f, 0.0f, 0.0f})}, {"NAM1", f32s({0.0f, 0.0f, 0.0f})}, {"NAM2", zstr("a.dds")},
          {"NAM3", zstr("b.dds")}, {"NAM4", zstr("c.dds")}};
}

inline std::vector<Entry> fixture() {
  std::vector<Entry> out{{"WATR", k_full, full_water(), 131},
                         {"WATR", k_short, short_water(), 122},
                         {"WATR", k_bare, {{"EDID", zstr("Bare")}, {"FNAM", hex("00")}, {"DNAM", visual(201)}}, 131}};
  const std::pair<const char*, std::uint32_t> others[] = {
      {"MATT", k_matt}, {"SNDR", k_sndr}, {"SPEL", k_spel}, {"IMGS", k_imgs}, {"MISC", k_misc}};
  for (const auto& [signature, id] : others) { out.push_back({signature, id, {{"EDID", zstr("Other")}}, 131}); }
  return out;
}

inline fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename(k_plugin), fo4::LocalFormId{local & 0xFFFFFF}};
}
inline fo4::Signature sig(const char* text) { return fo4::Signature::from_string(text); }

inline fo4::Plugin read(const Bytes& bytes) {
  auto plugin = fo4::read_plugin(bytes, k_plugin);
  fo4::assign_record_form_keys(plugin);
  return plugin;
}

inline fo4::Plugin reload(const fo4::Plugin& plugin) { return read(fo4::write_plugin(plugin)); }

inline Order order(const fo4::Plugin& plugin, std::uint32_t local) {
  Order out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) { return out; }
  for (const auto& subrecord : record->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}

inline Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, const char* name) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) { return {}; }
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == sig(name)) { return subrecord.data; }
  }
  return {};
}

inline std::map<fo4::FormKey, Bytes> snapshot(const fo4::Plugin& plugin) {
  std::map<fo4::FormKey, Bytes> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == fo4::Signature::from_string("TES4")) { return; }
    out[record.form_key] = fo4::test::record_original_bytes(plugin, record);
  });
  return out;
}

class TempDir {
public:
  TempDir() : path_(std::filesystem::temp_directory_path() /
                    ("radicle_water_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) {
    std::filesystem::create_directories(path_);
  }
  ~TempDir() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  const std::filesystem::path& path() const { return path_; }

private:
  std::filesystem::path path_;
};

template <typename Check>
void with_saved_water(const fo4::Plugin& plugin, std::uint32_t id, Check check) {
  const TempDir dir;
  const auto file = dir.path() / k_plugin;
  fo4::write_plugin_file(plugin, file);
  const std::filesystem::path paths[] = {file};
  const auto env = fo4::env::Environment::load(paths);
  check(fo4::env::decode_water(env, *env.winner(key(id))));
}

}

// --- water_fixture.hpp ---
namespace fo4::test::water {

inline fo4::ScalarMutationStatus scalar(fo4::Plugin& plugin, std::uint32_t id, const char* path, const char* value) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return fo4::set_record_scalar(plugin, key(id), *field, 0, value);
}

inline fo4::FormLinkFieldMutationStatus link(fo4::Plugin& plugin, std::uint32_t id, const char* path, const fo4::FormKey& target) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return fo4::set_record_formlink_field(plugin, key(id), *field, 0, target);
}

template <typename Edit>
bool refused(fo4::Plugin& plugin, Edit edit) {
  const auto before = fo4::write_plugin(plugin);
  bool threw = false;
  try {
    edit();
  } catch (const std::exception&) {
    threw = true;
  }
  return threw && fo4::write_plugin(plugin) == before;
}

inline bool authoring_clean(const fo4::Plugin& plugin, const fo4::FormKey& record) {
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record)) {
    if (issue.severity == fo4::schema::PreflightSeverity::error) { return false; }
  }
  return true;
}

}

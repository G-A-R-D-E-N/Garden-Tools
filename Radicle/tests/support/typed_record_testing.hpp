#pragma once

#include "fo4/plugin_core/reader.hpp"
#include "official_masters.hpp"
#include "plugin_bytes.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::test {

using TypedSub = std::pair<std::string_view, std::vector<std::byte>>;

inline std::vector<std::byte> typed_zstr(std::string_view text) {
  ByteWriter w;
  w.raw(text);
  w.u8(0);
  return w.bytes;
}

inline std::vector<std::byte> typed_link(std::uint32_t id) {
  ByteWriter w;
  w.u32(id);
  return w.bytes;
}

inline fo4::Plugin typed_plugin(std::string_view signature, const std::vector<TypedSub>& subs,
                                std::uint16_t form_version = 131) {
  ByteWriter out;
  const auto tes4 = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0F);
  hedr.u32(2);
  hedr.u32(0x801);
  write_subrecord(out, "HEDR", hedr.bytes);
  end_record(out, tes4);

  const auto group = begin_group(out, signature, 0);
  const auto record = begin_record(out, signature, 0, 0x00000800, form_version);
  for (const auto& [sig, data] : subs) write_subrecord(out, sig, data);
  end_record(out, record);
  end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}

inline const fo4::FormKey& typed_key() {
  static const fo4::FormKey key = fo4::FormKey::parse("000800:Patch.esp");
  return key;
}

inline std::string first_difference_of(const std::vector<fo4::Subrecord>& original,
                                       const std::vector<fo4::Subrecord>& encoded) {
  if (original.size() != encoded.size()) {
    return "subrecord count " + std::to_string(encoded.size()) + " after re-encode, original has " +
           std::to_string(original.size());
  }
  std::size_t index = 0;
  for (const auto& sub : original) {
    const auto& again = encoded[index];
    if (sub.signature != again.signature) {
      return "subrecord " + std::to_string(index) + " is " + again.signature.to_string() + ", original is " +
             sub.signature.to_string();
    }
    if (sub.data != again.data) {
      return sub.signature.to_string() + " differs after re-encode (" + std::to_string(again.data.size()) +
             " bytes, original " + std::to_string(sub.data.size()) + ")";
    }
    ++index;
  }
  return {};
}

inline std::string first_difference(const fo4::Record& record, const std::vector<fo4::Subrecord>& encoded) {
  return first_difference_of(std::vector<fo4::Subrecord>(record.subrecords.begin(), record.subrecords.end()), encoded);
}

inline void expect_same_subrecords(const fo4::Plugin& plugin, const std::vector<fo4::Subrecord>& encoded) {
  const auto* record = fo4::find_record(plugin, typed_key());
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(first_difference(*record, encoded), "");
}

struct CorpusResult {
  std::size_t records{0};
  std::vector<std::string> failures;
};

using TypedRedo = std::function<std::vector<fo4::Subrecord>(const fo4::Plugin&, const fo4::FormKey&)>;

inline std::optional<CorpusResult> roundtrip_corpus(std::string_view signature, const TypedRedo& redo) {
  const char* dir = fo4_data_dir_cstr();
  if (dir == nullptr) return std::nullopt;
  record_game_build(detect_game_build(dir));
  CorpusResult result;
  for (const char* name : kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    const auto plugin = fo4::read_plugin_file(path);
    for (const auto* record : fo4::collect_records(plugin)) {
      if (record->header.signature.to_string() != signature) continue;
      ++result.records;
      try {
        const auto message = first_difference(*record, redo(plugin, record->form_key));
        if (!message.empty()) {
          result.failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + message);
        }
      } catch (const std::exception& error) {
        result.failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + error.what());
      }
    }
  }
  return result;
}

inline void expect_clean_corpus(const std::optional<CorpusResult>& result, bool expect_records = true) {
  if (!result) {
    GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  }
  for (std::size_t i = 0; i < result->failures.size() && i < 25; ++i) ADD_FAILURE() << result->failures[i];
  EXPECT_TRUE(result->failures.empty()) << result->failures.size() << " record(s) failed to round-trip";
  if (expect_records) {
    EXPECT_GT(result->records, 0u);
  }
}

}  // namespace fo4::test

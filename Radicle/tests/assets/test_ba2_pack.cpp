#include "ba2_fixture.hpp"
#include "fo4/archive/ba2_pack.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/c_api_env.h"
#include "fo4/texture/dds.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using ba2_fixture::Ba2ReaderTest;
using ba2_fixture::bytes_of;
using ba2_fixture::text_of;
using namespace fo4::archive;

std::vector<std::byte> noise(std::size_t size, std::uint32_t seed) {
  std::vector<std::byte> out(size);
  std::uint32_t state = seed * 2654435761u + 1u;
  for (auto& byte : out) {
    state = state * 1664525u + 1013904223u;
    byte = static_cast<std::byte>(state >> 24u);
  }
  return out;
}

Ba2PackOptions general(bool share, std::uint64_t split = 0) {
  Ba2PackOptions options;
  options.share_data = share;
  options.split_bytes = split;
  return options;
}

}  // namespace

TEST_F(Ba2ReaderTest, SharedDataStoresIdenticalContentOnce) {
  const auto same = noise(4096, 1);
  const auto other = noise(4096, 2);
  const auto build = [&](bool share) {
    Ba2Packer packer(general(share));
    packer.add("sound\\voice\\a.xwm", same);
    packer.add("sound\\voice\\b.xwm", same);
    packer.add("meshes\\c.nif", other);
    return packer.finish();
  };
  const auto plain = build(false);
  const auto shared = build(true);
  ASSERT_EQ(plain.size(), 1u);
  ASSERT_EQ(shared.size(), 1u);
  EXPECT_EQ(plain[0].shared_chunks, 0u);
  EXPECT_EQ(shared[0].shared_chunks, 1u);
  EXPECT_EQ(shared[0].shared_bytes, 4096u);
  EXPECT_EQ(plain[0].bytes.size() - shared[0].bytes.size(), 4096u);

  const auto path = write_file(data() / "Shared.ba2", shared[0].bytes);
  const auto reader = Ba2Reader::open(path);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(reader.extract(*reader.find("sound/voice/a.xwm")), same);
  EXPECT_EQ(reader.extract(*reader.find("sound/voice/b.xwm")), same);
  EXPECT_EQ(reader.extract(*reader.find("meshes/c.nif")), other);
  EXPECT_EQ(reader.entries()[0].chunks[0].offset, reader.entries()[1].chunks[0].offset);

  const auto full = read_ba2_general(shared[0].bytes);
  EXPECT_EQ(extract_ba2_general_entry(full.entries[1]), same);
  const auto summary = summarize_ba2(reader);
  EXPECT_EQ(summary.shared_chunks, 1u);
  EXPECT_EQ(summary.entry_count, 3u);
  EXPECT_EQ(summary.version, 1u);
  EXPECT_EQ(summary.packed_bytes, 8192u);
}

TEST_F(Ba2ReaderTest, FullReaderAcceptsAManyTimesSharedChunk) {
  const auto same = noise(1000, 3);
  Ba2Packer packer(general(true));
  for (int i = 0; i < 5; ++i) packer.add("meshes\\f" + std::to_string(i) + ".nif", same, Ba2Compression::stored);
  const auto parts = packer.finish();
  EXPECT_NO_THROW(read_ba2_general(parts[0].bytes, 1200));
}

TEST_F(Ba2ReaderTest, SplitsAtTheCapAndEveryPartReadsBack) {
  std::vector<std::vector<std::byte>> payloads;
  Ba2Packer packer(general(true, 5000));
  for (int i = 0; i < 12; ++i) {
    payloads.push_back(noise(1500, 10 + i));
    packer.add("meshes\\m" + std::to_string(i) + ".nif", payloads.back(), Ba2Compression::stored);
  }
  const auto parts = packer.finish();
  ASSERT_GT(parts.size(), 2u);
  std::size_t files = 0;
  for (std::size_t p = 0; p < parts.size(); ++p) {
    EXPECT_LE(parts[p].bytes.size(), 5000u);
    files += parts[p].file_count;
    const auto path = write_file(data() / ba2_split_path("Mod - Main.ba2", p), parts[p].bytes);
    const auto reader = Ba2Reader::open(path);
    EXPECT_EQ(reader.entries().size(), parts[p].file_count);
  }
  EXPECT_EQ(files, 12u);
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 0).string(), "Mod - Main.ba2");
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 1).string(), "Mod - Main2.ba2");
  EXPECT_EQ(ba2_split_path("Mod - Main.ba2", 2).string(), "Mod - Main3.ba2");

  for (int i = 0; i < 12; ++i) {
    bool found = false;
    for (std::size_t p = 0; p < parts.size() && !found; ++p) {
      const auto reader = Ba2Reader::open(data() / ba2_split_path("Mod - Main.ba2", p));
      if (const auto at = reader.find("meshes/m" + std::to_string(i) + ".nif")) {
        EXPECT_EQ(reader.extract(*at), payloads[static_cast<std::size_t>(i)]);
        found = true;
      }
    }
    EXPECT_TRUE(found);
  }
}

TEST_F(Ba2ReaderTest, AnEntryLargerThanTheCapGetsAPartOfItsOwn) {
  Ba2Packer packer(general(false, 1000));
  packer.add("a.txt", noise(100, 1), Ba2Compression::stored);
  packer.add("big.bin", noise(4000, 2), Ba2Compression::stored);
  packer.add("b.txt", noise(100, 3), Ba2Compression::stored);
  const auto parts = packer.finish();
  ASSERT_EQ(parts.size(), 3u);
  EXPECT_EQ(parts[1].file_count, 1u);
}

TEST_F(Ba2ReaderTest, SoundAndStringFilesStayStoredUnlessFuzOrHkx) {
  EXPECT_FALSE(ba2_path_should_compress("Sound\\Voice\\Fallout4.esm\\npc\\a.xwm"));
  EXPECT_FALSE(ba2_path_should_compress("music/theme.xwm"));
  EXPECT_FALSE(ba2_path_should_compress("strings\\mod_en.strings"));
  EXPECT_TRUE(ba2_path_should_compress("sound\\voice\\a.fuz"));
  EXPECT_TRUE(ba2_path_should_compress("sound\\voice\\a.hkx"));
  EXPECT_TRUE(ba2_path_should_compress("meshes\\a.nif"));
  EXPECT_TRUE(ba2_path_should_compress("soundtrack\\a.txt"));

  const std::string text(4000, 'z');
  Ba2Packer packer(general(false));
  packer.add("sound\\fx\\a.wav", bytes_of(text));
  packer.add("sound\\voice\\a.fuz", bytes_of(text));
  packer.add("meshes\\a.nif", bytes_of(text));
  packer.add("sound\\fx\\forced.wav", bytes_of(text), Ba2Compression::deflate);
  packer.add("meshes\\raw.nif", bytes_of(text), Ba2Compression::stored);
  const auto parts = packer.finish();
  const auto path = write_file(data() / "Rules.ba2", parts[0].bytes);
  const auto reader = Ba2Reader::open(path);
  const auto packed = [&](const char* name) { return reader.entries()[*reader.find(name)].chunks[0].packed_size != 0; };
  EXPECT_FALSE(packed("sound/fx/a.wav"));
  EXPECT_TRUE(packed("sound/voice/a.fuz"));
  EXPECT_TRUE(packed("meshes/a.nif"));
  EXPECT_TRUE(packed("sound/fx/forced.wav"));
  EXPECT_FALSE(packed("meshes/raw.nif"));
}

TEST_F(Ba2ReaderTest, TextureArchivesAlwaysCompressWhateverTheChoice) {
  const auto format = fo4::texture::lookup_format(71);
  ASSERT_TRUE(format.has_value());
  auto dds = fo4::texture::build_dds_header(fo4::texture::DdsInfo{256, 256, 1, false, 1, 1, 148, *format});
  dds.resize(dds.size() + 32768);
  const std::span<const std::byte> view(reinterpret_cast<const std::byte*>(dds.data()), dds.size());

  const auto packed_chunks = [&](bool compress, Ba2Compression mode) {
    Ba2PackOptions options;
    options.kind = Ba2Kind::texture;
    options.compress = compress;
    Ba2Packer packer(options);
    packer.add("textures/a_d.dds", view, mode);
    const auto path = write_file(data() / "Tex.ba2", packer.finish()[0].bytes);
    return Ba2Reader::open(path).entries()[0].chunks[0].packed_size != 0;
  };
  EXPECT_TRUE(packed_chunks(true, Ba2Compression::automatic));
  EXPECT_TRUE(packed_chunks(false, Ba2Compression::automatic));
  EXPECT_TRUE(packed_chunks(false, Ba2Compression::deflate));
  EXPECT_TRUE(packed_chunks(true, Ba2Compression::stored));
}

TEST_F(Ba2ReaderTest, RepackReplacesAddsAndRemovesInsideAnArchive) {
  Ba2Packer packer(general(true));
  packer.add("meshes\\a.nif", bytes_of("alpha"));
  packer.add("meshes\\b.nif", bytes_of("bravo"));
  packer.add("meshes\\c.nif", bytes_of("charlie"));
  const auto source = write_file(data() / "Source.ba2", packer.finish()[0].bytes);

  std::vector<Ba2Edit> edits;
  edits.push_back({"Meshes/B.nif", bytes_of("BRAVO2"), Ba2Compression::automatic});
  edits.push_back({"meshes\\a.nif", std::nullopt, Ba2Compression::automatic});
  edits.push_back({"meshes\\d.nif", bytes_of("delta"), Ba2Compression::automatic});
  const auto parts = repack_ba2(source, edits, general(true));
  ASSERT_EQ(parts.size(), 1u);
  const auto output = write_file(data() / "Source.ba2", parts[0].bytes);
  const auto reader = Ba2Reader::open(output);
  ASSERT_EQ(reader.entries().size(), 3u);
  EXPECT_FALSE(reader.find("meshes/a.nif"));
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/b.nif"))), "BRAVO2");
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/c.nif"))), "charlie");
  EXPECT_EQ(text_of(reader.extract(*reader.find("meshes/d.nif"))), "delta");
  EXPECT_LT(*reader.find("meshes/b.nif"), *reader.find("meshes/c.nif"));

  const std::vector<Ba2Edit> missing{{"meshes\\nope.nif", std::nullopt, Ba2Compression::automatic}};
  EXPECT_THROW(repack_ba2(output, missing, general(true)), std::invalid_argument);
  const std::vector<Ba2Edit> twice{{"meshes/c.nif", std::nullopt, Ba2Compression::automatic},
                                   {"Meshes/C.nif", std::nullopt, Ba2Compression::automatic}};
  EXPECT_THROW(repack_ba2(output, twice, general(true)), std::invalid_argument);
}

TEST_F(Ba2ReaderTest, FindsIdenticalFilesByContent) {
  const auto same = noise(300, 7);
  Ba2Packer packer(general(false));
  packer.add("a\\one.bin", same);
  packer.add("a\\two.bin", noise(300, 8));
  packer.add("b\\three.bin", same);
  packer.add("b\\four.bin", bytes_of("x"));
  packer.add("b\\five.bin", same);
  const auto path = write_file(data() / "Dups.ba2", packer.finish()[0].bytes);
  const auto groups = find_identical_entries(Ba2Reader::open(path));
  ASSERT_EQ(groups.size(), 1u);
  EXPECT_EQ(groups[0].size, 300u);
  EXPECT_EQ(groups[0].entries, (std::vector<std::size_t>{0, 2, 4}));
}

TEST_F(Ba2ReaderTest, PackerRefusesDuplicatePathsAndBadVersions) {
  Ba2Packer packer(general(true));
  packer.add("meshes\\a.nif", bytes_of("x"));
  EXPECT_THROW(packer.add("MESHES/a.nif", bytes_of("y")), Ba2Error);
  EXPECT_THROW(packer.add("", bytes_of("y")), Ba2Error);
  Ba2PackOptions bad;
  bad.version = 5;
  EXPECT_THROW(Ba2Packer{bad}, Ba2Error);
}

namespace {

radicle_ba2_pack_options c_options(int32_t share, uint64_t split) {
  return {RADICLE_BA2_GENERAL, 1u, 1, share, split};
}

std::vector<std::byte> c_part_bytes(const radicle_ba2_pack* pack, std::size_t index) {
  radicle_ba2_pack_part part{};
  EXPECT_EQ(radicle_ba2_pack_get_part(pack, index, &part), RADICLE_STATUS_OK);
  const auto* begin = reinterpret_cast<const std::byte*>(part.bytes);
  return std::vector<std::byte>(begin, begin + part.size);
}

}  // namespace

TEST_F(Ba2ReaderTest, CApiPackSharesDataAndRejectsBadInput) {
  const auto same = noise(4096, 7);
  const auto* raw = reinterpret_cast<const uint8_t*>(same.data());
  const radicle_ba2_pack_file files[] = {{"a/one.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"a/two.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED}};
  const auto shared = c_options(1, 0);
  const auto unshared = c_options(0, 0);
  radicle_ba2_pack* a = nullptr;
  radicle_ba2_pack* b = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files, 2, &shared, &a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_pack_files(files, 2, &unshared, &b), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_pack_part_count(a), 1u);
  radicle_ba2_pack_part part{};
  ASSERT_EQ(radicle_ba2_pack_get_part(a, 0, &part), RADICLE_STATUS_OK);
  EXPECT_EQ(part.file_count, 2u);
  EXPECT_EQ(part.shared_chunks, 1u);
  EXPECT_EQ(part.shared_bytes, same.size());
  EXPECT_EQ(c_part_bytes(b, 0).size() - c_part_bytes(a, 0).size(), same.size());

  const auto reader = Ba2Reader::open(write_file(data() / "CPack.ba2", c_part_bytes(a, 0)));
  EXPECT_EQ(reader.extract(*reader.find("a/one.bin")), same);
  EXPECT_EQ(reader.extract(*reader.find("a/two.bin")), same);
  EXPECT_EQ(radicle_ba2_pack_get_part(a, 1, &part), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_ba2_pack_destroy(a);
  radicle_ba2_pack_destroy(b);

  radicle_ba2_pack* none = nullptr;
  auto bad_version = shared;
  bad_version.version = 5;
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, &bad_version, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(none, nullptr);
  const radicle_ba2_pack_file twice[] = {{"a.bin", raw, 4, RADICLE_BA2_COMPRESS_AUTO},
                                         {"A.BIN", raw, 4, RADICLE_BA2_COMPRESS_AUTO}};
  EXPECT_EQ(radicle_ba2_pack_files(twice, 2, &shared, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_ba2_pack_file unknown[] = {{"a.bin", raw, 4, static_cast<radicle_ba2_compression>(9)}};
  EXPECT_EQ(radicle_ba2_pack_files(unknown, 1, &shared, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, nullptr, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_pack_files(files, 2, &shared, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(Ba2ReaderTest, CApiPackSplitsAtTheCapAndPartsReadBack) {
  std::vector<std::vector<std::byte>> blobs;
  std::vector<std::string> names;
  std::vector<radicle_ba2_pack_file> files;
  for (std::uint32_t i = 0; i < 6; ++i) {
    blobs.push_back(noise(3000, 100 + i));
    names.push_back("meshes/m" + std::to_string(i) + ".bin");
  }
  for (std::size_t i = 0; i < blobs.size(); ++i) {
    files.push_back({names[i].c_str(), reinterpret_cast<const uint8_t*>(blobs[i].data()), blobs[i].size(),
                     RADICLE_BA2_COMPRESS_STORED});
  }
  const auto options = c_options(1, 8000);
  radicle_ba2_pack* pack = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files.data(), files.size(), &options, &pack), RADICLE_STATUS_OK);
  const auto parts = radicle_ba2_pack_part_count(pack);
  ASSERT_GT(parts, 1u);
  std::size_t seen = 0;
  for (std::size_t i = 0; i < parts; ++i) {
    const auto bytes = c_part_bytes(pack, i);
    EXPECT_LE(bytes.size(), 8000u);
    const auto reader = Ba2Reader::open(write_file(data() / ("CSplit" + std::to_string(i) + ".ba2"), bytes));
    for (std::size_t j = 0; j < blobs.size(); ++j) {
      if (const auto index = reader.find(names[j])) {
        EXPECT_EQ(reader.extract(*index), blobs[j]);
        ++seen;
      }
    }
  }
  EXPECT_EQ(seen, blobs.size());
  radicle_ba2_pack_destroy(pack);
}

TEST_F(Ba2ReaderTest, CApiRepackSummaryAndIdenticalReport) {
  const auto same = noise(2048, 9);
  const auto* raw = reinterpret_cast<const uint8_t*>(same.data());
  const radicle_ba2_pack_file files[] = {{"x/a.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"x/b.bin", raw, same.size(), RADICLE_BA2_COMPRESS_STORED},
                                         {"x/c.bin", raw, 100, RADICLE_BA2_COMPRESS_STORED}};
  const auto unshared = c_options(0, 0);
  radicle_ba2_pack* pack = nullptr;
  ASSERT_EQ(radicle_ba2_pack_files(files, 3, &unshared, &pack), RADICLE_STATUS_OK);
  const auto path = write_file(data() / "CInfo.ba2", c_part_bytes(pack, 0));
  radicle_ba2_pack_destroy(pack);

  radicle_ba2* ba2 = nullptr;
  ASSERT_EQ(radicle_ba2_open(path.string().c_str(), &ba2), RADICLE_STATUS_OK);
  radicle_ba2_summary summary{};
  ASSERT_EQ(radicle_ba2_get_summary(ba2, &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.kind, RADICLE_BA2_GENERAL);
  EXPECT_EQ(summary.version, 1u);
  EXPECT_EQ(summary.entry_count, 3u);
  EXPECT_EQ(summary.chunk_count, 3u);
  EXPECT_EQ(summary.stored_chunks, 3u);
  EXPECT_EQ(summary.shared_chunks, 0u);

  radicle_ba2_identical* groups = nullptr;
  ASSERT_EQ(radicle_ba2_find_identical(ba2, &groups), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_ba2_identical_count(groups), 1u);
  radicle_ba2_identical_group group{};
  ASSERT_EQ(radicle_ba2_identical_get(groups, 0, &group), RADICLE_STATUS_OK);
  EXPECT_EQ(group.size, same.size());
  EXPECT_EQ(group.entry_count, 2u);
  radicle_ba2_identical_destroy(groups);
  radicle_ba2_close(ba2);

  const auto replacement = bytes_of("new");
  const radicle_ba2_edit edits[] = {
      {"x/a.bin", reinterpret_cast<const uint8_t*>(replacement.data()), replacement.size(), 0, RADICLE_BA2_COMPRESS_STORED},
      {"x/b.bin", nullptr, 0, 1, RADICLE_BA2_COMPRESS_AUTO},
      {"x/d.txt", reinterpret_cast<const uint8_t*>(replacement.data()), replacement.size(), 0, RADICLE_BA2_COMPRESS_AUTO}};
  const auto shared = c_options(1, 0);
  radicle_ba2_pack* edited = nullptr;
  ASSERT_EQ(radicle_ba2_repack(path.string().c_str(), edits, 3, &shared, &edited), RADICLE_STATUS_OK);
  const auto reader = Ba2Reader::open(write_file(data() / "CEdited.ba2", c_part_bytes(edited, 0)));
  radicle_ba2_pack_destroy(edited);
  EXPECT_EQ(reader.entries().size(), 3u);
  EXPECT_EQ(text_of(reader.extract(*reader.find("x/a.bin"))), "new");
  EXPECT_EQ(text_of(reader.extract(*reader.find("x/d.txt"))), "new");
  EXPECT_FALSE(reader.find("x/b.bin").has_value());

  const radicle_ba2_edit missing[] = {{"x/none.bin", nullptr, 0, 1, RADICLE_BA2_COMPRESS_AUTO}};
  EXPECT_EQ(radicle_ba2_repack(path.string().c_str(), missing, 1, &shared, &edited), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_ba2_repack(nullptr, edits, 3, &shared, &edited), RADICLE_STATUS_INVALID_ARGUMENT);

  int32_t compress = -1;
  ASSERT_EQ(radicle_ba2_path_should_compress("sound/fx/a.wav", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 0);
  ASSERT_EQ(radicle_ba2_path_should_compress("sound/fx/a.fuz", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 1);
  ASSERT_EQ(radicle_ba2_path_should_compress("meshes/a.nif", &compress), RADICLE_STATUS_OK);
  EXPECT_EQ(compress, 1);
}

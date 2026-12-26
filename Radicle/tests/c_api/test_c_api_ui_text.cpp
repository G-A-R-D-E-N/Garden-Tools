#include "fo4/c_api.h"
#include "fo4/c_api_ui_records.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace part_test_c_api_ui_text {
namespace {

std::vector<uint8_t> as_bytes(std::string_view text) {
  std::vector<uint8_t> out;
  for (const char c : text) out.push_back(static_cast<uint8_t>(c));
  return out;
}

std::vector<uint8_t> utf16(std::string_view ascii, bool big_endian) {
  std::vector<uint8_t> out;
  for (const char c : ascii) {
    const auto unit = static_cast<uint8_t>(c);
    out.push_back(big_endian ? 0 : unit);
    out.push_back(big_endian ? unit : 0);
  }
  return out;
}

std::vector<uint8_t> with_prefix(std::vector<uint8_t> prefix, const std::vector<uint8_t>& body) {
  prefix.insert(prefix.end(), body.begin(), body.end());
  return prefix;
}

std::vector<std::string> take(char** items, size_t count) {
  std::vector<std::string> out;
  for (size_t i = 0; i < count; ++i) out.emplace_back(items[i]);
  radicle_free_string_array(items, count);
  return out;
}

struct Pairs {
  std::vector<std::string> keys;
  std::vector<std::string> values;
};

Pairs translations(const std::vector<uint8_t>& bytes) {
  char** keys = nullptr;
  char** values = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_ui_translation_pairs(bytes.data(), bytes.size(), &keys, &values, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  return {take(keys, count), take(values, count)};
}

std::vector<std::string> credits(const std::vector<uint8_t>& bytes) {
  char** lines = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_ui_credits_lines(bytes.data(), bytes.size(), &lines, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  return take(lines, count);
}

std::vector<std::string> words(const std::vector<uint8_t>& bytes) {
  char** out = nullptr;
  size_t count = 0;
  EXPECT_EQ(radicle_ui_hacking_words(bytes.data(), bytes.size(), &out, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  return take(out, count);
}

TEST(UiTextFiles, TranslationsKeepFirstValueAndOnlyDollarKeyLines) {
  const auto pairs = translations(as_bytes("$Exit\tLeave\nnoise\n$Exit\tAgain\n\t$skip\tx\n$Key\tA\tB\r\n"));
  EXPECT_EQ(pairs.keys, (std::vector<std::string>{"$Exit", "$Key"}));
  EXPECT_EQ(pairs.values, (std::vector<std::string>{"Leave", "A\tB"}));
}

TEST(UiTextFiles, TranslationsDecodeUtf16ByByteOrderMark) {
  const auto le = with_prefix({0xFF, 0xFE}, utf16("$Stim\tStimpak\r\n", false));
  const auto be = with_prefix({0xFE, 0xFF}, utf16("$Stim\tStimpak\r\n", true));
  for (const auto& bytes : {le, be}) {
    const auto pairs = translations(bytes);
    EXPECT_EQ(pairs.keys, (std::vector<std::string>{"$Stim"}));
    EXPECT_EQ(pairs.values, (std::vector<std::string>{"Stimpak"}));
  }
}

TEST(UiTextFiles, TranslationsSkipUtf8ByteOrderMarkAndAcceptEmpty) {
  const auto pairs = translations(with_prefix({0xEF, 0xBB, 0xBF}, as_bytes("$A\tb\n")));
  EXPECT_EQ(pairs.keys, (std::vector<std::string>{"$A"}));
  EXPECT_EQ(pairs.values, (std::vector<std::string>{"b"}));
  EXPECT_TRUE(translations({}).keys.empty());
  EXPECT_TRUE(translations({}).values.empty());
}

TEST(UiTextFiles, CreditsDropFirstLineAndTrimCarriageReturns) {
  EXPECT_EQ(credits(as_bytes("HEADER\n<b>Line</b>\r\nTwo\n")),
            (std::vector<std::string>{"<b>Line</b>", "Two", ""}));
  EXPECT_EQ(credits(with_prefix({0xEF, 0xBB, 0xBF}, as_bytes("H\nX"))), (std::vector<std::string>{"X"}));
  EXPECT_EQ(credits(as_bytes("only\n")), (std::vector<std::string>{""}));
  EXPECT_TRUE(credits({}).empty());
}

TEST(UiTextFiles, CreditsReplaceAnInvalidUtf8SubpartOnce) {
  EXPECT_EQ(credits(as_bytes("H\n\xE2\x82" "A")), (std::vector<std::string>{"\xEF\xBF\xBD" "A"}));
}

TEST(UiTextFiles, HackingWordsUppercaseDedupeAndSkipNonLetters) {
  EXPECT_EQ(words(with_prefix({0xEF, 0xBB, 0xBF}, as_bytes("cold CORD\r\nhold\ncold  Fort\n4x bad\nit's ok\n"))),
            (std::vector<std::string>{"COLD", "CORD", "HOLD", "FORT", "BAD", "OK"}));
  EXPECT_TRUE(words({}).empty());
}

TEST(UiTextFiles, TranslationsDecodeUtf16SurrogatesAndReplaceUnpaired) {
  const auto head = utf16("$A\t", false);
  const auto units = [&](std::vector<uint8_t> unit_bytes) {
    auto bytes = with_prefix({0xFF, 0xFE}, head);
    bytes.insert(bytes.end(), unit_bytes.begin(), unit_bytes.end());
    return translations(bytes).values.at(0);
  };
  EXPECT_EQ(units({0x3D, 0xD8, 0x00, 0xDE}), "\xF0\x9F\x98\x80");
  EXPECT_EQ(units({0x3D, 0xD8, 0x41, 0x00}), "\xEF\xBF\xBD" "A");
  EXPECT_EQ(units({0x00, 0xDE, 0x41, 0x00}), "\xEF\xBF\xBD" "A");
  EXPECT_EQ(units({0x3D, 0xD8}), "\xEF\xBF\xBD");
  EXPECT_EQ(units({0x41, 0x00, 0x42}), "A\xEF\xBF\xBD");
}

TEST(UiTextFiles, HackingWordsFoldDotlessIAndLongSAndSkipInvalidUtf8) {
  EXPECT_EQ(words(as_bytes("k\xC4\xB1t \xC5\xBF" "and")), (std::vector<std::string>{"KIT", "SAND"}));
  EXPECT_EQ(words(as_bytes("ab\xFF" "cd ok caf\xC3\xA9 \xE2\x82")), (std::vector<std::string>{"OK"}));
}

}  // namespace
}  // namespace part_test_c_api_ui_text

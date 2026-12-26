#include <gtest/gtest.h>
#include <fo4/avm1/avm1.hpp>
#include <fo4/avm1/interpreter.hpp>
#include "avm1_test_helpers.hpp"
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace test_avm1_encode {
namespace {

using Bytes = std::vector<std::uint8_t>;
using fo4::avm1::Avm1Action;
using fo4::avm1::Avm1Branch;
using fo4::avm1::Avm1Status;
using fo4::avm1::Avm1Stream;

Avm1Stream decode(const Bytes& input) {
  std::vector<std::byte> bytes;
  for (const std::uint8_t value : input) {
    bytes.push_back(static_cast<std::byte>(value));
  }
  return fo4::avm1::decode_actions(bytes);
}

Bytes encode(const Avm1Stream& stream) {
  Bytes out;
  for (const std::byte value : fo4::avm1::encode_actions(stream)) {
    out.push_back(std::to_integer<std::uint8_t>(value));
  }
  return out;
}

Bytes encode_checked(const Avm1Stream& stream, Avm1Status& status) {
  Bytes out;
  for (const std::byte value : fo4::avm1::encode_actions_checked(stream, status)) {
    out.push_back(std::to_integer<std::uint8_t>(value));
  }
  return out;
}

Avm1Action single(std::uint8_t code) {
  Avm1Action action;
  action.code = code;
  return action;
}

Avm1Action raw_record(std::size_t size) {
  Avm1Action action;
  action.code = 0x83;
  action.payload = fo4::avm1::Avm1Raw{std::vector<std::byte>(size)};
  return action;
}

const Bytes kJumpOverPlayAndStop{0x99, 0x02, 0x00, 0x02, 0x00, 0x04, 0x06, 0x07, 0x00};

const Bytes kFunctionOfTry{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0E, 0x00, 0x8F, 0x09, 0x00, 0x01,
                           0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x65, 0x00, 0x04, 0x06, 0x00};

TEST(Avm1Encode, InsertedRecordBeforeAJumpTargetGrowsTheJumpOffset) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(std::get<Avm1Branch>(stream.actions[0].payload).target, 7u);
  stream.actions.insert(stream.actions.begin() + 3, single(0x04));
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x03, 0x00, 0x04, 0x06, 0x04, 0x07, 0x00}));
}

TEST(Avm1Encode, DeletedRecordInsideAJumpSpanShrinksTheJumpOffset) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  stream.actions.erase(stream.actions.begin() + 2);
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x01, 0x00, 0x04, 0x07, 0x00}));
}

TEST(Avm1Encode, DeletedJumpTargetRetargetsToTheNextSurvivingRecord) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  stream.actions.erase(stream.actions.begin() + 2, stream.actions.begin() + 4);
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x01, 0x00, 0x04, 0x00}));
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BranchUnresolved);
}

TEST(Avm1Encode, DeletedJumpTargetWithNoSurvivorRetargetsToTheStreamEnd) {
  const Bytes input{0x99, 0x02, 0x00, 0x02, 0x00, 0x06, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  stream.actions.erase(stream.actions.begin() + 1);
  stream.actions.erase(stream.actions.begin() + 2);
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x01, 0x00, 0x04}));
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BranchUnresolved);
}

TEST(Avm1Encode, BranchToAnErasedEndRecordStillTargetsTheStreamEnd) {
  const Bytes input{0x99, 0x02, 0x00, 0x02, 0x00, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.original_end, 7u);
  ASSERT_TRUE(fo4::avm1::erase_action(stream.actions, 2));
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::Ok);
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x01, 0x00, 0x04}));
}

TEST(Avm1Encode, BranchOffsetFieldIsIgnoredAndTheTargetDecidesTheDelta) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  std::get<Avm1Branch>(stream.actions[0].payload).offset = 100;
  EXPECT_EQ(encode(stream), kJumpOverPlayAndStop);
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::Ok);
}

TEST(Avm1Encode, EncodeCheckedReturnsTheBytesOfAValidStream) {
  const auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  Avm1Status status = Avm1Status::TooDeep;
  EXPECT_EQ(encode_checked(stream, status), kJumpOverPlayAndStop);
  EXPECT_EQ(status, Avm1Status::Ok);
}

TEST(Avm1Encode, EncodeCheckedReturnsNoBytesForABranchDeltaOutOfRange) {
  const Bytes input{0x99, 0x02, 0x00, 0x02, 0x00, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 1, raw_record(40000)));
  Avm1Status status = Avm1Status::Ok;
  EXPECT_TRUE(encode_checked(stream, status).empty());
  EXPECT_EQ(status, Avm1Status::BranchDeltaOutOfRange);
  EXPECT_EQ(encode(stream).size(), 40010u);
}

TEST(Avm1Encode, EncodeCheckedReturnsNoBytesForARecordOrBodyOver65535) {
  Avm1Status status = Avm1Status::Ok;
  Avm1Stream record_stream;
  record_stream.actions = {raw_record(70000)};
  EXPECT_TRUE(encode_checked(record_stream, status).empty());
  EXPECT_EQ(status, Avm1Status::SizeTooLarge);

  Avm1Action function;
  function.code = 0x9B;
  function.payload = fo4::avm1::Avm1Function{};
  function.body_records[0] = 2;
  Avm1Stream body_stream;
  body_stream.actions = {function, raw_record(40000), raw_record(40000)};
  status = Avm1Status::Ok;
  EXPECT_TRUE(encode_checked(body_stream, status).empty());
  EXPECT_EQ(status, Avm1Status::SizeTooLarge);
}

// Invariant: a stream whose decode failed must report that status, not an empty Ok encode.
TEST(Avm1Encode, EncodeCheckedRefusesAStreamWhoseDecodeFailed) {
  const Bytes input{0x04, 0x07};
  auto stream = decode(input);
  ASSERT_EQ(stream.status, Avm1Status::MissingEnd);
  Avm1Status status = Avm1Status::Ok;
  EXPECT_TRUE(encode_checked(stream, status).empty());
  EXPECT_EQ(status, Avm1Status::MissingEnd);
}

TEST(Avm1Encode, InsertedRecordIntoAnEmptyFunctionBodyGrowsItsBodySize) {
  const Bytes input{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.actions[0].body_records[0], 0u);
  ASSERT_TRUE(fo4::avm1::insert_action_into_body(stream.actions, 0, 0, 1, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x07, 0x00}));
}

TEST(Avm1Encode, InsertedRecordIntoAFinallyOnlyTryFillsTheFinallyBody) {
  const Bytes input{0x8F, 0x08, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.actions[0].body_records[1], 0u);
  ASSERT_TRUE(fo4::avm1::insert_action_into_body(stream.actions, 0, 1, 1, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x8F, 0x08, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00,
                                   0x00, 0x07, 0x00}));
}

// Invariant: insert_action_into_body must accept the index one past a non-empty body's last record.
TEST(Avm1Encode, InsertedRecordAppendsToTheEndOfANonEmptyTryBody) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.actions[1].body_records[0], 1u);
  ASSERT_TRUE(fo4::avm1::insert_action_into_body(stream.actions, 1, 0, 3, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x8F, 0x09,
                                   0x00, 0x01, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x65, 0x00,
                                   0x04, 0x07, 0x06, 0x00}));
}

// Invariant: insert_action_into_body must refuse an index outside the chosen slot's body.
TEST(Avm1Encode, InsertIntoABodyRefusesAnIndexOutsideItsSlot) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  EXPECT_FALSE(fo4::avm1::insert_action_into_body(stream.actions, 1, 1, 2, single(0x07)));
  EXPECT_EQ(stream.actions.size(), 5u);
  EXPECT_EQ(encode(stream), kFunctionOfTry);
}

// Invariant: insert_action_into_body must refuse a slot at or past the container's body_count.
TEST(Avm1Encode, InsertIntoABodyRefusesASlotPastTheBodyCount) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  EXPECT_FALSE(fo4::avm1::insert_action_into_body(stream.actions, 1, 2, 4, single(0x07)));
  EXPECT_EQ(stream.actions.size(), 5u);
  EXPECT_EQ(encode(stream), kFunctionOfTry);
}

// Invariant: insert_action_into_body must refuse a container_index whose record has no body.
TEST(Avm1Encode, InsertIntoABodyRefusesARecordThatIsNotAContainer) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  EXPECT_FALSE(fo4::avm1::insert_action_into_body(stream.actions, 2, 0, 3, single(0x07)));
  EXPECT_EQ(stream.actions.size(), 5u);
  EXPECT_EQ(encode(stream), kFunctionOfTry);
}

TEST(Avm1Encode, AppendAtTheListEndStaysOutsideABodyThatEndsThere) {
  Avm1Action function;
  function.code = 0x9B;
  function.payload = fo4::avm1::Avm1Function{};
  function.body_records[0] = 2;
  Avm1Stream stream;
  stream.actions = {function, single(0x04), single(0x06)};
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 3, single(0x07)));
  EXPECT_EQ(stream.actions[0].body_records[0], 2u);
  EXPECT_EQ(encode(stream), (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x06,
                                   0x07}));
}

TEST(Avm1Encode, ErasedRecordInsideNestedBodiesShrinksEveryEnclosingBody) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::erase_action(stream.actions, 2));
  EXPECT_EQ(encode(stream), (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0D, 0x00, 0x8F, 0x09,
                                   0x00, 0x01, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x65, 0x00,
                                   0x06, 0x00}));
}

TEST(Avm1Encode, InsertedRecordInsideADefineFunctionBodyGrowsItsBodySize) {
  const Bytes input{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x06, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.actions[0].body_records[0], 2u);
  stream.actions.insert(stream.actions.begin() + 3, single(0x07));
  stream.actions[0].body_records[0] = 3;
  EXPECT_EQ(encode(stream),
            (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x04, 0x06, 0x07, 0x00}));
}

TEST(Avm1Encode, InsertedRecordInsideACatchBodyGrowsOnlyTheCatchSize) {
  const Bytes input{0x8F, 0x09, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00,
                    0x65, 0x00, 0x04, 0x06, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(stream.actions[0].body_records[0], 1u);
  ASSERT_EQ(stream.actions[0].body_records[1], 1u);
  stream.actions.insert(stream.actions.begin() + 3, single(0x07));
  stream.actions[0].body_records[1] = 2;
  EXPECT_EQ(encode(stream), (Bytes{0x8F, 0x09, 0x00, 0x01, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00,
                                   0x65, 0x00, 0x04, 0x06, 0x07, 0x00}));
}

TEST(Avm1Encode, UneditedStreamsReencodeToTheirInputBytes) {
  const Bytes function_stream{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x06, 0x00};
  const Bytes try_stream{0x8F, 0x09, 0x00, 0x01, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00,
                         0x65, 0x00, 0x04, 0x06, 0x00};
  for (const Bytes& input : {kJumpOverPlayAndStop, function_stream, try_stream}) {
    const auto stream = decode(input);
    ASSERT_TRUE(stream.ok()) << stream.message;
    EXPECT_EQ(encode(stream), input);
    EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::Ok);
  }
}

TEST(Avm1Encode, InsertedRecordInsideANestedTryGrowsEveryEnclosingBody) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 2, single(0x07)));
  EXPECT_EQ(encode(stream),
            (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x0F, 0x00, 0x8F, 0x09, 0x00, 0x01,
                   0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x65, 0x00, 0x07, 0x04, 0x06, 0x00}));
}

TEST(Avm1Encode, ErasedContainerRecordTakesItsBodyRecordsWithIt) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::erase_action(stream.actions, 1));
  EXPECT_EQ(encode(stream), (Bytes{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}));
}

TEST(Avm1Encode, InsertedRecordInsideACatchByRegisterTryGrowsOnlyTheCatchBody) {
  const Bytes input{0x8F, 0x08, 0x00, 0x05, 0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x02,
                    0x04, 0x06, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 2, single(0x07)));
  EXPECT_EQ(encode(stream),
            (Bytes{0x8F, 0x08, 0x00, 0x05, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x02, 0x04,
                   0x07, 0x06, 0x00}));
}

TEST(Avm1Encode, InsertedRecordInsideAWithBodyGrowsTheWithBodySize) {
  const Bytes input{0x94, 0x02, 0x00, 0x01, 0x00, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 1, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x94, 0x02, 0x00, 0x02, 0x00, 0x07, 0x04, 0x00}));
}

TEST(Avm1Encode, JumpIntoAFunctionBodyFollowsTheBodyAfterAnInsert) {
  const Bytes input{0x99, 0x02, 0x00, 0x09, 0x00, 0x9B, 0x05, 0x00, 0x00, 0x00,
                    0x00, 0x02, 0x00, 0x04, 0x06, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(std::get<Avm1Branch>(stream.actions[0].payload).target, 14u);
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 3, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x0A, 0x00, 0x9B, 0x05, 0x00, 0x00, 0x00,
                                   0x00, 0x03, 0x00, 0x04, 0x07, 0x06, 0x00}));
}

TEST(Avm1Encode, BranchToTheOriginalStreamEndFollowsTheEndAfterAnInsert) {
  const Bytes input{0x99, 0x02, 0x00, 0x02, 0x00, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(std::get<Avm1Branch>(stream.actions[0].payload).target, 7u);
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 1, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x99, 0x02, 0x00, 0x03, 0x00, 0x07, 0x04, 0x00}));
}

TEST(Avm1Encode, NewRecordBeforeABranchToOffsetZeroLeavesTheBranchOnTheOffsetZeroRecord) {
  const Bytes input{0x99, 0x02, 0x00, 0xFB, 0xFF, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(std::get<Avm1Branch>(stream.actions[0].payload).target, 0u);
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 0, single(0x07)));
  EXPECT_EQ(encode(stream), (Bytes{0x07, 0x99, 0x02, 0x00, 0xFB, 0xFF, 0x04, 0x00}));
}

TEST(Avm1Encode, EraseAndInsertRefuseAnIndexPastTheList) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  const std::size_t size = stream.actions.size();
  EXPECT_FALSE(fo4::avm1::insert_action(stream.actions, size + 1, single(0x07)));
  EXPECT_FALSE(fo4::avm1::erase_action(stream.actions, size));
  EXPECT_EQ(stream.actions.size(), size);
}

TEST(Avm1Encode, ValidateRejectsABodyLargerThan65535Bytes) {
  Avm1Action function;
  function.code = 0x9B;
  function.payload = fo4::avm1::Avm1Function{};
  function.body_records[0] = 2;
  Avm1Stream stream;
  stream.actions = {function, raw_record(40000), raw_record(40000)};
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::SizeTooLarge);
}

TEST(Avm1Encode, ValidateRejectsABranchDeltaThatDoesNotFitInt16) {
  const Bytes input{0x99, 0x02, 0x00, 0x02, 0x00, 0x04, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_TRUE(fo4::avm1::insert_action(stream.actions, 1, raw_record(40000)));
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BranchDeltaOutOfRange);
}

TEST(Avm1Encode, ValidateRejectsABodyRecordCountPastTheList) {
  const Bytes input{0x9B, 0x05, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x06, 0x00};
  auto stream = decode(input);
  ASSERT_TRUE(stream.ok()) << stream.message;
  stream.actions[0].body_records[0] = 4;
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BodyRecordsPastEnd);
}

TEST(Avm1Encode, ValidateRejectsANestedBodyThatRunsPastItsParentRange) {
  auto stream = decode(kFunctionOfTry);
  ASSERT_TRUE(stream.ok()) << stream.message;
  stream.actions[1].body_records[0] = 2;
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BodyRecordsPastEnd);
}

// Invariant: validate_actions must return the decode status of a failed decode, not Ok.
TEST(Avm1Encode, ValidateReturnsTheDecodeStatusForAFailedDecode) {
  const Bytes input{0x81, 0x01, 0x00, 0x00};
  const auto stream = decode(input);
  ASSERT_EQ(stream.status, Avm1Status::Truncated);
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::Truncated);
}

// Invariant: validate_actions must keep returning Ok for a valid decoded stream.
TEST(Avm1Encode, ValidateReturnsOkForAValidDecodedStream) {
  const auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::Ok);
}

// Invariant: validate_actions must report BranchUnresolved after an erased branch target.
TEST(Avm1Encode, ValidateReportsBranchUnresolvedAfterTheTargetIsErased) {
  auto stream = decode(kJumpOverPlayAndStop);
  ASSERT_TRUE(stream.ok()) << stream.message;
  ASSERT_EQ(std::get<Avm1Branch>(stream.actions[0].payload).target, 7u);
  ASSERT_TRUE(fo4::avm1::erase_action(stream.actions, 3));
  EXPECT_EQ(fo4::avm1::validate_actions(stream), Avm1Status::BranchUnresolved);
}

}  // namespace
} // namespace test_avm1_encode

namespace test_avm1_timeline {
namespace {

using Bytes = std::vector<std::uint8_t>;
using fo4::avm1::Avm1DataKind;
using fo4::avm1::Avm1RunStatus;

using fo4::avm1_test_helpers::cat;

using fo4::avm1_test_helpers::append;

using fo4::avm1_test_helpers::rec;

Bytes le16(std::size_t value) {
  return Bytes{static_cast<std::uint8_t>(value & 0xFFu),
               static_cast<std::uint8_t>((value >> 8) & 0xFFu)};
}

using fo4::avm1_test_helpers::str;

using fo4::avm1_test_helpers::text_value;

using fo4::avm1_test_helpers::int_value;

using fo4::avm1_test_helpers::push;

using fo4::avm1_test_helpers::decode;

struct RecordingTimeline : fo4::avm1::Avm1TimelineHost {
  std::vector<std::string> calls;
  std::uint32_t frame{1};
  std::uint32_t frames{3};
  std::map<std::string, std::uint32_t> labels;
  fo4::avm1::Avm1Data last_value;

  void goto_frame(std::uint32_t target) override {
    calls.push_back("goto " + std::to_string(target));
    frame = target;
  }
  void play() override { calls.push_back("play"); }
  void stop() override { calls.push_back("stop"); }
  std::uint32_t current_frame() override {
    calls.push_back("current");
    return frame;
  }
  std::uint32_t total_frames() override {
    calls.push_back("total");
    return frames;
  }
  std::optional<std::uint32_t> frame_for_label(const std::string& label) override {
    calls.push_back("label " + label);
    const auto found = labels.find(label);
    if (found == labels.end()) {
      return std::nullopt;
    }
    return found->second;
  }
  fo4::avm1::Avm1Data get_property(std::uint8_t index) override {
    calls.push_back("get " + std::to_string(index));
    return fo4::avm1::Avm1Data{.kind = fo4::avm1::Avm1DataKind::Number, .number = 10.0 * index};
  }
  void set_property(std::uint8_t index, const fo4::avm1::Avm1Data& value) override {
    calls.push_back("set " + std::to_string(index));
    last_value = value;
  }
  void set_target(const std::string& path) override { calls.push_back("target " + path); }
};

fo4::avm1::Avm1Result execute_with_timeline(const Bytes& input, RecordingTimeline& timeline) {
  const auto stream = decode(input);
  EXPECT_TRUE(stream.ok()) << stream.message;
  return fo4::avm1::execute_actions(stream, 1000000, 0,
                                    fo4::avm1::Avm1Environment{.timeline = &timeline});
}

// Invariant: GotoFrame reads its wire frame as 0-based and Play and Stop leave the stack alone.
TEST(Avm1Timeline, GotoFramePlayAndStopCallTheHostOnceWithoutStackEffects) {
  RecordingTimeline timeline;
  const auto result = execute_with_timeline(
      cat({push({int_value(5)}), rec(0x81, le16(4)), rec(0x06, {}), rec(0x07, {}), rec(0x26, {}),
           Bytes{0x00}}),
      timeline);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"goto 5", "play", "stop"}));
  EXPECT_EQ(result.trace, (std::vector<std::string>{"5"}));
}

// Invariant: NextFrame and PreviousFrame make no goto at the last and first frames.
TEST(Avm1Timeline, NextAndPreviousFrameStayInsideTheTimeline) {
  RecordingTimeline timeline;
  const auto result = execute_with_timeline(
      cat({rec(0x04, {}), rec(0x04, {}), rec(0x04, {}), rec(0x05, {}), rec(0x05, {}), rec(0x05, {}),
           Bytes{0x00}}),
      timeline);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(timeline.calls,
            (std::vector<std::string>{"current", "total", "goto 2", "current", "total", "goto 3",
                                      "current", "total", "current", "goto 2", "current", "goto 1",
                                      "current"}));
}

// Invariant: GoToLabel with a label the host does not know is a no-op and the run continues.
TEST(Avm1Timeline, GoToLabelJumpsToAKnownLabelAndIgnoresAnUnknownOne) {
  RecordingTimeline timeline;
  timeline.labels["intro"] = 3;
  const auto result = execute_with_timeline(
      cat({rec(0x8C, str("intro")), rec(0x8C, str("missing")), Bytes{0x00}}), timeline);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(timeline.calls,
            (std::vector<std::string>{"label intro", "goto 3", "label missing"}));
}

void run_goto_frame_2(RecordingTimeline& timeline, const Bytes& target, const Bytes& flags) {
  const auto result = execute_with_timeline(
      cat({push({int_value(7), target}), rec(0x9F, flags), rec(0x26, {}), Bytes{0x00}}), timeline);
  EXPECT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(result.trace, (std::vector<std::string>{"7"}));
}

// Invariant: GotoFrame2 with the play bit pops a numeric frame and calls play before the goto.
TEST(Avm1Timeline, GotoFrame2NumericWithPlayPlaysBeforeTheGoto) {
  RecordingTimeline timeline;
  run_goto_frame_2(timeline, int_value(5), {0x01});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"play", "goto 5"}));
}

// Invariant: GotoFrame2 without the play bit stops, and its scene bias adds to a numeric frame.
TEST(Avm1Timeline, GotoFrame2NumericWithoutPlayStopsAndAddsSceneBias) {
  RecordingTimeline timeline;
  run_goto_frame_2(timeline, int_value(5), {0x02, 0x02, 0x00});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"stop", "goto 7"}));
}

// Invariant: GotoFrame2 jumps to a label the host knows, calling play before the goto.
TEST(Avm1Timeline, GotoFrame2LabelJumpsToItsFrame) {
  RecordingTimeline timeline;
  timeline.labels["intro"] = 3;
  run_goto_frame_2(timeline, text_value("intro"), {0x01});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"label intro", "play", "goto 3"}));
}

// Invariant: GotoFrame2 with a label the host does not know calls no play, stop or goto.
TEST(Avm1Timeline, GotoFrame2UnknownLabelIsANoOp) {
  RecordingTimeline timeline;
  run_goto_frame_2(timeline, text_value("missing"), {0x01});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"label missing"}));
}

// Invariant: GotoFrame2 drops a target path before its colon and resolves only the label after it.
TEST(Avm1Timeline, GotoFrame2ResolvesOnlyTheLabelAfterATargetPath) {
  RecordingTimeline timeline;
  timeline.labels["intro"] = 3;
  run_goto_frame_2(timeline, text_value("clip:intro"), {0x01});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"label intro", "play", "goto 3"}));
}

// Invariant: GotoFrame2 with a numeric frame that resolves to 0 makes no host call, even with the play bit.
TEST(Avm1Timeline, GotoFrame2NumericZeroIsANoOp) {
  RecordingTimeline timeline;
  run_goto_frame_2(timeline, int_value(0), {0x01});
  EXPECT_TRUE(timeline.calls.empty());
}

// Invariant: GotoFrame2 with the play bit clear stops, then goes to the label frame plus the scene bias.
TEST(Avm1Timeline, GotoFrame2LabelWithoutPlayStopsAndAddsSceneBias) {
  RecordingTimeline timeline;
  timeline.labels["intro"] = 3;
  run_goto_frame_2(timeline, text_value("intro"), {0x02, 0x02, 0x00});
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"label intro", "stop", "goto 5"}));
}

struct PropertyRow {
  const char* name;
  Bytes index;
  std::vector<std::string> calls;
  std::string value;
};

// Invariant: GetProperty pops its index and target path, pushes one value, and reads undefined for an index outside the standard set.
TEST(Avm1Timeline, GetPropertyMapsItsIndexAndPushesOneValue) {
  const std::vector<PropertyRow> rows = {
      {"_xscale as the integer 2", int_value(2), {"get 2"}, "20"},
      {"_name as the string \"13\"", text_value("13"), {"get 13"}, "130"},
      {"_yscale as the double 3.9, truncated to 3",
       Bytes{0x06, 0x33, 0x33, 0x0F, 0x40, 0x33, 0x33, 0x33, 0x33},
       {"get 3"},
       "30"},
      {"_target (11) is outside the slice", int_value(11), {}, "undefined"},
      {"a NaN index reads undefined", text_value("abc"), {}, "undefined"},
      {"a negative index reads undefined", int_value(0xFFFFFFFFu), {}, "undefined"},
  };
  for (const PropertyRow& row : rows) {
    SCOPED_TRACE(row.name);
    RecordingTimeline timeline;
    const auto result = execute_with_timeline(
        cat({push({int_value(7), text_value("clip"), row.index}), rec(0x22, {}), rec(0x26, {}),
             rec(0x26, {}), Bytes{0x00}}),
        timeline);
    ASSERT_TRUE(result.ok()) << result.message;
    EXPECT_EQ(timeline.calls, row.calls);
    EXPECT_EQ(result.trace, (std::vector<std::string>{row.value, "7"}));
  }
}

// Invariant: SetProperty pops three operands and never forwards a read-only or unsupported index to the host.
TEST(Avm1Timeline, SetPropertyPassesWritableIndicesAndSkipsReadOnlyOnes) {
  RecordingTimeline timeline;
  const auto result = execute_with_timeline(
      cat({push({int_value(7)}), push({text_value("clip"), int_value(0), int_value(42)}),
           rec(0x23, {}), push({text_value("clip"), int_value(4), int_value(9)}), rec(0x23, {}),
           push({text_value("clip"), int_value(5), int_value(9)}), rec(0x23, {}),
           push({text_value("clip"), int_value(11), int_value(9)}), rec(0x23, {}),
           push({text_value("clip"), int_value(13), text_value("hero")}), rec(0x23, {}),
           rec(0x26, {}), Bytes{0x00}}),
      timeline);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"set 0", "set 13"}));
  EXPECT_EQ(timeline.last_value.kind, Avm1DataKind::String);
  EXPECT_EQ(timeline.last_value.text, "hero");
  EXPECT_EQ(result.trace, (std::vector<std::string>{"7"}));

  RecordingTimeline numeric;
  const auto stored = execute_with_timeline(
      cat({push({text_value("clip"), int_value(0), int_value(42)}), rec(0x23, {}), Bytes{0x00}}),
      numeric);
  ASSERT_TRUE(stored.ok()) << stored.message;
  EXPECT_EQ(numeric.calls, (std::vector<std::string>{"set 0"}));
  EXPECT_EQ(numeric.last_value.kind, Avm1DataKind::Number);
  EXPECT_EQ(numeric.last_value.number, 42.0);
}

// Invariant: SetTarget passes its string operand to the host, an empty operand is the reset call, and the stack is untouched.
TEST(Avm1Timeline, SetTargetPassesItsPathAndAnEmptyPathResets) {
  RecordingTimeline timeline;
  const auto result = execute_with_timeline(
      cat({push({int_value(7)}), rec(0x8B, str("mc")), rec(0x8B, str("")), rec(0x26, {}),
           Bytes{0x00}}),
      timeline);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(timeline.calls, (std::vector<std::string>{"target mc", "target "}));
  EXPECT_EQ(result.trace, (std::vector<std::string>{"7"}));
}

// Invariant: SetTarget2 pops one operand and passes it to the host as a string, a number as its text form.
TEST(Avm1Timeline, SetTarget2PopsItsOperandAndCoercesItToAString) {
  const std::vector<std::pair<Bytes, std::string>> rows = {
      {text_value("mc"), "target mc"},
      {int_value(5), "target 5"},
      {text_value(""), "target "},
  };
  for (const auto& [value, call] : rows) {
    SCOPED_TRACE(call);
    RecordingTimeline timeline;
    const auto result = execute_with_timeline(
        cat({push({int_value(7), value}), rec(0x20, {}), rec(0x26, {}), Bytes{0x00}}), timeline);
    ASSERT_TRUE(result.ok()) << result.message;
    EXPECT_EQ(timeline.calls, (std::vector<std::string>{call}));
    EXPECT_EQ(result.trace, (std::vector<std::string>{"7"}));
  }
}

struct Refusal {
  Bytes input;
  std::string name;
};

// Invariant: a timeline opcode with no host refuses by name at its own offset and runs nothing.
TEST(Avm1Timeline, TimelineOpcodesAreRefusedByNameWithoutAHost) {
  const std::vector<Refusal> rows = {
      {rec(0x04, {}), "NextFrame (0x04)"},
      {rec(0x05, {}), "PreviousFrame (0x05)"},
      {rec(0x06, {}), "Play (0x06)"},
      {rec(0x07, {}), "Stop (0x07)"},
      {rec(0x81, le16(1)), "GotoFrame (0x81)"},
      {rec(0x8C, str("intro")), "GoToLabel (0x8C)"},
      {rec(0x9F, {0x01}), "GotoFrame2 (0x9F)"},
      {rec(0x22, {}), "GetProperty (0x22)"},
      {rec(0x23, {}), "SetProperty (0x23)"},
      {rec(0x20, {}), "SetTarget2 (0x20)"},
      {rec(0x8B, str("mc")), "SetTarget (0x8B)"},
  };
  for (const Refusal& row : rows) {
    SCOPED_TRACE(row.name);
    const auto stream = decode(cat({push({int_value(7)}), row.input, rec(0x26, {}), Bytes{0x00}}));
    ASSERT_TRUE(stream.ok()) << stream.message;
    const auto result = fo4::avm1::execute_actions(stream);
    EXPECT_EQ(result.status, Avm1RunStatus::Unsupported) << result.message;
    EXPECT_EQ(result.opcode, row.input[0]);
    EXPECT_NE(result.message.find(row.name), std::string::npos) << result.message;
    EXPECT_TRUE(result.trace.empty());
  }
}
}  // namespace
} // namespace test_avm1_timeline

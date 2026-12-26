#include "c_api_test_common.hpp"
#include "bgs_test_movies.hpp"
#include "fo4/c_api_swf.h"
#include "fo4/c_api_swf_svg.h"
#include "fo4/c_api_swf_verbs.h"
#include "swf_art_fixtures.hpp"
#include "swf_movie_builder.hpp"

#include <limits>

namespace part_test_c_api_swf_history {
namespace {

struct SwfDeleter {
  void operator()(radicle_swf* swf) const { radicle_swf_destroy(swf); }
};

using SwfHandle = std::unique_ptr<radicle_swf, SwfDeleter>;

struct HistoryDeleter {
  void operator()(radicle_swf_history* history) const { radicle_swf_history_destroy(history); }
};

using HistoryHandle = std::unique_ptr<radicle_swf_history, HistoryDeleter>;

struct FramesDeleter {
  void operator()(radicle_swf_frames* frames) const { radicle_swf_frames_destroy(frames); }
};

using FramesHandle = std::unique_ptr<radicle_swf_frames, FramesDeleter>;

std::vector<std::byte> fixture_movie() {
  return swf_character_test::movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {1, {}},
  });
}

SwfHandle open(const std::vector<std::byte>& bytes) {
  radicle_swf* raw = nullptr;
  EXPECT_EQ(radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                   bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return SwfHandle(raw);
}

HistoryHandle open_history(const SwfHandle& swf) {
  radicle_swf_history* raw = nullptr;
  EXPECT_EQ(radicle_swf_history_create(swf.get(), &raw), RADICLE_STATUS_OK)
      << radicle_last_error();
  return HistoryHandle(raw);
}

void plan_replacing(radicle_swf_tag_plan& plan, radicle_swf_tag_replacement& replacement,
                    std::size_t tag_index, const std::vector<std::uint8_t>& payload) {
  replacement = {};
  replacement.tag_index = tag_index;
  replacement.payload = payload.data();
  replacement.size = payload.size();
  plan = {};
  plan.replacements = &replacement;
  plan.replacement_count = 1;
}

std::vector<std::byte> history_bytes(const HistoryHandle& history) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_swf_history_write_bytes(history.get(), &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  std::vector<std::byte> out;
  if (bytes != nullptr) {
    out.assign(reinterpret_cast<const std::byte*>(bytes),
               reinterpret_cast<const std::byte*>(bytes) + size);
    radicle_free_bytes(bytes);
  }
  return out;
}

std::vector<std::byte> frame_label(std::string_view name) {
  swf_test::SwfBuilder body;
  body.text(name);
  return body.body;
}

std::vector<std::byte> edit_text_with_text() {
  swf_test::SwfBuilder body;
  body.u16(11);
  body.rect(0, 400, 0, 200, 12);
  body.u8(0x80);
  body.u8(0);
  body.text("variable");
  body.text("hello");
  return body.body;
}

std::vector<std::byte> place_without_matrix(std::uint16_t depth, std::uint16_t character) {
  swf_test::SwfBuilder body;
  body.u8(0x02);
  body.u16(depth);
  body.u16(character);
  return body.body;
}

std::vector<std::byte> place_with_matrix(std::uint16_t depth, std::uint16_t character) {
  swf_test::SwfBuilder body;
  body.u8(0x06);
  body.u16(depth);
  body.u16(character);
  swf_art_test::identity_matrix(body);
  return body.body;
}

radicle_swf_transform transform_of(double scale, double translate_x) {
  radicle_swf_transform transform{};
  transform.scale_x = scale;
  transform.scale_y = scale;
  transform.translate_x = translate_x;
  return transform;
}

std::string placement_json(const HistoryHandle& history) {
  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_swf_placement_list_json(history.get(), 0, &text, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  if (text == nullptr) return {};
  std::string out(reinterpret_cast<const char*>(text), size);
  radicle_free_bytes(text);
  return out;
}

std::vector<std::string> label_rows(const HistoryHandle& history) {
  char** rows = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_swf_frame_label_rows(history.get(), 0, &rows, &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  std::vector<std::string> out;
  for (std::size_t index = 0; index < count; ++index) out.emplace_back(rows[index]);
  radicle_free_string_array(rows, count);
  return out;
}

// Requires the root display list to hold one instance at depth on frame 0; the id comes from the frames API.
std::uint32_t root_instance_id(const HistoryHandle& history, std::uint16_t depth) {
  const auto swf = open(history_bytes(history));
  radicle_swf_frames* raw = nullptr;
  EXPECT_EQ(radicle_swf_frames_open(swf.get(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  const FramesHandle frames(raw);
  std::size_t count = 0;
  EXPECT_EQ(radicle_swf_frames_instance_count(frames.get(), 0, 0, &count), RADICLE_STATUS_OK);
  for (std::size_t index = 0; index < count; ++index) {
    radicle_swf_frames_instance instance{};
    EXPECT_EQ(radicle_swf_frames_instance_at(frames.get(), 0, 0, index, &instance),
              RADICLE_STATUS_OK);
    if (instance.depth == depth) return instance.instance_id;
  }
  ADD_FAILURE() << "no root instance at depth " << depth;
  return 0;
}

}  // namespace

TEST(CApiSwfHistory, AppliesUndoesAndRedoesWithARevisionCounter) {
  const auto movie = fixture_movie();
  const auto swf = open(movie);
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), 0u);
  EXPECT_EQ(history_bytes(history), movie);

  const std::vector<std::uint8_t> payload = {0x00};
  radicle_swf_tag_replacement replacement{};
  radicle_swf_tag_plan plan{};
  plan_replacing(plan, replacement, 1, payload);
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &plan, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_EQ(result.revision, 1u);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), 1u);
  const auto after_apply = history_bytes(history);
  EXPECT_NE(after_apply, movie);

  std::size_t count = 0;
  ASSERT_EQ(radicle_swf_history_undo_count(history.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.revision, 2u);
  EXPECT_EQ(history_bytes(history), movie);
  ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(history_bytes(history), after_apply);
  ASSERT_EQ(radicle_swf_history_redo_count(history.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("nothing to redo"), std::string::npos)
      << radicle_last_error();
}

TEST(CApiSwfHistory, ARefusedPlanLeavesTheRevisionAndBytesUnchanged) {
  const auto movie = fixture_movie();
  const auto swf = open(movie);
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  const std::vector<std::uint8_t> payload = {0x01};
  radicle_swf_plan_result result{};

  radicle_swf_tag_replacement good_replacement{};
  radicle_swf_tag_plan good{};
  plan_replacing(good, good_replacement, 1, payload);
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &good, &result), RADICLE_STATUS_OK);
  const auto before = history_bytes(history);
  const auto revision = radicle_swf_history_revision(history.get());

  radicle_swf_tag_replacement replacement{};
  replacement.tag_index = 99;
  replacement.payload = payload.data();
  replacement.size = payload.size();
  radicle_swf_tag_plan bad{};
  bad.replacements = &replacement;
  bad.replacement_count = 1;
  EXPECT_EQ(radicle_swf_history_apply(history.get(), &bad, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), revision);
  EXPECT_EQ(history_bytes(history), before);

  radicle_swf_tag_insertion insertion{};
  insertion.before_tag_index = 0;
  insertion.code = 0;
  radicle_swf_tag_plan bad_insert{};
  bad_insert.insertions = &insertion;
  bad_insert.insertion_count = 1;
  EXPECT_EQ(radicle_swf_history_apply(history.get(), &bad_insert, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), revision);
}

TEST(CApiSwfHistory, RemovesATopLevelTagAndRefusesTheEndTag) {
  const auto color = [](std::uint8_t value) {
    return std::vector<std::byte>{std::byte{value}, std::byte{value}, std::byte{value}};
  };
  const auto swf = open(swf_character_test::movie_of({{9, color(1)}, {9, color(2)}}));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);

  radicle_swf_tag_removal removal{};
  removal.tag_index = 0;
  radicle_swf_tag_plan plan{};
  plan.removals = &removal;
  plan.removal_count = 1;
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &plan, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_EQ(result.revision, 1u);
  EXPECT_EQ(history_bytes(history), swf_character_test::movie_of({{9, color(2)}}));

  removal.tag_index = 1;
  EXPECT_EQ(radicle_swf_history_apply(history.get(), &plan, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), 1u);
}

TEST(CApiSwfHistory, ResolvesFlatIndexesAgainstTheCurrentFile) {
  const auto color = [](std::uint8_t value) {
    return std::vector<std::byte>{std::byte{value}, std::byte{value}, std::byte{value}};
  };
  const std::vector<std::byte> sprite = {std::byte{7}, std::byte{0}, std::byte{1}, std::byte{0},
                                         std::byte{0x40}, std::byte{0}, std::byte{0}, std::byte{0}};
  const auto swf = open(swf_character_test::movie_of({{9, color(1)}, {9, color(2)}}));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);

  radicle_swf_tag_insertion insertion{};
  insertion.before_tag_index = 1;
  insertion.code = 39;
  insertion.payload = reinterpret_cast<const std::uint8_t*>(sprite.data());
  insertion.size = sprite.size();
  radicle_swf_tag_plan plan{};
  plan.insertions = &insertion;
  plan.insertion_count = 1;
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &plan, &result), RADICLE_STATUS_OK)
      << radicle_last_error();

  const std::vector<std::uint8_t> replacement_payload = {3, 3, 3};
  radicle_swf_tag_replacement replacement{};
  replacement.tag_index = 4;
  replacement.payload = replacement_payload.data();
  replacement.size = replacement_payload.size();
  plan = {};
  plan.replacements = &replacement;
  plan.replacement_count = 1;
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &plan, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(history_bytes(history),
            swf_character_test::movie_of({{9, color(1)}, {39, sprite}, {9, color(3)}}));
}

TEST(CApiSwfHistory, RestoreBringsBackTheRedoBranchAFailedEditDropped) {
  const auto movie = fixture_movie();
  const auto swf = open(movie);
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  radicle_swf_plan_result result{};
  EXPECT_EQ(radicle_swf_history_restore(history.get(), &result), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_history_checkpoint(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_history_restore(nullptr, &result), RADICLE_STATUS_INVALID_ARGUMENT);

  const std::vector<std::uint8_t> first_payload = {0x00};
  radicle_swf_tag_replacement first_replacement{};
  radicle_swf_tag_plan first{};
  plan_replacing(first, first_replacement, 1, first_payload);
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &first, &result), RADICLE_STATUS_OK);
  const auto after_first = history_bytes(history);
  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK);
  const auto revision = radicle_swf_history_revision(history.get());

  ASSERT_EQ(radicle_swf_history_checkpoint(history.get()), RADICLE_STATUS_OK) << radicle_last_error();
  const std::vector<std::uint8_t> second_payload = {0x01};
  radicle_swf_tag_replacement second_replacement{};
  radicle_swf_tag_plan second{};
  plan_replacing(second, second_replacement, 1, second_payload);
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &second, &result), RADICLE_STATUS_OK);
  std::size_t redo_count = 1;
  ASSERT_EQ(radicle_swf_history_redo_count(history.get(), &redo_count), RADICLE_STATUS_OK);
  EXPECT_EQ(redo_count, 0u);

  ASSERT_EQ(radicle_swf_history_restore(history.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_GT(result.revision, revision);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), result.revision);
  EXPECT_EQ(history_bytes(history), movie);
  std::size_t undo_count = 1;
  ASSERT_EQ(radicle_swf_history_undo_count(history.get(), &undo_count), RADICLE_STATUS_OK);
  EXPECT_EQ(undo_count, 0u);
  ASSERT_EQ(radicle_swf_history_redo_count(history.get(), &redo_count), RADICLE_STATUS_OK);
  EXPECT_EQ(redo_count, 1u);
  ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(history_bytes(history), after_first);

  EXPECT_EQ(radicle_swf_history_restore(history.get(), &result), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_swf_history_checkpoint(history.get()), RADICLE_STATUS_OK);
  const auto steady = radicle_swf_history_revision(history.get());
  ASSERT_EQ(radicle_swf_history_restore(history.get(), &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, steady);

  ASSERT_EQ(radicle_swf_history_checkpoint(history.get()), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_swf_history_apply(history.get(), &second, &result), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK);
  const auto undone = radicle_swf_history_revision(history.get());
  ASSERT_EQ(radicle_swf_history_restore(history.get(), &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, undone);
}

TEST(CApiSwfHistory, RejectsMissingArguments) {
  radicle_swf_history* history = nullptr;
  EXPECT_EQ(radicle_swf_history_create(nullptr, &history), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(history, nullptr);
  EXPECT_EQ(radicle_swf_history_revision(nullptr), 0u);
  std::size_t count = 1;
  EXPECT_EQ(radicle_swf_history_undo_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 0u);
}

// Constraint: an edit-text write and each frame-label verb must each be one history command that undo and redo replay.
TEST(CApiSwfVerbs, EditTextAndFrameLabelsUndoAndRedoAsOneHistory) {
  const auto movie = swf_character_test::movie_of({
      {37, edit_text_with_text()},
      {43, frame_label("start")},
      {1, {}},
  });
  const auto swf = open(movie);
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);

  const std::string_view bye = "bye";
  radicle_swf_edit_text_fields fields{};
  fields.has_text = 1;
  fields.text = reinterpret_cast<const std::uint8_t*>(bye.data());
  fields.text_size = bye.size();
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_edit_text_apply(history.get(), 0, &fields, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);

  radicle_swf_edit_text_info info{};
  std::uint8_t* text = nullptr;
  std::size_t text_size = 0;
  ASSERT_EQ(radicle_swf_edit_text_read(history.get(), 0, &info, &text, &text_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(text), text_size), "bye");
  EXPECT_EQ(info.character_id, 11);
  radicle_free_bytes(text);

  ASSERT_EQ(radicle_swf_frame_label_add(history.get(), 0, 0, "mid", &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(label_rows(history), (std::vector<std::string>{"0\t0\tstart", "1\t0\tmid"}));
  ASSERT_EQ(radicle_swf_frame_label_rename(history.get(), 0, 1, "late", &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(radicle_swf_frame_label_remove(history.get(), 0, 0, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(label_rows(history), (std::vector<std::string>{"0\t0\tlate"}));
  const auto final_bytes = history_bytes(history);

  std::size_t count = 0;
  ASSERT_EQ(radicle_swf_history_undo_count(history.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 4u);
  for (int step = 0; step < 4; ++step) {
    ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK)
        << radicle_last_error();
  }
  EXPECT_EQ(history_bytes(history), movie);
  EXPECT_EQ(label_rows(history), std::vector<std::string>{"0	0	start"});
  for (int step = 0; step < 4; ++step) {
    ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK)
        << radicle_last_error();
  }
  EXPECT_EQ(history_bytes(history), final_bytes);
}

// Constraint: a transform edit must move the placement list's matrix and undo must restore the authored list.
TEST(CApiSwfVerbs, TransformEditMovesThePlacementListAndUndoesIt) {
  const auto swf = open(swf_character_test::movie_of({
      {26, place_with_matrix(5, 7)},
      {1, {}},
  }));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  const auto before = placement_json(history);
  EXPECT_NE(before.find("\"depth\":5,\"character_id\":7,\"matrix\":{"), std::string::npos) << before;

  const radicle_swf_instance_transform edit{root_instance_id(history, 5), transform_of(2, 40)};
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_apply_instance_transforms(history.get(), 0, &edit, 1, &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  const auto moved = placement_json(history);
  EXPECT_NE(moved, before);
  EXPECT_NE(moved.find("\"scale_x\":2,\"scale_y\":2,"), std::string::npos) << moved;

  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(placement_json(history), before);
  ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(placement_json(history), moved);
}

// Constraint: a depth reassign and a keyframe must each be one history command, and the depth id must be the frames id.
TEST(CApiSwfVerbs, DepthReassignAndKeyframeUndoAndRedoThroughHistory) {
  const auto swf = open(swf_character_test::movie_of({
      {26, place_without_matrix(5, 7)},
      {1, {}},
      {1, {}},
  }));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  const auto before = placement_json(history);

  std::uint32_t moved_id = 0;
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_reassign_instance_depth(history.get(), 0, root_instance_id(history, 5), 9,
                                                &moved_id, &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_NE(moved_id, 0u);
  EXPECT_EQ(moved_id, root_instance_id(history, 9));
  const auto reassigned = placement_json(history);
  EXPECT_NE(reassigned.find("\"depth\":9"), std::string::npos) << reassigned;
  EXPECT_EQ(reassigned.find("\"depth\":5"), std::string::npos) << reassigned;

  const auto keyed = transform_of(2, 0);
  ASSERT_EQ(radicle_swf_insert_instance_transform_keyframe(history.get(), 1, moved_id, &keyed, &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  const auto keyframed = placement_json(history);
  EXPECT_NE(keyframed.find("\"scale_x\":2,"), std::string::npos) << keyframed;

  std::size_t count = 0;
  ASSERT_EQ(radicle_swf_history_undo_count(history.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK);
  EXPECT_EQ(placement_json(history), reassigned);
  ASSERT_EQ(radicle_swf_history_undo(history.get(), &result), RADICLE_STATUS_OK);
  EXPECT_EQ(placement_json(history), before);
  ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_swf_history_redo(history.get(), &result), RADICLE_STATUS_OK);
  EXPECT_EQ(placement_json(history), keyframed);
}

// Constraint: the edit-text verbs must take the flat index radicle_swf_tag_at reports and refuse a tag inside a DefineSprite. Regression: the verbs indexed the top-level tree with the flat index, so a DefineEditText past a sprite with children was read or written at the wrong position.
TEST(CApiSwfVerbs, EditTextAddressesTheFlatIndexPastADefineSprite) {
  const auto swf = open(swf_character_test::movie_of({
      {39, swf_character_test::sprite_payload(14, 1)},
      {37, edit_text_with_text()},
      {1, {}},
  }));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);

  radicle_swf_tag tag{};
  std::size_t flat = 0;
  while (radicle_swf_tag_at(swf.get(), flat, &tag) == RADICLE_STATUS_OK && tag.code != 37) {
    ++flat;
  }
  ASSERT_EQ(tag.code, 37);
  ASSERT_GT(flat, 1u);

  const std::string_view bye = "bye";
  radicle_swf_edit_text_fields fields{};
  fields.has_text = 1;
  fields.text = reinterpret_cast<const std::uint8_t*>(bye.data());
  fields.text_size = bye.size();
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_edit_text_apply(history.get(), flat, &fields, &result), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);

  radicle_swf_edit_text_info info{};
  std::uint8_t* text = nullptr;
  std::size_t text_size = 0;
  ASSERT_EQ(radicle_swf_edit_text_read(history.get(), flat, &info, &text, &text_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(text), text_size), "bye");
  radicle_free_bytes(text);

  EXPECT_EQ(radicle_swf_edit_text_read(history.get(), 1, &info, &text, &text_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("inside a DefineSprite"), std::string::npos)
      << radicle_last_error();
}

// Invariant: a depth reassign that inserts a RemoveObject2 must keep an unrelated long-header tag between them encoded as it was, not re-encoded short.
TEST(CApiSwfVerbs, DepthReassignKeepsAnUnrelatedLongHeaderTagInTheMiddle) {
  swf_test::SwfBuilder body;
  body.rect(0, 11000, 0, 8000, 15);
  body.u16(0x0C00);
  body.u16(1);
  body.tag(26, place_without_matrix(5, 7), false);
  body.tag(1);
  body.tag(43, frame_label("mid"), true);
  body.tag(26, place_without_matrix(5, 8), false);
  body.tag(1);
  body.tag(0);
  const auto swf = open(swf_test::wrap_body(body.body, 10, false, false));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);

  std::uint32_t moved_id = 0;
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_reassign_instance_depth(history.get(), 0, root_instance_id(history, 5), 9,
                                                &moved_id, &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_EQ(moved_id, root_instance_id(history, 9));

  swf_test::SwfBuilder expected;
  expected.tag(43, frame_label("mid"), true);
  const auto bytes = history_bytes(history);
  EXPECT_NE(std::search(bytes.begin(), bytes.end(), expected.body.begin(), expected.body.end()),
            bytes.end())
      << "the unrelated long-header frame label was re-encoded";
}

// Constraint: a refused verb must zero its result and out parameters and leave the revision and undo stack unchanged.
TEST(CApiSwfVerbs, RefusedVerbsClearTheirOutputsAndLeaveTheHistoryUntouched) {
  const auto swf = open(swf_character_test::movie_of({
      {37, edit_text_with_text()},
      {43, frame_label("start")},
      {1, {}},
  }));
  ASSERT_NE(swf, nullptr);
  const auto history = open_history(swf);
  ASSERT_NE(history, nullptr);
  std::uint8_t sentinel = 0;

  radicle_swf_edit_text_info info{};
  info.character_id = 9;
  std::uint8_t* text = &sentinel;
  std::size_t text_size = 7;
  EXPECT_EQ(radicle_swf_edit_text_read(history.get(), 1, &info, &text, &text_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(text_size, 0u);
  EXPECT_EQ(info.character_id, 0);
  EXPECT_NE(std::string(radicle_last_error()).find("not a decoded DefineEditText"), std::string::npos)
      << radicle_last_error();

  char** rows = reinterpret_cast<char**>(&sentinel);
  std::size_t count = 7;
  EXPECT_EQ(radicle_swf_frame_label_rows(history.get(), 9, &rows, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(rows, nullptr);
  EXPECT_EQ(count, 0u);

  radicle_swf_plan_result result{};
  const auto revision = radicle_swf_history_revision(history.get());
  EXPECT_EQ(radicle_swf_frame_label_remove(history.get(), 0, 5, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, revision);

  const radicle_swf_instance_transform edit{99, transform_of(2, 40)};
  EXPECT_EQ(radicle_swf_apply_instance_transforms(history.get(), 99, &edit, 1, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, revision);
  EXPECT_STRNE(radicle_last_error(), "");

  std::uint32_t moved = 77;
  EXPECT_EQ(radicle_swf_reassign_instance_depth(history.get(), 0, 999, 9, &moved, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(moved, 0u);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(radicle_swf_history_revision(history.get()), revision);
  ASSERT_EQ(radicle_swf_history_undo_count(history.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);

  EXPECT_EQ(radicle_swf_apply_instance_transforms(nullptr, 0, &edit, 1, &result),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, 0u);
}
}  // namespace part_test_c_api_swf_history

namespace part_test_c_api_swf_characters {
namespace {

struct SwfDeleter {
  void operator()(radicle_swf* swf) const { radicle_swf_destroy(swf); }
};

using SwfHandle = std::unique_ptr<radicle_swf, SwfDeleter>;

radicle_swf_info info_of(const radicle_swf* swf) {
  radicle_swf_info info{};
  EXPECT_EQ(radicle_swf_get_info(swf, &info), RADICLE_STATUS_OK) << radicle_last_error();
  return info;
}

SwfHandle open(const std::vector<std::byte>& bytes) {
  radicle_swf* raw = nullptr;
  EXPECT_EQ(radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                   bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return SwfHandle(raw);
}

TEST(CApiSwfCharacters, ListsEveryCharacterAndResolvesOneById) {
  const auto swf = open(swf_character_test::small_movie());
  ASSERT_NE(swf, nullptr);

  std::size_t count = 0;
  ASSERT_EQ(radicle_swf_character_count(swf.get(), &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_EQ(count, 2u);

  radicle_swf_character character{};
  ASSERT_EQ(radicle_swf_character_at(swf.get(), 0, &character), RADICLE_STATUS_OK);
  EXPECT_EQ(character.character_id, 5);
  EXPECT_EQ(character.kind, RADICLE_SWF_CHARACTER_SHAPE);
  EXPECT_EQ(character.has_bounds, 1);
  EXPECT_EQ(character.has_bitmap_size, 0);
  EXPECT_EQ(character.tag_index, 0u);
  EXPECT_EQ(character.bounds.x_max, 2000);
  ASSERT_NE(character.name, nullptr);
  EXPECT_EQ(std::string(character.name), "Game.Shape");
  ASSERT_NE(character.imported_from, nullptr);
  EXPECT_TRUE(std::string(character.imported_from).empty());

  ASSERT_EQ(radicle_swf_character_at(swf.get(), 1, &character), RADICLE_STATUS_OK);
  EXPECT_EQ(character.character_id, 11);
  EXPECT_EQ(character.kind, RADICLE_SWF_CHARACTER_EDIT_TEXT);
  EXPECT_EQ(character.bounds.y_max, 200);

  EXPECT_EQ(radicle_swf_character_at(swf.get(), 2, &character), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_character_at(swf.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_swf_character_by_id(swf.get(), 11, &character), RADICLE_STATUS_OK);
  EXPECT_EQ(character.character_id, 11);
  EXPECT_EQ(radicle_swf_character_by_id(swf.get(), 99, &character), RADICLE_STATUS_NOT_FOUND);
  EXPECT_NE(std::string(radicle_last_error()).find("not defined"), std::string::npos)
      << radicle_last_error();
}

TEST(CApiSwfCharacters, ReportsImportedCharactersWithTheirSourceMovie) {
  const auto swf = open(swf_character_test::every_kind_movie());
  ASSERT_NE(swf, nullptr);
  std::size_t count = 0;
  ASSERT_EQ(radicle_swf_character_count(swf.get(), &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(count, 13u);

  radicle_swf_character character{};
  ASSERT_EQ(radicle_swf_character_by_id(swf.get(), 20, &character), RADICLE_STATUS_OK);
  EXPECT_EQ(character.kind, RADICLE_SWF_CHARACTER_IMPORTED);
  EXPECT_EQ(character.tag_index, 13u);
  ASSERT_NE(character.imported_from, nullptr);
  EXPECT_EQ(std::string(character.imported_from), "Shared.swf");
  ASSERT_NE(character.imported_name, nullptr);
  EXPECT_EQ(std::string(character.imported_name), "FontA");

  ASSERT_EQ(radicle_swf_character_by_id(swf.get(), 34, &character), RADICLE_STATUS_NOT_FOUND);
}

TEST(CApiSwfCharacters, RefusesADuplicateIdButLeavesTheOtherGettersUsable) {
  const auto swf = open(swf_character_test::duplicate_movie());
  ASSERT_NE(swf, nullptr);

  std::size_t count = 1;
  EXPECT_EQ(radicle_swf_character_count(swf.get(), &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(count, 0u);
  EXPECT_NE(std::string(radicle_last_error()).find("defined twice"), std::string::npos)
      << radicle_last_error();
  EXPECT_EQ(info_of(swf.get()).tag_count, 4u);
}

TEST(CApiSwfCharacters, NamesNothingForANameTableEntryWithNoDefinition) {
  const auto swf = open(swf_character_test::unnamed_symbol_movie());
  ASSERT_NE(swf, nullptr);

  std::size_t count = 0;
  EXPECT_EQ(radicle_swf_character_count(swf.get(), &count), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(count, 1u);
}

// Regression: the SVG export must emit an <svg> document with a <path> for a filled shape, NUL-terminated past *out_size.
TEST(CApiSwfCharacters, ExportsAFilledShapeAsSvg) {
  const auto swf = open(swf_character_test::small_movie());
  ASSERT_NE(swf, nullptr);

  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_swf_shape_svg(swf.get(), 5, &text, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  ASSERT_NE(text, nullptr);
  const std::string svg(reinterpret_cast<const char*>(text), size);
  EXPECT_TRUE(svg.starts_with("<svg")) << svg;
  EXPECT_NE(svg.find("<path"), std::string::npos) << svg;
  EXPECT_EQ(text[size], 0);
  radicle_free_bytes(text);
}

// Regression: a non-shape id, an undefined id and null arguments must each refuse with every output cleared, never leaving a stale pointer or size.
TEST(CApiSwfCharacters, RefusesNonShapesAndNullArgumentsWithOutputsCleared) {
  const auto swf = open(swf_character_test::small_movie());
  ASSERT_NE(swf, nullptr);

  std::uint8_t sentinel = 0;
  std::uint8_t* text = &sentinel;
  std::size_t size = 7;
  EXPECT_EQ(radicle_swf_shape_svg(swf.get(), 11, &text, &size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(size, 0u);
  EXPECT_NE(std::string(radicle_last_error()).find("not a decoded shape"), std::string::npos)
      << radicle_last_error();

  text = &sentinel;
  size = 7;
  EXPECT_EQ(radicle_swf_shape_svg(swf.get(), 99, &text, &size), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(size, 0u);

  size = 7;
  EXPECT_EQ(radicle_swf_shape_svg(swf.get(), 5, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(size, 0u);
  text = &sentinel;
  size = 7;
  EXPECT_EQ(radicle_swf_shape_svg(nullptr, 5, &text, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(size, 0u);

  text = &sentinel;
  EXPECT_EQ(radicle_swf_shape_svg(swf.get(), 5, &text, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
}

TEST(CApiSwfCharacters, SymbolCountCountsTheSymbolClassEntriesOnly) {
  const auto swf = open(swf_character_test::every_kind_movie());
  ASSERT_NE(swf, nullptr);
  EXPECT_EQ(info_of(swf.get()).symbol_count, 2u);
  const auto small = open(swf_character_test::small_movie());
  ASSERT_NE(small, nullptr);
  EXPECT_EQ(info_of(small.get()).symbol_count, 1u);
}

TEST(CApiSwfCharacters, ExportCountCountsTheExportAssetsEntriesOnly) {
  const auto swf = open(swf_character_test::every_kind_movie());
  ASSERT_NE(swf, nullptr);
  EXPECT_EQ(info_of(swf.get()).export_count, 1u);
  const auto small = open(swf_character_test::small_movie());
  ASSERT_NE(small, nullptr);
  EXPECT_EQ(info_of(small.get()).export_count, 0u);
}

TEST(CApiSwfCharacters, ReadsEachGradientStopAndRefusesAnOutOfRangeOne) {
  const auto swf = open(swf_character_test::small_movie());
  ASSERT_NE(swf, nullptr);

  radicle_swf_gradient_stop stop{};
  ASSERT_EQ(radicle_swf_shape_fill_stop_at(swf.get(), 0, 1, 0, &stop), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(stop.ratio, 0);
  EXPECT_EQ(stop.color, 0xFFFF0000u);
  ASSERT_EQ(radicle_swf_shape_fill_stop_at(swf.get(), 0, 1, 1, &stop), RADICLE_STATUS_OK);
  EXPECT_EQ(stop.ratio, 255);
  EXPECT_EQ(stop.color, 0x800000FFu);

  stop.ratio = 9;
  stop.color = 1;
  EXPECT_EQ(radicle_swf_shape_fill_stop_at(swf.get(), 0, 1, 2, &stop), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(stop.ratio, 0);
  EXPECT_EQ(stop.color, 0u);
  EXPECT_EQ(radicle_swf_shape_fill_stop_at(swf.get(), 0, 0, 0, &stop), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_shape_fill_stop_at(nullptr, 0, 1, 0, &stop), RADICLE_STATUS_INVALID_ARGUMENT);
}

std::string owned_text(std::uint8_t* text, std::size_t size) {
  std::string out = text == nullptr ? std::string() : std::string(reinterpret_cast<const char*>(text), size);
  radicle_free_bytes(text);
  return out;
}

std::vector<std::byte> edit_text_movie(std::uint8_t flags1, std::uint8_t flags2) {
  swf_test::SwfBuilder body;
  body.u16(11);
  body.rect(0, 400, 0, 200, 12);
  body.u8(flags1);
  body.u8(flags2);
  body.text("var");
  if ((flags1 & 0x80u) != 0) body.text("hi");
  return swf_character_test::movie_of({{37, body.body}, {1, {}}});
}

// Regression: the C ABI must return the document the managed rescale and pad produced for the same input.
TEST(CApiSwfCharacters, RescalesAndPadsAnSvgDocument) {
  const std::string svg =
      "<svg viewBox=\"0 0 10 10\" width=\"10\" height=\"10\"><path fill=\"none\" stroke-width=\"1\" d=\"M10-10L20 0\"/></svg>";
  std::uint8_t rescaled = 0;
  std::uint8_t* text = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_swf_svg_rescale_stroked(reinterpret_cast<const std::uint8_t*>(svg.data()), svg.size(), 3.0, 1.0,
                                            &rescaled, &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(rescaled, 1);
  const std::string scaled = owned_text(text, size);
  EXPECT_EQ(scaled,
            "<svg viewBox=\"28.75 -11.25 32.5 12.5\" width=\"32.5\" height=\"12.5\"><path fill=\"none\" stroke-width=\"1\" d=\"M30 -10L60 0\"/></svg>");

  ASSERT_EQ(radicle_swf_svg_rescale_stroked(reinterpret_cast<const std::uint8_t*>(svg.data()), svg.size(), 2.0, 2.0,
                                            &rescaled, &text, &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(rescaled, 0);
  EXPECT_EQ(owned_text(text, size), svg);

  const std::string meter =
      "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-1.3 -1.3 202.6 27.6\" width=\"202.6\" height=\"27.6\"><path d=\"M0 0\"/></svg>";
  radicle_swf_svg_pad_info info{};
  ASSERT_EQ(radicle_swf_svg_pad(reinterpret_cast<const std::uint8_t*>(meter.data()), meter.size(), 2.0, &info, &text, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(info.padded, 1);
  EXPECT_NEAR(info.origin_x, -3.3, 1e-3);
  EXPECT_NEAR(info.origin_y, -3.3, 1e-3);
  EXPECT_NEAR(info.original_width, 202.6, 1e-3);
  EXPECT_NEAR(info.original_height, 27.6, 1e-3);
  EXPECT_EQ(info.pad, 2.0);
  EXPECT_EQ(owned_text(text, size),
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-3.3 -3.3 207 32\" width=\"207\" height=\"32\"><path d=\"M0 0\"/></svg>");

  EXPECT_EQ(radicle_swf_svg_pad(nullptr, 1, 2.0, &info, &text, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(text, nullptr);
  for (const double margin : {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN(), 2.0e9}) {
    EXPECT_EQ(radicle_swf_svg_pad(reinterpret_cast<const std::uint8_t*>(meter.data()), meter.size(), margin, &info, &text, &size),
              RADICLE_STATUS_INVALID_ARGUMENT)
        << margin;
    EXPECT_EQ(text, nullptr);
    EXPECT_EQ(info.padded, 0);
  }
  EXPECT_EQ(radicle_swf_svg_pad(nullptr, 0, 2.0, &info, &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(info.padded, 0);
  EXPECT_EQ(owned_text(text, size), "");
}

// Regression: the flag bits must decode to the booleans a layout row carries, with borrowed strings and a font class only when its flag is set.
TEST(CApiSwfCharacters, DecodesAnEditTextFieldsFlagsAndStrings) {
  const auto swf = open(edit_text_movie(0xE0, 0x4A));
  ASSERT_NE(swf, nullptr);
  radicle_swf_edit_text_decoded edit{};
  ASSERT_EQ(radicle_swf_edit_text_decoded_by_id(swf.get(), 11, &edit), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(edit.character_id, 11);
  EXPECT_EQ(edit.bounds.x_max, 400);
  EXPECT_EQ(edit.bounds.y_max, 200);
  EXPECT_EQ(edit.text.multiline, 1);
  EXPECT_EQ(edit.text.word_wrap, 1);
  EXPECT_EQ(edit.text.auto_size, 1);
  EXPECT_EQ(edit.text.html, 1);
  EXPECT_EQ(edit.text.border, 1);
  EXPECT_EQ(edit.text.has_layout, 0);
  EXPECT_EQ(edit.text.has_font_class, 0);
  EXPECT_EQ(std::string(edit.text.font_class), "");
  EXPECT_EQ(std::string(edit.text.variable), "var");
  EXPECT_EQ(std::string(edit.text.text), "hi");

  const auto plain = open(edit_text_movie(0x80, 0x00));
  ASSERT_NE(plain, nullptr);
  ASSERT_EQ(radicle_swf_edit_text_decoded_by_id(plain.get(), 11, &edit), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(edit.text.multiline, 0);
  EXPECT_EQ(edit.text.word_wrap, 0);
  EXPECT_EQ(edit.text.auto_size, 0);
  EXPECT_EQ(edit.text.html, 0);
  EXPECT_EQ(edit.text.border, 0);

  EXPECT_EQ(radicle_swf_edit_text_decoded_by_id(swf.get(), 99, &edit), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_edit_text_decoded_by_id(swf.get(), 11, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Regression: a field that names its font by class reports the class, the font facts and the layout block a layout row carries.
TEST(CApiSwfCharacters, DecodesAnEditTextFontClassAndLayout) {
  swf_test::SwfBuilder body;
  body.u16(11);
  body.rect(0, 400, 0, 200, 12);
  body.u8(0x85);
  body.u8(0xA0);
  body.u16(7);
  body.text("Face");
  body.u16(240);
  body.u8(1);
  body.u8(2);
  body.u8(3);
  body.u8(255);
  body.u8(1);
  body.u16(40);
  body.u16(60);
  body.u16(20);
  body.u16(100);
  body.text("v");
  body.text("x");
  const auto swf = open(swf_character_test::movie_of({{37, body.body}, {1, {}}}));
  ASSERT_NE(swf, nullptr);
  radicle_swf_edit_text_decoded edit{};
  ASSERT_EQ(radicle_swf_edit_text_decoded_by_id(swf.get(), 11, &edit), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(edit.text.has_font_class, 1);
  EXPECT_EQ(std::string(edit.text.font_class), "Face");
  EXPECT_EQ(edit.text.has_font_id, 1);
  EXPECT_EQ(edit.text.font_id, 7);
  EXPECT_EQ(edit.text.has_font_height, 1);
  EXPECT_EQ(edit.text.font_height, 12.0);
  EXPECT_EQ(edit.text.has_color, 1);
  EXPECT_EQ(edit.text.color, 0xFF010203u);
  EXPECT_EQ(edit.text.has_layout, 1);
  EXPECT_EQ(edit.text.align, 1);
  EXPECT_EQ(edit.text.left_margin, 2.0);
  EXPECT_EQ(edit.text.right_margin, 3.0);
  EXPECT_EQ(edit.text.indent, 1.0);
  EXPECT_EQ(edit.text.leading, 5.0);
  EXPECT_EQ(std::string(edit.text.variable), "v");
  EXPECT_EQ(std::string(edit.text.text), "x");
}

// Regression: a glyph exports as an SVG sized by its outline at the asked size, and every case without an outline area is NOT_FOUND.
TEST(CApiSwfCharacters, ExportsAGlyphAsSvgAndRefusesOneWithoutAnOutline) {
  const auto swf = open(swf_character_test::movie_of({{75, swf_test::font3_payload(3, "Face")}, {1, {}}}));
  ASSERT_NE(swf, nullptr);
  radicle_swf_glyph_svg_info info{};
  radicle_swf_glyph_svg_params params{20.0, 0.0, 0};
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, &params, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info.text, nullptr);
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 1, &params, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 1, 0, &params, &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 99, 0, &params, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, nullptr, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  for (const double bad : {0.0, -20.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
    radicle_swf_glyph_svg_params refused{bad, 0.0, 0};
    EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, &refused, &info), RADICLE_STATUS_INVALID_ARGUMENT) << bad;
    EXPECT_EQ(info.text, nullptr);
  }
  radicle_swf_glyph_svg_params nan_advance{20.0, std::numeric_limits<double>::quiet_NaN(), 1};
  EXPECT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, &nan_advance, &info), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_swf_shape_record records[5]{};
  records[0].kind = RADICLE_SWF_RECORD_MOVE;
  records[1].kind = RADICLE_SWF_RECORD_STYLE_CHANGE;
  records[1].fill1 = 1;
  records[2].kind = RADICLE_SWF_RECORD_STRAIGHT_EDGE;
  records[2].x = 2048;
  records[3].kind = RADICLE_SWF_RECORD_STRAIGHT_EDGE;
  records[3].y = 2048;
  records[4].kind = RADICLE_SWF_RECORD_STRAIGHT_EDGE;
  records[4].x = -2048;
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_font_replace_glyph(swf.get(), 0, 0, 1, 0, records, 5, &result), RADICLE_STATUS_OK)
      << radicle_last_error();

  ASSERT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, &params, &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(owned_text(info.text, info.text_size),
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 2 2\" width=\"2\" height=\"2\"><path fill=\"#fff\" fill-rule=\"evenodd\" d=\"M0 0L2 0L2 2L0 2Z\"/></svg>");
  EXPECT_EQ(info.advance, 2.0);
  EXPECT_NEAR(info.ascent, 800.0 * 20.0 / 20480.0, 1e-9);
  params = {20.0, 0.65, 1};
  ASSERT_EQ(radicle_swf_font_glyph_svg(swf.get(), 0, 0, &params, &info), RADICLE_STATUS_OK);
  radicle_free_bytes(info.text);
  EXPECT_NEAR(info.advance, 13.0, 1e-9);
}

}  // namespace
}  // namespace part_test_c_api_swf_characters

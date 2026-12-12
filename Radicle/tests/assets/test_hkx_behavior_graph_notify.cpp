#include "hkx_behavior_edit_support.hpp"

#include <gtest/gtest.h>

using namespace fo4::test::hkx;

// Regression: a state's enter and exit notify events carry sound names as string payloads, so the payload text must survive the read.
TEST(HkxBehaviorGraphModel, ReadsStateNotifyEventsWithTheirStringPayloads) {
  BehaviorFixtureOptions options;
  options.notify_events = true;
  const HkxGraphModel model = decode_ok(options);
  ASSERT_EQ(model.notifies.size(), 3U);
  EXPECT_EQ(model.notifies[0].state, 0U);
  EXPECT_FALSE(model.notifies[0].exit);
  EXPECT_EQ(model.notifies[0].event_id, 2);
  EXPECT_EQ(model.notifies[0].payload, "LoopSound");
  EXPECT_EQ(model.notifies[1].state, 0U);
  EXPECT_EQ(model.notifies[1].event_id, 1);
  EXPECT_TRUE(model.notifies[1].payload.empty());
  EXPECT_EQ(model.notifies[2].state, 1U);
  EXPECT_TRUE(model.notifies[2].exit);
  EXPECT_EQ(model.notifies[2].event_id, 0);
  EXPECT_TRUE(model.notifies[2].payload.empty());
  EXPECT_TRUE(model.pointer_faults.empty());
  EXPECT_TRUE(decode_ok().notifies.empty());
}

// Regression: a notify list pointer that lands on another class must be reported, not silently drop the state's sounds.
TEST(HkxBehaviorGraphModel, WrongClassNotifyListIsAPointerFault) {
  BehaviorFixtureOptions options;
  options.wrong_class_notify = true;
  const HkxGraphModel model = decode_ok(options);
  EXPECT_TRUE(model.notifies.empty());
  ASSERT_EQ(model.pointer_faults.size(), 1U);
  EXPECT_TRUE(model.pointer_faults[0].wrong_class);
}

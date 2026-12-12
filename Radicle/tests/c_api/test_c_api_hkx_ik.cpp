#include "fo4/c_api_hkx.h"
#include "fo4/c_api_hkx_behavior.h"
#include "fo4/hkx/ik.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

using namespace fo4::test::hkx;

namespace {

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

HkxHandle open_hkx(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string text(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}

template <typename T>
void write_at(std::vector<std::byte>& data, std::size_t at, T value) {
  std::memcpy(data.data() + at, &value, sizeof value);
}

void write_vec4(std::vector<std::byte>& data, std::size_t at, float x, float y, float z, float w) {
  write_at<float>(data, at, x);
  write_at<float>(data, at + 4, y);
  write_at<float>(data, at + 8, z);
  write_at<float>(data, at + 12, w);
}

std::size_t append_text(std::vector<std::byte>& data, const std::string& text) {
  const std::size_t at = data.size();
  for (char ch : text) data.push_back(static_cast<std::byte>(ch));
  data.push_back(std::byte{0});
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
  return at;
}

std::size_t align16(std::vector<std::byte>& data) {
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
  return data.size();
}

std::size_t layout_size(const char* name) {
  return fo4::hkx::find_layout(name)->size;
}

std::uint32_t layout_sig(const char* name) {
  return fo4::hkx::find_layout(name)->signature;
}

std::vector<std::byte> build_ik_packfile() {
  std::vector<std::byte> names;
  std::vector<std::byte> data;
  std::vector<std::uint32_t> local;
  std::vector<std::uint32_t> virtuals;

  auto add_object = [&](const char* cls) -> std::size_t {
    const std::size_t off = align16(data);
    const std::uint32_t name_at = add_class_name(names, layout_sig(cls), cls);
    virtuals.push_back(static_cast<std::uint32_t>(off));
    virtuals.push_back(0u);
    virtuals.push_back(name_at);
    data.resize(off + layout_size(cls), std::byte{0});
    return off;
  };

  const std::size_t foot_drv = add_object("hkbFootIkDriverInfo");
  write_at<float>(data, foot_drv + member_at("hkbFootIkDriverInfo", "raycastDistanceUp"), 0.5f);
  write_at<float>(data, foot_drv + member_at("hkbFootIkDriverInfo", "raycastDistanceDown"), 0.8f);
  write_at<std::uint8_t>(data, foot_drv + member_at("hkbFootIkDriverInfo", "lockFeetWhenPlanted"), 1u);
  const std::size_t drv_leg_at = align16(data);
  const std::size_t drv_leg_sz = layout_size("hkbFootIkDriverInfoLeg");
  data.resize(drv_leg_at + drv_leg_sz, std::byte{0});
  write_vec4(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "kneeAxisLS"), 0.0f, 0.0f, 1.0f, 0.0f);
  write_at<float>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "maxKneeAngleDegrees"), 165.0f);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "hipIndex"), 10);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "kneeIndex"), 11);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "ankleIndex"), 12);
  link(local, foot_drv + member_at("hkbFootIkDriverInfo", "legs"), drv_leg_at);
  set_count(data, foot_drv + member_at("hkbFootIkDriverInfo", "legs"), 1);

  const std::size_t foot_ctl = add_object("hkbFootIkControlsModifier");
  const std::size_t foot_ctl_name = append_text(data, "FootControls");
  link(local, foot_ctl + member_at("hkbNode", "name"), foot_ctl_name);
  write_at<std::uint8_t>(data, foot_ctl + member_at("hkbModifier", "enable"), 1u);
  const std::size_t ctl_gains = foot_ctl + member_at("hkbFootIkControlsModifier", "controlData") +
                                member_at("hkbFootIkControlData", "gains");
  write_at<float>(data, ctl_gains + member_at("hkbFootIkGains", "onOffGain"), 0.75f);
  const std::size_t ctl_leg_at = align16(data);
  data.resize(ctl_leg_at + layout_size("hkbFootIkControlsModifierLeg"), std::byte{0});
  write_vec4(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "groundPosition"), 1.0f, 2.0f, 3.0f, 0.0f);
  write_at<float>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "verticalError"), -0.15f);
  write_at<std::uint8_t>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "hitSomething"), 1u);
  write_at<std::uint8_t>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "enabled"), 1u);
  link(local, foot_ctl + member_at("hkbFootIkControlsModifier", "legs"), ctl_leg_at);
  set_count(data, foot_ctl + member_at("hkbFootIkControlsModifier", "legs"), 1);

  const std::size_t look = add_object("hkbLookAtModifier");
  const std::size_t look_name = append_text(data, "HeadLook");
  link(local, look + member_at("hkbNode", "name"), look_name);
  write_at<std::uint8_t>(data, look + member_at("hkbModifier", "enable"), 1u);
  write_vec4(data, look + member_at("hkbLookAtModifier", "targetWS"), 4.0f, 5.0f, 6.0f, 0.0f);
  write_at<float>(data, look + member_at("hkbLookAtModifier", "onGain"), 0.25f);
  write_at<float>(data, look + member_at("hkbLookAtModifier", "limitAngleDegrees"), 70.0f);
  write_at<std::int16_t>(data, look + member_at("hkbLookAtModifier", "headIndex"), 20);
  write_at<std::int16_t>(data, look + member_at("hkbLookAtModifier", "neckIndex"), 19);
  write_at<std::uint8_t>(data, look + member_at("hkbLookAtModifier", "isOn"), 1u);

  const std::size_t bs_look = add_object("BSLookAtModifier");
  const std::size_t bs_name = append_text(data, "BSHeadAim");
  link(local, bs_look + member_at("hkbNode", "name"), bs_name);
  write_at<std::uint8_t>(data, bs_look + member_at("hkbModifier", "enable"), 1u);
  write_at<std::uint8_t>(data, bs_look + member_at("BSLookAtModifier", "additive"), 1u);
  write_at<float>(data, bs_look + member_at("BSLookAtModifier", "onGain"), 0.4f);
  write_vec4(data, bs_look + member_at("BSLookAtModifier", "targetLocation"), 7.0f, 8.0f, 9.0f, 0.0f);
  const std::size_t root_at = bs_look + member_at("BSLookAtModifier", "rootBone");
  write_at<std::int16_t>(data, root_at + member_at("BSLookAtModifierBoneData", "index"), 5);
  write_at<std::uint8_t>(data, root_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);

  const std::size_t bs_bone_sz = layout_size("BSLookAtModifierBoneData");
  const std::size_t body_at = align16(data);
  data.resize(body_at + bs_bone_sz, std::byte{0});
  write_at<std::int16_t>(data, body_at + member_at("BSLookAtModifierBoneData", "index"), 21);
  write_at<float>(data, body_at + member_at("BSLookAtModifierBoneData", "limitAngleDegrees"), 45.0f);
  write_at<std::uint8_t>(data, body_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);
  link(local, bs_look + member_at("BSLookAtModifier", "bones"), body_at);
  set_count(data, bs_look + member_at("BSLookAtModifier", "bones"), 1);

  const std::size_t eye_at = align16(data);
  data.resize(eye_at + bs_bone_sz, std::byte{0});
  write_at<std::int16_t>(data, eye_at + member_at("BSLookAtModifierBoneData", "index"), 22);
  write_at<std::uint8_t>(data, eye_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);
  link(local, bs_look + member_at("BSLookAtModifier", "eyeBones"), eye_at);
  set_count(data, bs_look + member_at("BSLookAtModifier", "eyeBones"), 1);

  const std::size_t hand_drv = add_object("hkbHandIkDriverInfo");
  write_at<std::int8_t>(data, hand_drv + member_at("hkbHandIkDriverInfo", "fadeInOutCurve"), 2);
  const std::size_t hand_at = align16(data);
  data.resize(hand_at + layout_size("hkbHandIkDriverInfoHand"), std::byte{0});
  write_at<float>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "maxElbowAngleDegrees"), 140.0f);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "shoulderIndex"), 30);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "elbowIndex"), 31);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "wristIndex"), 32);
  write_at<std::uint8_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "enforceEndPosition"), 1u);
  const std::size_t frame_name = append_text(data, "RHandGrip");
  link(local, hand_at + member_at("hkbHandIkDriverInfoHand", "localFrameName"), frame_name);
  link(local, hand_drv + member_at("hkbHandIkDriverInfo", "hands"), hand_at);
  set_count(data, hand_drv + member_at("hkbHandIkDriverInfo", "hands"), 1);

  const std::size_t hand_ctl = add_object("hkbHandIkControlsModifier");
  const std::size_t hand_ctl_name = append_text(data, "RightHandIk");
  link(local, hand_ctl + member_at("hkbNode", "name"), hand_ctl_name);
  write_at<std::uint8_t>(data, hand_ctl + member_at("hkbModifier", "enable"), 1u);
  const std::size_t ctl_hand_at = align16(data);
  data.resize(ctl_hand_at + layout_size("hkbHandIkControlsModifierHand"), std::byte{0});
  const std::size_t ctl_hand_data = ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "controlData");
  write_vec4(data, ctl_hand_data + member_at("hkbHandIkControlData", "targetPosition"), 0.1f, 0.2f, 0.3f, 0.0f);
  write_at<float>(data, ctl_hand_data + member_at("hkbHandIkControlData", "transformOnFraction"), 0.9f);
  write_at<float>(data, ctl_hand_data + member_at("hkbHandIkControlData", "fadeInDuration"), 0.25f);
  write_at<std::int32_t>(data, ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "handIndex"), 1);
  write_at<std::uint8_t>(data, ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "enable"), 1u);
  link(local, hand_ctl + member_at("hkbHandIkControlsModifier", "hands"), ctl_hand_at);
  set_count(data, hand_ctl + member_at("hkbHandIkControlsModifier", "hands"), 1);

  return build_packfile({
      TestSection{"__classnames__", std::move(names), {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, std::move(virtuals)},
  });
}

}  // namespace

TEST(CApiHkxIk, DecodesFootLookAtAndHandIkBlocksThroughCAbi) {
  const auto bytes = build_ik_packfile();
  const auto hkx = open_hkx(bytes);
  ASSERT_NE(hkx, nullptr);

  radicle_hkx_ik_summary summary{};
  ASSERT_EQ(radicle_hkx_ik_read_summary(hkx.get(), &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.foot_ik_driver_count, 1U);
  EXPECT_EQ(summary.foot_ik_leg_count, 1U);
  EXPECT_EQ(summary.foot_ik_controls_count, 1U);
  EXPECT_EQ(summary.foot_ik_control_leg_count, 1U);
  EXPECT_EQ(summary.look_at_count, 1U);
  EXPECT_EQ(summary.bs_look_at_count, 1U);
  EXPECT_EQ(summary.bs_look_at_bone_count, 3U);
  EXPECT_EQ(summary.hand_ik_driver_count, 1U);
  EXPECT_EQ(summary.hand_ik_hand_count, 1U);
  EXPECT_EQ(summary.hand_ik_controls_count, 1U);
  EXPECT_EQ(summary.hand_ik_control_hand_count, 1U);

  radicle_hkx_foot_ik_driver_info foot_drv{};
  ASSERT_EQ(radicle_hkx_foot_ik_driver_read(hkx.get(), 0, &foot_drv), RADICLE_STATUS_OK);
  EXPECT_EQ(foot_drv.kind, 0);
  EXPECT_FLOAT_EQ(foot_drv.raycast_distance_up, 0.5f);
  EXPECT_FLOAT_EQ(foot_drv.raycast_distance_down, 0.8f);
  EXPECT_EQ(foot_drv.lock_feet_when_planted, 1);
  EXPECT_EQ(foot_drv.leg_count, 1U);

  radicle_hkx_foot_ik_leg_info leg{};
  ASSERT_EQ(radicle_hkx_foot_ik_leg_read(hkx.get(), 0, &leg), RADICLE_STATUS_OK);
  EXPECT_EQ(leg.hip_index, 10);
  EXPECT_EQ(leg.knee_index, 11);
  EXPECT_EQ(leg.ankle_index, 12);
  EXPECT_FLOAT_EQ(leg.knee_axis_ls[2], 1.0f);
  EXPECT_FLOAT_EQ(leg.max_knee_angle_degrees, 165.0f);

  radicle_hkx_foot_ik_controls_info foot_ctl{};
  ASSERT_EQ(radicle_hkx_foot_ik_controls_read(hkx.get(), 0, &foot_ctl), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(foot_ctl.gains.on_off_gain, 0.75f);
  uint8_t* name_bytes = nullptr;
  size_t name_size = 0;
  ASSERT_EQ(radicle_hkx_foot_ik_controls_name(hkx.get(), 0, &name_bytes, &name_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name_bytes, name_size), "FootControls");

  radicle_hkx_foot_ik_control_leg_info ctl_leg{};
  ASSERT_EQ(radicle_hkx_foot_ik_control_leg_read(hkx.get(), 0, &ctl_leg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(ctl_leg.ground_position[1], 2.0f);
  EXPECT_FLOAT_EQ(ctl_leg.vertical_error, -0.15f);
  EXPECT_EQ(ctl_leg.hit_something, 1);

  radicle_hkx_look_at_info look{};
  ASSERT_EQ(radicle_hkx_look_at_read(hkx.get(), 0, &look), RADICLE_STATUS_OK);
  EXPECT_EQ(look.head_index, 20);
  EXPECT_EQ(look.neck_index, 19);
  EXPECT_FLOAT_EQ(look.target_ws[0], 4.0f);
  EXPECT_FLOAT_EQ(look.limit_angle_degrees, 70.0f);
  EXPECT_EQ(look.is_on, 1);

  radicle_hkx_bs_look_at_info bs_look{};
  ASSERT_EQ(radicle_hkx_bs_look_at_read(hkx.get(), 0, &bs_look), RADICLE_STATUS_OK);
  EXPECT_EQ(bs_look.additive, 1);
  EXPECT_FLOAT_EQ(bs_look.on_gain, 0.4f);
  EXPECT_FLOAT_EQ(bs_look.target_location[2], 9.0f);
  EXPECT_EQ(bs_look.bone_count, 3U);

  radicle_hkx_bs_look_at_bone_info bs_bone{};
  ASSERT_EQ(radicle_hkx_bs_look_at_bone_read(hkx.get(), 1, &bs_bone), RADICLE_STATUS_OK);
  EXPECT_EQ(bs_bone.role, 1);
  EXPECT_EQ(bs_bone.bone_index, 21);
  EXPECT_FLOAT_EQ(bs_bone.limit_angle_degrees, 45.0f);

  radicle_hkx_hand_ik_hand_info hand{};
  ASSERT_EQ(radicle_hkx_hand_ik_hand_read(hkx.get(), 0, &hand), RADICLE_STATUS_OK);
  EXPECT_EQ(hand.shoulder_index, 30);
  EXPECT_EQ(hand.elbow_index, 31);
  EXPECT_EQ(hand.wrist_index, 32);
  EXPECT_EQ(hand.enforce_end_position, 1);
  ASSERT_EQ(radicle_hkx_hand_ik_hand_local_frame_name(hkx.get(), 0, &name_bytes, &name_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name_bytes, name_size), "RHandGrip");

  radicle_hkx_hand_ik_control_hand_info ctl_hand{};
  ASSERT_EQ(radicle_hkx_hand_ik_control_hand_read(hkx.get(), 0, &ctl_hand), RADICLE_STATUS_OK);
  EXPECT_EQ(ctl_hand.hand_index, 1);
  EXPECT_EQ(ctl_hand.enable, 1);
  EXPECT_FLOAT_EQ(ctl_hand.target_position[2], 0.3f);
  EXPECT_FLOAT_EQ(ctl_hand.transform_on_fraction, 0.9f);
  EXPECT_FLOAT_EQ(ctl_hand.fade_in_duration, 0.25f);
}

TEST(CApiHkxIk, ReportsNotFoundWithoutIkAndRejectsOutOfRange) {
  const auto empty_pack = single_object_packfile("hkbBehaviorGraphStringData", 0x12345678u, filled(64, std::byte{0}), {});
  const auto hkx = open_hkx(empty_pack);
  ASSERT_NE(hkx, nullptr);
  radicle_hkx_ik_summary summary{};
  EXPECT_EQ(radicle_hkx_ik_read_summary(hkx.get(), &summary), RADICLE_STATUS_NOT_FOUND);

  const auto ik_pack = open_hkx(build_ik_packfile());
  radicle_hkx_foot_ik_leg_info leg{};
  EXPECT_EQ(radicle_hkx_foot_ik_leg_read(ik_pack.get(), 99, &leg), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_ik_read_summary(nullptr, &summary), RADICLE_STATUS_INVALID_ARGUMENT);
}

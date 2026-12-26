#include "../swf/swf_frame_control.hpp"

#if defined(RADICLE_HAS_AVM1)
#include <fo4/avm1/avm1.hpp>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::swf::detail {

#if defined(RADICLE_HAS_AVM1)
namespace {

constexpr std::uint8_t kNextFrame = 0x04;
constexpr std::uint8_t kPreviousFrame = 0x05;
constexpr std::uint8_t kPlay = 0x06;
constexpr std::uint8_t kStop = 0x07;
constexpr std::uint8_t kGotoFrame = 0x81;
constexpr std::uint8_t kGotoFrame2 = 0x9F;
constexpr std::uint8_t kGoToLabel = 0x8C;
constexpr std::uint8_t kCall = 0x9E;

// A call must inline one level only, so a frame calling itself still terminates.
constexpr std::size_t kMaxCallDepth = 1;

constexpr std::array<std::uint8_t, 10> kUnmodelledFlow{0x20, 0x8A, 0x8B, 0x8D, 0x8E,
                                                       0x8F, 0x94, 0x99, 0x9B, 0x9D};

std::optional<std::uint8_t> first_unmodelled_flow(const std::vector<avm1::Avm1Action>& actions) {
  for (const avm1::Avm1Action& action : actions) {
    if (std::find(kUnmodelledFlow.begin(), kUnmodelledFlow.end(), action.code) !=
        kUnmodelledFlow.end()) {
      return action.code;
    }
  }
  return std::nullopt;
}

std::string hex_byte(std::uint8_t value) {
  constexpr char kDigits[] = "0123456789ABCDEF";
  std::string out = "0x00";
  out[2] = kDigits[(value >> 4) & 0x0Fu];
  out[3] = kDigits[value & 0x0Fu];
  return out;
}

std::string timeline_label(std::uint16_t sprite_id) {
  return sprite_id == 0 ? "root timeline" : "sprite " + std::to_string(sprite_id);
}

void emit_warning(std::vector<SwfFrameControlWarning>* warnings, std::uint16_t timeline_id,
                  std::uint32_t frame, std::uint8_t opcode, bool is_init_action,
                  std::string message) {
  if (warnings == nullptr) {
    return;
  }
  warnings->push_back(
      SwfFrameControlWarning{timeline_id, frame, opcode, is_init_action, std::move(message)});
}

std::optional<double> number_of(const avm1::Avm1Value& value) {
  switch (value.type) {
    case avm1::Avm1ValueType::Float:
      return std::bit_cast<float>(value.float_bits);
    case avm1::Avm1ValueType::Double:
      return std::bit_cast<double>(value.double_bits);
    case avm1::Avm1ValueType::Integer:
      return static_cast<double>(value.integer);
    default:
      return std::nullopt;
  }
}

std::optional<std::uint32_t> frame_number(double value) {
  if (!(value >= 1.0 && value <= 65535.0 && std::floor(value) == value)) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(value);
}

using LabelMap = std::map<std::string, std::uint32_t>;

struct CollectedTimeline {
  std::vector<std::vector<avm1::Avm1Action>> frame_actions;
  LabelMap labels;
};

std::string frame_label_of(const SwfTag& tag) {
  std::string label;
  for (const std::byte byte : tag.payload) {
    if (byte == std::byte{0}) {
      break;
    }
    label.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
  }
  return label;
}

CollectedTimeline collect_actions(const std::vector<SwfTag>& tags, std::uint16_t sprite_id,
                                  std::vector<SwfFrameControlWarning>* warnings) {
  CollectedTimeline out;
  std::vector<avm1::Avm1Action> current;
  for (const SwfTag& tag : tags) {
    if (tag.code == tag::kShowFrame) {
      out.frame_actions.push_back(std::move(current));
      current.clear();
      continue;
    }
    if (tag.code == tag::kFrameLabel) {
      // A label must address the frame it opens, so it indexes the frames collected so far.
      out.labels.emplace(frame_label_of(tag),
                         static_cast<std::uint32_t>(out.frame_actions.size()));
      continue;
    }
    if (tag.code != tag::kDoAction || !tag.action) {
      continue;
    }
    const auto frame = static_cast<std::uint32_t>(out.frame_actions.size());
    const auto bytes =
        std::span<const std::byte>(tag.payload).subspan(tag.action->offset, tag.action->size);
    const avm1::Avm1Stream stream = avm1::decode_actions(bytes);
    if (!stream.ok()) {
      emit_warning(warnings, sprite_id, frame, 0, false,
                   "skipped DoAction on " + timeline_label(sprite_id) + " frame " +
                       std::to_string(frame) + ": AVM1 action stream failed to decode");
      continue;
    }
    if (const auto unmodelled = first_unmodelled_flow(stream.actions); unmodelled.has_value()) {
      emit_warning(warnings, sprite_id, frame, *unmodelled, false,
                   "skipped DoAction on " + timeline_label(sprite_id) + " frame " +
                       std::to_string(frame) + ": unmodelled AVM1 control-flow opcode " +
                       hex_byte(*unmodelled));
      continue;
    }
    current.insert(current.end(), stream.actions.begin(), stream.actions.end());
  }
  if (out.frame_actions.empty()) {
    out.frame_actions.push_back(std::move(current));
  }
  return out;
}

std::optional<std::uint32_t> call_target_frame(const avm1::Avm1Value& value,
                                               const LabelMap& labels) {
  if (value.type == avm1::Avm1ValueType::String) {
    const auto found = labels.find(value.text);
    if (found == labels.end()) {
      return std::nullopt;
    }
    return found->second;
  }
  const auto number = number_of(value);
  const auto frame = number ? frame_number(*number) : std::nullopt;
  if (!frame) {
    return std::nullopt;
  }
  return *frame - 1;
}

void append_controls(const std::vector<avm1::Avm1Action>& actions,
                     const CollectedTimeline& timeline, std::size_t depth,
                     std::vector<FrameControl>& out, std::size_t& budget) {
  const avm1::Avm1Action* previous = nullptr;
  for (const avm1::Avm1Action& action : actions) {
    switch (action.code) {
      case kStop:
        out.push_back({FrameControlKind::stop, 0});
        break;
      case kPlay:
        out.push_back({FrameControlKind::play, 0});
        break;
      case kNextFrame:
        out.push_back({FrameControlKind::next, 0});
        break;
      case kPreviousFrame:
        out.push_back({FrameControlKind::previous, 0});
        break;
      case kGotoFrame:
        if (const auto* jump = std::get_if<avm1::Avm1Frame>(&action.payload)) {
          out.push_back({FrameControlKind::go_to, jump->frame});
          out.push_back({FrameControlKind::stop, 0});
        }
        break;
      case kGoToLabel: {
        // A label jump must land where the display list lands, so it resolves through the same map.
        const auto* text = std::get_if<avm1::Avm1Text>(&action.payload);
        const auto found =
            text == nullptr ? timeline.labels.end() : timeline.labels.find(text->text);
        if (found != timeline.labels.end()) {
          out.push_back({FrameControlKind::go_to, found->second});
          out.push_back({FrameControlKind::stop, 0});
        }
        break;
      }
      case kCall: {
        // A call must run the target frame inline, so a shared routine takes effect.
        const auto* push =
            previous == nullptr ? nullptr : std::get_if<avm1::Avm1Push>(&previous->payload);
        if (push == nullptr || push->values.empty() || depth >= kMaxCallDepth) {
          break;
        }
        const auto target = call_target_frame(push->values.back(), timeline.labels);
        if (!target || *target >= timeline.frame_actions.size()) {
          break;
        }
        const std::vector<avm1::Avm1Action>& body = timeline.frame_actions[*target];
        // A call must walk its whole body or do nothing, so the walk stays inside the budget.
        if (body.size() > budget) {
          break;
        }
        budget -= body.size();
        append_controls(body, timeline, depth + 1, out, budget);
        break;
      }
      case kGotoFrame2: {
        const auto* jump = std::get_if<avm1::Avm1GotoFrame2>(&action.payload);
        const auto* push =
            previous == nullptr ? nullptr : std::get_if<avm1::Avm1Push>(&previous->payload);
        if (jump == nullptr || jump->scene_bias.has_value() || push == nullptr ||
            push->values.empty()) {
          break;
        }
        const auto number = number_of(push->values.back());
        const auto frame = number ? frame_number(*number) : std::nullopt;
        if (!frame) {
          break;
        }
        out.push_back({FrameControlKind::go_to, *frame - 1});
        out.push_back(
            {(jump->flags & 1) != 0 ? FrameControlKind::play : FrameControlKind::stop, 0});
        break;
      }
      default:
        break;
    }
    previous = &action;
  }
}

}  // namespace

using InitActionStreams = std::vector<std::vector<avm1::Avm1Action>>;

struct InitActionIndex {
  std::map<std::uint16_t, InitActionStreams> streams;
  std::map<std::uint16_t, std::size_t> decode_failures;
};

FrameControls collect_frame_controls(const std::vector<SwfTag>& tags, const InitActionIndex* init,
                                     std::uint16_t sprite_id, std::size_t& budget,
                                     std::vector<SwfFrameControlWarning>* warnings) {
  CollectedTimeline collected = collect_actions(tags, sprite_id, warnings);
  static const InitActionStreams kNoInit;
  const InitActionStreams* streams = &kNoInit;
  if (init != nullptr) {
    const auto failed = init->decode_failures.find(sprite_id);
    if (failed != init->decode_failures.end()) {
      for (std::size_t count = 0; count < failed->second; ++count) {
        emit_warning(warnings, sprite_id, 0, 0, true,
                     "skipped DoInitAction on " + timeline_label(sprite_id) +
                         ": AVM1 action stream failed to decode");
      }
    }
    const auto found = init->streams.find(sprite_id);
    if (found != init->streams.end()) {
      streams = &found->second;
    }
  }
  // Init actions must run once at instantiation, before the sprite's first frame.
  std::vector<avm1::Avm1Action> init_actions;
  for (const auto& stream : *streams) {
    if (const auto unmodelled = first_unmodelled_flow(stream); unmodelled.has_value()) {
      emit_warning(warnings, sprite_id, 0, *unmodelled, true,
                   "skipped DoInitAction on " + timeline_label(sprite_id) +
                       ": unmodelled AVM1 control-flow opcode " + hex_byte(*unmodelled));
      continue;
    }
    init_actions.insert(init_actions.end(), stream.begin(), stream.end());
  }
  FrameControls frames;
  bool first = true;
  for (const auto& actions : collected.frame_actions) {
    std::vector<FrameControl> current;
    if (first && !init_actions.empty()) {
      append_controls(init_actions, collected, 0, current, budget);
      current.push_back({FrameControlKind::init_barrier, 0});
    }
    first = false;
    append_controls(actions, collected, 0, current, budget);
    frames.push_back(std::move(current));
  }
  return frames;
}

std::shared_ptr<const InitActionIndex> collect_init_actions(const std::vector<SwfTag>& tags) {
  auto out = std::make_shared<InitActionIndex>();
  for (const SwfTag& tag : tags) {
    // By invariant the sprite id lives on the action; only DefineSprite sets the tag-level id.
    if (tag.code != tag::kDoInitAction || !tag.action) {
      continue;
    }
    const auto bytes =
        std::span<const std::byte>(tag.payload).subspan(tag.action->offset, tag.action->size);
    const avm1::Avm1Stream stream = avm1::decode_actions(bytes);
    if (!stream.ok()) {
      ++out->decode_failures[tag.action->sprite_id];
      continue;
    }
    out->streams[tag.action->sprite_id].push_back(stream.actions);
  }
  return out;
}
#else
struct InitActionIndex {};

FrameControls collect_frame_controls(const std::vector<SwfTag>& tags, const InitActionIndex*,
                                     std::uint16_t, std::size_t&,
                                     std::vector<SwfFrameControlWarning>*) {
  const auto frames = std::count_if(tags.begin(), tags.end(),
                                    [](const SwfTag& tag) { return tag.code == tag::kShowFrame; });
  return FrameControls(std::max<std::size_t>(static_cast<std::size_t>(frames), 1));
}

std::shared_ptr<const InitActionIndex> collect_init_actions(const std::vector<SwfTag>&) {
  return std::make_shared<const InitActionIndex>();
}
#endif

}  // namespace fo4::swf::detail

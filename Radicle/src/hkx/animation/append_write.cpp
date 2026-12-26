#include "fo4/hkx/animation.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/hkx/layout.hpp"
#include "../write_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::hkx {
namespace {

using namespace fo4::binary::raw;
using namespace detail;

constexpr std::size_t kLocalEntry = 8;
constexpr std::size_t kMaxAppendGrowth = 15;
constexpr std::size_t kQsTransformSize = 48;
constexpr std::size_t kQsRotationOffset = 16;
constexpr std::size_t kQsScaleOffset = 32;
constexpr std::size_t kMaxAnimationSamples = 1u << 20;
constexpr std::int32_t kInterleavedType = 1;
constexpr std::int32_t kSplineType = 3;
constexpr std::uint32_t kArrayFlag = 0x80000000u;

void put_int(std::vector<std::byte>& bytes, std::size_t at, std::int32_t value) {
  std::memcpy(bytes.data() + at, &value, sizeof value);
}

void put_float(std::vector<std::byte>& bytes, std::size_t at, float value) {
  const auto bits = std::bit_cast<std::uint32_t>(value);
  std::memcpy(bytes.data() + at, &bits, sizeof bits);
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  const auto at = out.size();
  out.resize(at + sizeof value);
  write_u32(out, at, value);
}

struct MemberSlot {
  const HkxClassLayout* layout;
  std::string_view name;
  std::size_t* target;
};

bool resolve_members(std::span<const MemberSlot> slots) {
  for (const auto& slot : slots) {
    const auto offset = find_member_offset(*slot.layout, slot.name);
    if (!offset) return false;
    *slot.target = *offset;
  }
  return true;
}

std::optional<std::size_t> packfile_table_offset(std::span<const std::byte> source, const HkxPackfile& packfile) {
  const auto table_at = kPackfileHeaderSize + read_u16(source, kSectionTableOffsetAt);
  if (table_at > source.size() || (source.size() - table_at) / kSectionHeaderSize < packfile.sections.size()) {
    return std::nullopt;
  }
  return table_at;
}

void write_array_header(std::vector<std::byte>& bytes, std::size_t field_at, std::size_t count) {
  put_int(bytes, field_at + 8, static_cast<std::int32_t>(count));
  put_int(bytes, field_at + 12, static_cast<std::int32_t>(kArrayFlag | static_cast<std::uint32_t>(count)));
}

void append_u32_array(HkxSection& data, std::size_t field_at, std::span<const std::uint32_t> values) {
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto run = data.data.size();
  data.data.resize(run + values.size() * sizeof(std::uint32_t), std::byte{0});
  for (std::size_t i = 0; i < values.size(); ++i) {
    put_int(data.data, run + i * sizeof(std::uint32_t), static_cast<std::int32_t>(values[i]));
  }
  write_array_header(data.data, field_at, values.size());
  data.local_fixups.push_back({static_cast<std::uint32_t>(field_at), static_cast<std::uint32_t>(run)});
}

void append_byte_array(HkxSection& data, std::size_t field_at, std::span<const std::byte> values) {
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto run = data.data.size();
  data.data.insert(data.data.end(), values.begin(), values.end());
  write_array_header(data.data, field_at, values.size());
  data.local_fixups.push_back({static_cast<std::uint32_t>(field_at), static_cast<std::uint32_t>(run)});
}

struct InterleavedLayout {
  const HkxClassLayout* interleaved = nullptr;
  std::size_t type = 0;
  std::size_t duration = 0;
  std::size_t tracks = 0;
  std::size_t float_tracks = 0;
  std::size_t annotations = 0;
  std::size_t transforms = 0;
  std::size_t floats = 0;
};

std::optional<InterleavedLayout> resolve_interleaved_layout() {
  const HkxClassLayout* base = find_layout("hkaAnimation");
  const HkxClassLayout* interleaved = find_layout("hkaInterleavedUncompressedAnimation");
  if (base == nullptr || interleaved == nullptr) return std::nullopt;
  InterleavedLayout out;
  out.interleaved = interleaved;
  const std::array<MemberSlot, 7> slots = {{
      {base, "type", &out.type},
      {base, "duration", &out.duration},
      {base, "numberOfTransformTracks", &out.tracks},
      {base, "numberOfFloatTracks", &out.float_tracks},
      {base, "annotationTracks", &out.annotations},
      {interleaved, "transforms", &out.transforms},
      {interleaved, "floats", &out.floats},
  }};
  if (!resolve_members(slots)) return std::nullopt;
  return out;
}

template <std::size_t N>
bool all_finite(const std::vector<std::array<float, N>>& samples) {
  for (const auto& sample : samples) {
    for (const float value : sample) {
      if (!std::isfinite(value)) return false;
    }
  }
  return true;
}

bool valid_interleaved_animation(const HkxInterleavedAnimation& animation) {
  if (!std::isfinite(animation.duration) || animation.frame_count == 0 || animation.track_count == 0) return false;
  if (animation.frame_count > 1 && !(animation.duration > 0.0f)) return false;
  if (animation.frame_count > kMaxAnimationSamples / animation.track_count) return false;
  const auto samples = animation.frame_count * animation.track_count;
  if (animation.translations.size() != samples || animation.rotations.size() != samples ||
      animation.scales.size() != samples) {
    return false;
  }
  // Constraint: a non-finite sample cannot be stored, because the reader would hand it to the engine unchanged.
  return all_finite(animation.translations) && all_finite(animation.rotations) && all_finite(animation.scales);
}

bool valid_interleaved_floats(const HkxInterleavedAnimation& animation) {
  if (animation.float_track_count == 0) return animation.float_tracks.empty();
  if (animation.frame_count > kMaxAnimationSamples / animation.float_track_count) return false;
  if (animation.float_tracks.size() != animation.frame_count * animation.float_track_count) return false;
  for (const float value : animation.float_tracks) {
    if (!std::isfinite(value)) return false;
  }
  return true;
}

HkxStatus write_interleaved_transforms(HkxSection& data, std::size_t object_at, std::size_t transforms_at,
                                       const HkxInterleavedAnimation& animation) {
  const auto samples = animation.frame_count * animation.track_count;
  // Constraint: the transforms array is frame-major and 16-aligned, because the reader slices it by track count.
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto transforms_run = data.data.size();
  data.data.resize(transforms_run + samples * kQsTransformSize, std::byte{0});
  for (std::size_t sample = 0; sample < samples; ++sample) {
    const auto at = transforms_run + sample * kQsTransformSize;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      put_float(data.data, at + 4 * axis, animation.translations[sample][axis]);
    }
    const auto rotation = normalised_quaternion(animation.rotations[sample]);
    if (!rotation) return HkxStatus::BadSection;
    for (std::size_t axis = 0; axis < 4; ++axis) {
      put_float(data.data, at + kQsRotationOffset + 4 * axis, (*rotation)[axis]);
    }
    for (std::size_t axis = 0; axis < 3; ++axis) {
      put_float(data.data, at + kQsScaleOffset + 4 * axis, animation.scales[sample][axis]);
    }
  }
  data.local_fixups.push_back({static_cast<std::uint32_t>(object_at + transforms_at),
                               static_cast<std::uint32_t>(transforms_run)});
  return HkxStatus::Ok;
}

void write_interleaved_floats(HkxSection& data, std::size_t object_at, std::size_t floats_at,
                              const HkxInterleavedAnimation& animation) {
  if (animation.float_tracks.empty()) return;
  const auto float_samples = animation.float_tracks.size();
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto floats_run = data.data.size();
  data.data.resize(floats_run + float_samples * sizeof(float), std::byte{0});
  for (std::size_t i = 0; i < float_samples; ++i) {
    put_float(data.data, floats_run + i * sizeof(float), animation.float_tracks[i]);
  }
  write_array_header(data.data, object_at + floats_at, float_samples);
  data.local_fixups.push_back({static_cast<std::uint32_t>(object_at + floats_at),
                               static_cast<std::uint32_t>(floats_run)});
}

struct SplineLayout {
  const HkxClassLayout* spline = nullptr;
  std::size_t type = 0;
  std::size_t duration = 0;
  std::size_t tracks = 0;
  std::size_t float_tracks = 0;
  std::size_t annotations = 0;
  std::size_t frames = 0;
  std::size_t blocks = 0;
  std::size_t block_frames = 0;
  std::size_t mask_size = 0;
  std::size_t block_duration = 0;
  std::size_t block_inverse_duration = 0;
  std::size_t frame_duration = 0;
  std::size_t block_offsets = 0;
  std::size_t float_block_offsets = 0;
  std::size_t transform_offsets = 0;
  std::size_t float_offsets = 0;
  std::size_t data = 0;
};

std::optional<SplineLayout> resolve_spline_layout() {
  const HkxClassLayout* base = find_layout("hkaAnimation");
  const HkxClassLayout* spline = find_layout("hkaSplineCompressedAnimation");
  if (base == nullptr || spline == nullptr) return std::nullopt;
  SplineLayout out;
  out.spline = spline;
  const std::array<MemberSlot, 17> slots = {{
      {base, "type", &out.type},
      {base, "duration", &out.duration},
      {base, "numberOfTransformTracks", &out.tracks},
      {base, "numberOfFloatTracks", &out.float_tracks},
      {base, "annotationTracks", &out.annotations},
      {spline, "numFrames", &out.frames},
      {spline, "numBlocks", &out.blocks},
      {spline, "maxFramesPerBlock", &out.block_frames},
      {spline, "maskAndQuantizationSize", &out.mask_size},
      {spline, "blockDuration", &out.block_duration},
      {spline, "blockInverseDuration", &out.block_inverse_duration},
      {spline, "frameDuration", &out.frame_duration},
      {spline, "blockOffsets", &out.block_offsets},
      {spline, "floatBlockOffsets", &out.float_block_offsets},
      {spline, "transformOffsets", &out.transform_offsets},
      {spline, "floatOffsets", &out.float_offsets},
      {spline, "data", &out.data},
  }};
  if (!resolve_members(slots)) return std::nullopt;
  return out;
}

void write_spline_header(HkxSection& data, std::size_t object_at, const SplineLayout& layout,
                         const HkxSplineBlob& blob) {
  data.data.resize(object_at + layout.spline->size, std::byte{0});
  put_int(data.data, object_at + layout.type, kSplineType);
  put_float(data.data, object_at + layout.duration, blob.duration);
  put_int(data.data, object_at + layout.tracks, static_cast<std::int32_t>(blob.tracks));
  put_int(data.data, object_at + layout.float_tracks, static_cast<std::int32_t>(blob.float_tracks));
  put_int(data.data, object_at + layout.frames, static_cast<std::int32_t>(blob.frames));
  put_int(data.data, object_at + layout.blocks, static_cast<std::int32_t>(blob.blocks));
  put_int(data.data, object_at + layout.block_frames, static_cast<std::int32_t>(blob.max_frames_per_block));
  put_int(data.data, object_at + layout.mask_size, static_cast<std::int32_t>(blob.mask_size));
  put_float(data.data, object_at + layout.block_duration, blob.block_duration);
  put_float(data.data, object_at + layout.block_inverse_duration, blob.block_inverse_duration);
  put_float(data.data, object_at + layout.frame_duration, blob.frame_duration);
  for (const auto empty_at : {layout.float_block_offsets, layout.transform_offsets, layout.float_offsets,
                              layout.annotations}) {
    write_array_header(data.data, object_at + empty_at, 0);
  }
}

std::vector<std::byte> sorted_local(const HkxSection& section) {
  std::vector<HkxLocalFixup> fixups = section.local_fixups;
  std::sort(fixups.begin(), fixups.end(), [](const HkxLocalFixup& a, const HkxLocalFixup& b) {
    return a.source < b.source;
  });
  std::vector<std::byte> words;
  for (const auto& fixup : fixups) {
    append_u32(words, fixup.source);
    append_u32(words, fixup.destination);
  }
  return words;
}

std::vector<std::byte> sorted_remote(std::vector<HkxRemoteFixup> fixups) {
  std::sort(fixups.begin(), fixups.end(), [](const HkxRemoteFixup& a, const HkxRemoteFixup& b) {
    return a.source < b.source;
  });
  std::vector<std::byte> words;
  for (const auto& fixup : fixups) {
    append_u32(words, fixup.source);
    append_u32(words, fixup.section);
    append_u32(words, fixup.destination);
  }
  return words;
}

HkxStatus verify_existing_objects(const HkxPackfile& before, const HkxPackfile& after) {
  for (std::size_t i = 0; i < before.objects.size(); ++i) {
    const auto& old_object = before.objects[i];
    const auto& new_object = after.objects[i];
    if (old_object.class_name != new_object.class_name || old_object.signature != new_object.signature) {
      return HkxStatus::BadClassName;
    }
    if (old_object.offset != new_object.offset) return HkxStatus::BadSection;
  }
  if (before.objects.empty()) return HkxStatus::Ok;
  const auto& grew = after.objects[before.objects.size() - 1];
  const auto& grew_from = before.objects[before.objects.size() - 1];
  if (grew.data.size() < grew_from.data.size() || grew.data.size() - grew_from.data.size() > kMaxAppendGrowth) {
    return HkxStatus::BadSection;
  }
  for (std::size_t i = grew_from.data.size(); i < grew.data.size(); ++i) {
    if (grew.data[i] != std::byte{0} && grew.data[i] != std::byte{0xFF}) return HkxStatus::BadSection;
  }
  return HkxStatus::Ok;
}

HkxStatus verify_added_object(const HkxPackfile& before, const HkxPackfile& after,
                              std::span<const std::byte> expected_instance) {
  // Constraint: the new object starts on an alignment boundary past every old one, and carries what was written.
  const auto& added = after.objects.back();
  if (added.offset % kObjectAlign != 0) return HkxStatus::BadSection;
  if (added.class_name.empty()) return HkxStatus::BadClassName;
  if (!before.objects.empty() && added.offset <= before.objects.back().offset) return HkxStatus::BadSection;
  if (!expected_instance.empty() && (added.data.size() < expected_instance.size() ||
                                     !std::equal(expected_instance.begin(), expected_instance.end(),
                                                 added.data.begin()))) {
    return HkxStatus::BadSection;
  }
  return HkxStatus::Ok;
}

HkxStatus verify_class_names_section(std::span<const std::byte> written, const HkxSection& old_sec,
                                     const HkxSection& new_sec, std::size_t index) {
  // Constraint: the writer trims the old 0xFF tail before appending a name, so compare the trimmed prefix only.
  const auto keep = names_end(old_sec);
  if (new_sec.data.size() < keep) return HkxStatus::BadSection;
  if (!std::equal(old_sec.data.begin(), old_sec.data.begin() + static_cast<std::ptrdiff_t>(keep),
                  new_sec.data.begin())) {
    return HkxStatus::BadSection;
  }
  if (sorted_local(old_sec) != sorted_local(new_sec)) return HkxStatus::BadSection;
  if (sorted_remote(old_sec.virtual_fixups) != sorted_remote(new_sec.virtual_fixups)) return HkxStatus::BadSection;
  // Constraint: the name table grows, so its marks must be the canonical layout of the rewritten section.
  const auto new_marks = section_marks(written, index);
  if (!new_marks || new_marks->value != payload_of(new_sec).marks.value) return HkxStatus::BadSection;
  return HkxStatus::Ok;
}

HkxStatus verify_non_data_sections(std::span<const std::byte> source, std::span<const std::byte> written,
                                   const HkxPackfile& before, const HkxPackfile& after) {
  for (std::size_t i = 0; i < before.sections.size(); ++i) {
    const auto& old_sec = before.sections[i];
    const auto& new_sec = after.sections[i];
    if (old_sec.tag != new_sec.tag) return HkxStatus::BadSection;
    if (sorted_remote(old_sec.global_fixups) != sorted_remote(new_sec.global_fixups)) return HkxStatus::BadSection;
    if (i == before.class_names_section) {
      if (const auto status = verify_class_names_section(written, old_sec, new_sec, i); status != HkxStatus::Ok) {
        return status;
      }
      continue;
    }
    if (i == before.data_section) continue;
    if (old_sec.data != new_sec.data) return HkxStatus::BadSection;
    if (sorted_local(old_sec) != sorted_local(new_sec)) return HkxStatus::BadSection;
    if (sorted_remote(old_sec.virtual_fixups) != sorted_remote(new_sec.virtual_fixups)) return HkxStatus::BadSection;
    const auto old_marks = section_marks(source, i);
    const auto new_marks = section_marks(written, i);
    if (!old_marks || !new_marks || old_marks->value != new_marks->value) return HkxStatus::BadSection;
  }
  return HkxStatus::Ok;
}

HkxStatus verify_data_fixups(const HkxPackfile& before, const HkxPackfile& after, std::size_t added_offset) {
  // Constraint: the data section gains one virtual fixup for the appended object and zero or more local fixups owned by it.
  const auto& old_data = before.sections[before.data_section];
  const auto& new_data = after.sections[before.data_section];
  const auto old_virtuals = sorted_remote(old_data.virtual_fixups);
  const auto new_virtuals = sorted_remote(new_data.virtual_fixups);
  if (new_virtuals.size() != old_virtuals.size() + 3 * sizeof(std::uint32_t)) return HkxStatus::BadSection;
  if (!std::equal(old_virtuals.begin(), old_virtuals.end(), new_virtuals.begin())) return HkxStatus::BadSection;
  const auto old_locals = sorted_local(old_data);
  const auto new_locals = sorted_local(new_data);
  if (new_locals.size() < old_locals.size()) return HkxStatus::BadSection;
  if (!std::equal(old_locals.begin(), old_locals.end(), new_locals.begin())) return HkxStatus::BadSection;
  // Constraint: every added local fixup must originate in and target the appended object or its payload.
  for (std::size_t at = old_locals.size(); at < new_locals.size(); at += kLocalEntry) {
    const auto src = read_u32(new_locals, at);
    const auto dst = read_u32(new_locals, at + 4);
    if (src < added_offset || dst < added_offset) return HkxStatus::BadSection;
  }
  return HkxStatus::Ok;
}

}  // namespace

HkxStatus append_interleaved_animation(std::span<const std::byte> source, const HkxInterleavedAnimation& animation,
                                       HkxAppend& out) {
  HkxPackfile packfile;
  if (const auto status = read_packfile(source, packfile); status != HkxStatus::Ok) return status;
  const auto table_at = packfile_table_offset(source, packfile);
  if (!table_at) return HkxStatus::Truncated;
  const auto layout = resolve_interleaved_layout();
  if (!layout) return HkxStatus::UnsupportedLayout;
  if (!valid_interleaved_animation(animation) || !valid_interleaved_floats(animation)) return HkxStatus::BadSection;

  HkxSection& names = packfile.sections[packfile.class_names_section];
  HkxSection& data = packfile.sections[packfile.data_section];
  const auto name_at = ensure_class_name(names, layout->interleaved->name, layout->interleaved->signature);
  if (!name_at) return HkxStatus::BadClassName;

  // Constraint: the object comes first and its transforms array after it, so the array fixup points forwards.
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto object_at = data.data.size();
  data.data.resize(object_at + layout->interleaved->size, std::byte{0});
  put_int(data.data, object_at + layout->type, kInterleavedType);
  put_float(data.data, object_at + layout->duration, animation.duration);
  put_int(data.data, object_at + layout->tracks, static_cast<std::int32_t>(animation.track_count));
  put_int(data.data, object_at + layout->float_tracks, static_cast<std::int32_t>(animation.float_track_count));
  // Invariant: an array header is pointer, count and a flagged capacity, and an empty array has no local fixup.
  write_array_header(data.data, object_at + layout->annotations, 0);
  write_array_header(data.data, object_at + layout->floats, 0);
  write_array_header(data.data, object_at + layout->transforms, animation.frame_count * animation.track_count);

  if (const auto status = write_interleaved_transforms(data, object_at, layout->transforms, animation);
      status != HkxStatus::Ok) {
    return status;
  }
  write_interleaved_floats(data, object_at, layout->floats, animation);
  if (const auto status = detail::append_annotation_tracks(data, object_at + layout->annotations,
                                                           animation.annotation_tracks);
      status != HkxStatus::Ok) {
    return status;
  }
  std::sort(data.local_fixups.begin(), data.local_fixups.end(),
            [](const HkxLocalFixup& a, const HkxLocalFixup& b) { return a.source < b.source; });
  data.virtual_fixups.push_back({static_cast<std::uint32_t>(object_at),
                                 static_cast<std::uint32_t>(packfile.class_names_section),
                                 static_cast<std::uint32_t>(*name_at)});
  out.object_index = packfile.objects.size();
  return finish_rebuild(source, packfile, *table_at, out);
}

HkxStatus append_spline_animation(std::span<const std::byte> source, const HkxInterleavedAnimation& animation,
                                  const HkxSplineOptions& options, HkxAppend& out) {
  HkxSplineBlob blob;
  if (const auto status = encode_spline_blob(animation, options, blob); status != HkxStatus::Ok) return status;
  HkxPackfile packfile;
  if (const auto status = read_packfile(source, packfile); status != HkxStatus::Ok) return status;
  const auto table_at = packfile_table_offset(source, packfile);
  if (!table_at) return HkxStatus::Truncated;
  const auto layout = resolve_spline_layout();
  if (!layout) return HkxStatus::UnsupportedLayout;

  HkxSection& names = packfile.sections[packfile.class_names_section];
  HkxSection& data = packfile.sections[packfile.data_section];
  const auto name_at = ensure_class_name(names, layout->spline->name, layout->spline->signature);
  if (!name_at) return HkxStatus::BadClassName;

  // Constraint: the object comes first and its arrays after it, so all array fixups point forwards.
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  const auto object_at = data.data.size();
  write_spline_header(data, object_at, *layout, blob);
  append_u32_array(data, object_at + layout->block_offsets, blob.block_offsets);
  if (!blob.float_block_offsets.empty()) {
    append_u32_array(data, object_at + layout->float_block_offsets, blob.float_block_offsets);
  }
  append_byte_array(data, object_at + layout->data, blob.data);

  if (const auto status = detail::append_annotation_tracks(data, object_at + layout->annotations,
                                                           animation.annotation_tracks);
      status != HkxStatus::Ok) {
    return status;
  }
  std::sort(data.local_fixups.begin(), data.local_fixups.end(),
            [](const HkxLocalFixup& a, const HkxLocalFixup& b) { return a.source < b.source; });
  data.virtual_fixups.push_back({static_cast<std::uint32_t>(object_at),
                                 static_cast<std::uint32_t>(packfile.class_names_section),
                                 static_cast<std::uint32_t>(*name_at)});
  pad_filler(data.data, align_to(data.data.size(), kObjectAlign));
  out.object_index = packfile.objects.size();
  return finish_rebuild(source, packfile, *table_at, out);
}

HkxStatus verify_append(std::span<const std::byte> source, std::span<const std::byte> written,
                        std::span<const std::byte> expected_instance) {
  HkxPackfile before;
  if (const auto status = read_packfile(source, before); status != HkxStatus::Ok) return status;
  HkxPackfile after;
  if (const auto status = read_packfile(written, after); status != HkxStatus::Ok) return status;
  if (after.objects.size() != before.objects.size() + 1) return HkxStatus::MissingObject;
  if (before.sections.size() != after.sections.size()) return HkxStatus::BadSection;
  // Constraint: the writer copies the header, so the user tag and file version must come back unchanged.
  if (before.user_tag != after.user_tag || before.file_version != after.file_version) return HkxStatus::BadSection;

  // Constraint: the append may only add bytes to the data section, so every old byte must survive in place.
  const auto& before_data = before.sections[before.data_section].data;
  const auto& after_data = after.sections[after.data_section].data;
  if (after_data.size() < before_data.size() || !std::equal(before_data.begin(), before_data.end(), after_data.begin())) {
    return HkxStatus::BadSection;
  }
  if (const auto status = verify_existing_objects(before, after); status != HkxStatus::Ok) return status;
  if (const auto status = verify_added_object(before, after, expected_instance); status != HkxStatus::Ok) return status;
  if (const auto status = verify_non_data_sections(source, written, before, after); status != HkxStatus::Ok) {
    return status;
  }
  return verify_data_fixups(before, after, after.objects.back().offset);
}

}  // namespace fo4::hkx

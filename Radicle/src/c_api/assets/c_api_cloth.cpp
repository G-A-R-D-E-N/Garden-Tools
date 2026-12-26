#include "fo4/c_api_collision_plain.h"
#include "fo4/c_api_video.h"
#include "fo4/c_api_hkx.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"

#include "fo4/hkx/cloth/edit.hpp"
#include "fo4/cloth/cloth_profile.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/video/bink2.hpp"
#include "fo4/video/bink2_decoder.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/sha256.hpp"

// --- c_api_cloth.cpp ---
struct radicle_cloth {
  fo4::nif::HclCloth value;
};

struct radicle_cloth_profile {
  fo4::cloth::ClothProfile value;
};

namespace {

using namespace radicle_c_detail;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate a cloth string"};
constexpr CopyMessages k_u16s{"out_values and out_count are required", "failed to allocate cloth index values"};

uint32_t read_u32_le(std::span<const std::byte> bytes, std::size_t at) {
  uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<uint32_t>(std::to_integer<uint8_t>(bytes[at + i])) << (8u * i);
  }
  return value;
}

template <typename Row>
const Row* pick_row(const radicle_cloth* cloth,
                    const std::vector<Row> fo4::nif::HclCloth::*member,
                    size_t index,
                    const char* what,
                    radicle_status& status) {
  if (!cloth) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "cloth is required");
    return nullptr;
  }
  return checked_at(cloth->value.*member, index, what, status);
}

template <typename Row, typename Info, typename Fill>
radicle_status read_cloth_row(const radicle_cloth* cloth,
                              const std::vector<Row> fo4::nif::HclCloth::*member,
                              size_t index,
                              const char* what,
                              const char* exc_msg,
                              Info* out_info,
                              Fill fill) {
  return guard_exceptions(exc_msg, [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, member, index, what, status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    Info info{};
    fill(*row, info);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

struct ClothTextDesc {
  const char* what;
  const char* exc_msg;
};

template <typename Row, typename Pick>
radicle_status read_cloth_text(const radicle_cloth* cloth,
                               const std::vector<Row> fo4::nif::HclCloth::*member,
                               size_t index,
                               ClothTextDesc desc,
                               uint8_t** out_bytes,
                               size_t* out_size,
                               Pick pick) {
  return guard_exceptions(desc.exc_msg, [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, member, index, desc.what, status);
    if (!row) return status;
    return copy_out_bytes(pick(*row), out_bytes, out_size, k_string);
  });
}

template <typename Pick>
radicle_status read_cloth_u16s(const radicle_cloth* cloth,
                               size_t index,
                               const char* exc_msg,
                               uint16_t** out_values,
                               size_t* out_count,
                               Pick pick) {
  return guard_exceptions(exc_msg, [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh", status);
    if (!row) return status;
    return copy_out(pick(*row), out_values, out_count, k_u16s);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_nif_cloth_block_count(const radicle_nif* nif, size_t* out_count) {
  return guard_exceptions("unknown exception while counting NIF cloth blocks", [&]() -> radicle_status {
    clear_error();
    if (!nif || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_count are required");
    size_t count = 0;
    for (const auto& block : nif->file.blocks()) {
      if (block.type == "BSClothExtraData") ++count;
    }
    *out_count = count;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_nif_cloth_block_at(const radicle_nif* nif, size_t index, uint32_t* out_block) {
  return guard_exceptions("unknown exception while finding NIF cloth block", [&]() -> radicle_status {
    clear_error();
    if (!nif || !out_block) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_block are required");
    size_t seen = 0;
    const auto& blocks = nif->file.blocks();
    for (size_t i = 0; i < blocks.size(); ++i) {
      if (blocks[i].type != "BSClothExtraData") continue;
      if (seen == index) {
        *out_block = static_cast<uint32_t>(i);
        return RADICLE_STATUS_OK;
      }
      ++seen;
    }
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "cloth block index is out of range");
  });
}

radicle_status radicle_cloth_read_packfile(const uint8_t* bytes, size_t size, radicle_cloth** out_cloth) {
  return guard_exceptions("unknown exception while reading cloth packfile", [&]() -> radicle_status {
    clear_error();
    if (out_cloth) *out_cloth = nullptr;
    if (!bytes || size == 0 || !out_cloth) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_cloth are required");
    const auto pack = fo4::nif::read_hknp_packfile(
        radicle_c_detail::as_bytes(bytes, size));
    auto handle = std::make_unique<radicle_cloth>();
    handle->value = fo4::nif::decode_hcl_cloth(pack);
    *out_cloth = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_read_from_nif(const radicle_nif* nif, uint32_t block, radicle_cloth** out_cloth) {
  return guard_exceptions("unknown exception while reading cloth from NIF", [&]() -> radicle_status {
    clear_error();
    if (out_cloth) *out_cloth = nullptr;
    if (!radicle_c_detail::all_present(nif, out_cloth)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_cloth are required");
    const auto& blocks = nif->file.blocks();
    if (block >= blocks.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block index is out of range");
    const auto& info = blocks[block];
    if (info.type != "BSClothExtraData") return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block is not a BSClothExtraData block");
    if (info.size < 8 || info.offset > nif->file.bytes().size() || info.size > nif->file.bytes().size() - info.offset) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "BSClothExtraData block is truncated");
    }
    const auto slice = std::span<const std::byte>(nif->file.bytes()).subspan(info.offset, info.size);
    const uint32_t payload_size = read_u32_le(slice, 4);
    if (payload_size == 0 || payload_size > slice.size() - 8) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "BSClothExtraData payload length runs past its block");
    }
    const auto pack = fo4::nif::read_hknp_packfile(slice.subspan(8, payload_size));
    auto handle = std::make_unique<radicle_cloth>();
    handle->value = fo4::nif::decode_hcl_cloth(pack);
    *out_cloth = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_cloth_destroy(radicle_cloth* cloth) {
  clear_error();
  delete cloth;
}

radicle_status radicle_nif_cloth_describe(const radicle_nif* nif, size_t cloth_index, const char* ops_json,
                                          uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while describing NIF cloth", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(nif, ops_json)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and ops_json are required");
    }
    auto pack = fo4::nif::read_hknp_packfile(fo4::cloth::nif_cloth_payload(nif->file, cloth_index));
    fo4::cloth::apply_cloth_ops(pack, ops_json);
    return radicle_c_detail::copy_out_bytes(fo4::cloth::describe_cloth_json(pack), out_bytes, out_size, k_string);
  });
}

radicle_status radicle_nif_cloth_edit(const radicle_nif* nif, size_t cloth_index, const char* ops_json,
                                      uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while editing NIF cloth", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(nif, ops_json)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and ops_json are required");
    }
    auto pack = fo4::nif::read_hknp_packfile(fo4::cloth::nif_cloth_payload(nif->file, cloth_index));
    fo4::cloth::apply_cloth_ops(pack, ops_json);
    const auto bytes =
        fo4::cloth::nif_with_cloth_payload(nif->file, cloth_index, fo4::nif::write_hknp_packfile(pack));
    return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size);
  });
}

radicle_status radicle_nif_cloth_attach(const radicle_nif* nif, const radicle_nif* donor, uint8_t** out_bytes,
                                        size_t* out_size) {
  return guard_exceptions("unknown exception while attaching NIF cloth", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(nif, donor)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and donor are required");
    }
    const auto bytes = fo4::cloth::nif_with_donor_cloth(nif->file, donor->file);
    return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size);
  });
}

radicle_status radicle_nif_cloth_generate(const radicle_nif* nif, const radicle_nif* donor, const radicle_nif* mesh,
                                          const char* options_json, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while generating NIF cloth", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(nif, donor, mesh, options_json)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, donor, mesh and options_json are required");
    }
    const auto bytes = fo4::cloth::nif_with_generated_cloth(nif->file, donor->file, mesh->file, options_json);
    return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size);
  });
}

radicle_status radicle_nif_cloth_simulate(const radicle_nif* nif, size_t cloth_index, const char* ops_json,
                                          const char* options_json, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while previewing NIF cloth", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(nif, ops_json, options_json)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, ops_json and options_json are required");
    }
    auto pack = fo4::nif::read_hknp_packfile(fo4::cloth::nif_cloth_payload(nif->file, cloth_index));
    fo4::cloth::apply_cloth_ops(pack, ops_json);
    return radicle_c_detail::copy_out_bytes(fo4::cloth::simulate_cloth_json(pack, options_json), out_bytes,
                                            out_size, k_string);
  });
}

radicle_status radicle_cloth_read_summary(const radicle_cloth* cloth, radicle_cloth_summary* out_summary) {
  return guard_exceptions("unknown exception while reading cloth summary", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(cloth, out_summary))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "cloth and out_summary are required");
    radicle_cloth_summary out{};
    out.collidable_count = cloth->value.collidables.size();
    out.capsule_count = cloth->value.capsules.size();
    out.tapered_capsule_count = cloth->value.tapered_capsules.size();
    out.bone_count = cloth->value.bone_names.size();
    out.sim_mesh_count = cloth->value.sim_cloths.size();
    out.buffer_count = cloth->value.buffers.size();
    *out_summary = out;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_collidable_read(const radicle_cloth* cloth, size_t index,
    radicle_cloth_collidable_info* out_info) {
  return read_cloth_row(cloth, &fo4::nif::HclCloth::collidables, index, "collidable",
                        "unknown exception while reading cloth collidable", out_info,
                        [](const auto& row, radicle_cloth_collidable_info& info) {
    info.object = row.object;
    for (size_t r = 0; r < 4; ++r) {
      for (size_t c = 0; c < 4; ++c) info.transform[r * 4 + c] = row.transform[r][c];
    }
    info.pinch_detection_radius = row.pinch_detection_radius;
    info.shape_object =
        row.shape_object == fo4::nif::k_no_object ? int64_t{-1} : static_cast<int64_t>(row.shape_object);
  });
}

radicle_status radicle_cloth_collidable_name(const radicle_cloth* cloth, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_cloth_text(cloth, &fo4::nif::HclCloth::collidables, index,
                         {"collidable", "unknown exception while reading cloth collidable name"}, out_bytes, out_size,
                         [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_cloth_capsule_read(const radicle_cloth* cloth, size_t index,
    radicle_cloth_capsule_info* out_info) {
  return read_cloth_row(cloth, &fo4::nif::HclCloth::capsules, index, "capsule",
                        "unknown exception while reading cloth capsule", out_info,
                        [](const auto& row, radicle_cloth_capsule_info& info) {
    info.object = row.object;
    std::memcpy(info.start, row.start.data(), sizeof info.start);
    std::memcpy(info.end, row.end.data(), sizeof info.end);
    std::memcpy(info.dir, row.dir.data(), sizeof info.dir);
    info.radius = row.radius;
    info.cap_len_sqr_inv = row.cap_len_sqr_inv;
  });
}

radicle_status radicle_cloth_tapered_capsule_read(const radicle_cloth* cloth, size_t index,
    radicle_cloth_tapered_capsule_info* out_info) {
  return read_cloth_row(cloth, &fo4::nif::HclCloth::tapered_capsules, index, "tapered capsule",
                        "unknown exception while reading cloth tapered capsule", out_info,
                        [](const auto& row, radicle_cloth_tapered_capsule_info& info) {
    info.object = row.object;
    info.small_radius = row.small_radius;
    info.big_radius = row.big_radius;
    info.length = row.length;
    info.depth = row.depth;
  });
}

radicle_status radicle_cloth_bone_name(const radicle_cloth* cloth, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_cloth_text(cloth, &fo4::nif::HclCloth::bone_names, index,
                         {"bone", "unknown exception while reading cloth bone name"}, out_bytes, out_size,
                         [](const auto& row) -> const std::string& { return row; });
}

radicle_status radicle_cloth_sim_mesh_read(const radicle_cloth* cloth, size_t index,
    radicle_cloth_sim_mesh_info* out_info) {
  return read_cloth_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh",
                        "unknown exception while reading cloth sim mesh", out_info,
                        [](const auto& row, radicle_cloth_sim_mesh_info& info) {
    info.object = row.object;
    std::memcpy(info.gravity, row.gravity.data(), sizeof info.gravity);
    info.global_damping_per_second = row.global_damping_per_second;
    info.collision_tolerance = row.collision_tolerance;
    info.sub_steps = row.sub_steps;
    info.pinch_detection_enabled = row.pinch_detection_enabled ? 1 : 0;
    info.landscape_collision_enabled = row.landscape_collision_enabled ? 1 : 0;
    info.transfer_motion_enabled = row.transfer_motion_enabled ? 1 : 0;
    info.particle_count = row.particle_count;
    info.fixed_particle_count = row.fixed_particles.size();
    info.triangle_index_count = row.triangle_indices.size();
    info.total_mass = row.total_mass;
    info.max_collision_pairs = row.max_collision_pairs;
    info.max_particle_radius = row.max_particle_radius;
    info.do_normals = row.do_normals ? 1 : 0;
  });
}

radicle_status radicle_cloth_sim_mesh_name(const radicle_cloth* cloth, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_cloth_text(cloth, &fo4::nif::HclCloth::sim_cloths, index,
                         {"sim mesh", "unknown exception while reading cloth sim mesh name"}, out_bytes, out_size,
                         [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_cloth_sim_mesh_fixed_particles(const radicle_cloth* cloth, size_t index,
    uint16_t** out_values, size_t* out_count) {
  return read_cloth_u16s(cloth, index, "unknown exception while reading cloth fixed particles",
                         out_values, out_count,
                         [](const auto& row) -> const auto& { return row.fixed_particles; });
}

radicle_status radicle_cloth_sim_mesh_triangle_indices(const radicle_cloth* cloth, size_t index,
    uint16_t** out_values, size_t* out_count) {
  return read_cloth_u16s(cloth, index, "unknown exception while reading cloth triangle indices",
                         out_values, out_count,
                         [](const auto& row) -> const auto& { return row.triangle_indices; });
}

radicle_status radicle_cloth_buffer_read(const radicle_cloth* cloth, size_t index, radicle_cloth_buffer_info* out_info) {
  return read_cloth_row(cloth, &fo4::nif::HclCloth::buffers, index, "buffer",
                        "unknown exception while reading cloth buffer metadata", out_info,
                        [](const auto& row, radicle_cloth_buffer_info& info) {
    info.object = row.object;
    info.type = row.type;
    info.sub_type = row.sub_type;
    info.num_vertices = row.num_vertices;
    info.num_triangles = row.num_triangles;
  });
}

radicle_status radicle_cloth_buffer_name(const radicle_cloth* cloth, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_cloth_text(cloth, &fo4::nif::HclCloth::buffers, index,
                         {"buffer", "unknown exception while reading cloth buffer name"}, out_bytes, out_size,
                         [](const auto& row) -> const std::string& { return row.name; });
}

radicle_status radicle_cloth_buffer_class_name(const radicle_cloth* cloth, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_cloth_text(cloth, &fo4::nif::HclCloth::buffers, index,
                         {"buffer", "unknown exception while reading cloth buffer class name"}, out_bytes, out_size,
                         [](const auto& row) -> const std::string& { return row.class_name; });
}

radicle_status radicle_cloth_profile_path(const char* outfit_nif, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while resolving cloth profile path", [&]() -> radicle_status {
    clear_error();
    if (!outfit_nif) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "outfit_nif is required");
    const std::string path = fo4::cloth::cloth_profile_path(outfit_nif);
    return radicle_c_detail::copy_out_bytes(path, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_profile_parse(const char* json, radicle_cloth_profile** out_profile) {
  return guard_exceptions("unknown exception while parsing cloth profile", [&]() -> radicle_status {
    clear_error();
    if (out_profile) *out_profile = nullptr;
    if (!radicle_c_detail::all_present(json, out_profile))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "json and out_profile are required");
    auto handle = std::make_unique<radicle_cloth_profile>();
    handle->value = fo4::cloth::parse_cloth_profile(json);
    *out_profile = handle.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_cloth_profile_destroy(radicle_cloth_profile* profile) {
  clear_error();
  delete profile;
}

radicle_status radicle_cloth_profile_bone_count(const radicle_cloth_profile* profile, size_t* out_count) {
  return guard_exceptions("unknown exception while reading cloth profile bone count", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(profile, out_count))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile and out_count are required");
    *out_count = profile->value.bones.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_profile_bone_read(const radicle_cloth_profile* profile,  size_t index, 
    radicle_cloth_profile_bone_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth profile bone", [&]() -> radicle_status {
    clear_error();
    if (!radicle_c_detail::all_present(profile, out_info))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile and out_info are required");
    if (index >= profile->value.bones.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone index is out of range");
    const auto& bone = profile->value.bones[index];
    radicle_cloth_profile_bone_info info{};
    info.scale_x = bone.scale.x;
    info.scale_y = bone.scale.y;
    info.scale_z = bone.scale.z;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_profile_bone_name(const radicle_cloth_profile* profile,  size_t index, 
    uint8_t** out_bytes,  size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth profile bone name", [&]() -> radicle_status {
    clear_error();
    if (!profile) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile is required");
    if (index >= profile->value.bones.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone index is out of range");
    return radicle_c_detail::copy_out_bytes(profile->value.bones[index].name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_profile_serialize(const radicle_cloth_profile* profile,  uint8_t** out_bytes, 
    size_t* out_size) {
  return guard_exceptions("unknown exception while serializing cloth profile", [&]() -> radicle_status {
    clear_error();
    if (!profile) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile is required");
    const std::string text = fo4::cloth::serialize_cloth_profile(profile->value);
    return radicle_c_detail::copy_out_bytes(text, out_bytes, out_size, k_string);
  });
}

}  // extern "C"

// --- c_api_video.cpp ---
struct radicle_bk2_container {
  fo4::video::Bink2Info info;
};

struct radicle_bk2_decoder {
  std::unique_ptr<fo4::video::Bink2Decoder> decoder;
};

namespace {

radicle_bk2_info to_c_info(const fo4::video::Bink2Info& info) noexcept {
  radicle_bk2_info out{};
  for (size_t i = 0; i < 4; ++i) {
    out.signature[i] = static_cast<uint8_t>(info.signature[i]);
  }
  out.file_size = info.file_size;
  out.frame_count = info.frame_count;
  out.max_frame_size = info.max_frame_size;
  out.width = info.width;
  out.height = info.height;
  out.fps_num = info.fps_num;
  out.fps_den = info.fps_den;
  out.flags = info.flags;
  out.data_offset = info.data_offset;
  out.audio_track_count = static_cast<uint32_t>(info.audio_tracks.size());
  out.has_alpha = info.has_alpha ? 1 : 0;
  return out;
}

radicle_bk2_decoder_info to_c_decoder_info(const fo4::video::Bink2Decoder& decoder) noexcept {
  radicle_bk2_decoder_info out{};
  out.width = decoder.width();
  out.height = decoder.height();
  out.frame_count = decoder.frame_count();
  out.current_frame = decoder.current_frame();
  out.fps_num = decoder.fps_num();
  out.fps_den = decoder.fps_den();
  out.has_alpha = decoder.has_alpha() ? 1 : 0;
  out.audio_track_count = decoder.audio_track_count();
  out.active_audio_track = decoder.active_audio_track();
  out.audio_sample_rate = decoder.audio_sample_rate();
  out.audio_channels = decoder.audio_channels();
  out.audio_bits_per_sample = decoder.audio_bits_per_sample();
  out.audio_max_packet_size = decoder.audio_max_packet_size();
  return out;
}

template <typename Body>
radicle_status guard_video(const char* what, Body body) {
  return guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const fo4::video::bink2_unavailable_error& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    }
  });
}

}

extern "C" {

radicle_status radicle_bk2_read_info(const uint8_t* bytes, size_t size, radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!bytes || size == 0 || !out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_info are required");
  return guard_video("unknown exception while reading Bink 2 info", [&] {
    const auto info = fo4::video::parse_bk2_header(
        radicle_c_detail::as_bytes(bytes, size), false);
    *out_info = to_c_info(info);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_read_file_info(const char* path, radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!path || !*path || !out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_info are required");
  return guard_video("unknown exception while reading Bink 2 file info", [&] {
    const auto info = fo4::video::read_bk2_file_info(utf8_path(path), false);
    *out_info = to_c_info(info);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_container_open(const uint8_t* bytes, size_t size, radicle_bk2_container** out_container) {
  clear_error();
  if (out_container) *out_container = nullptr;
  if (!bytes || size == 0 || !out_container) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_container are required");
  return guard_video("unknown exception while opening Bink 2 container", [&] {
    auto info = fo4::video::parse_bk2_header(
        radicle_c_detail::as_bytes(bytes, size), true);
    auto holder = std::make_unique<radicle_bk2_container>(radicle_bk2_container{std::move(info)});
    *out_container = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_container_open_file(const char* path, radicle_bk2_container** out_container) {
  clear_error();
  if (out_container) *out_container = nullptr;
  if (!path || !*path || !out_container) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_container are required");
  return guard_video("unknown exception while opening Bink 2 file container", [&] {
    auto info = fo4::video::read_bk2_file_info(utf8_path(path), true);
    auto holder = std::make_unique<radicle_bk2_container>(radicle_bk2_container{std::move(info)});
    *out_container = holder.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_bk2_container_destroy(radicle_bk2_container* container) {
  delete container;
}

radicle_status radicle_bk2_container_get_info(const radicle_bk2_container* container, radicle_bk2_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!radicle_c_detail::all_present(container, out_info))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container and out_info are required");
  *out_info = to_c_info(container->info);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_bk2_container_audio_tracks(const radicle_bk2_container* container,
    radicle_bk2_audio_track** out_tracks, size_t* out_count) {
  clear_error();
  zero_outs(out_tracks, out_count);
  if (!all_present(container, out_tracks, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container, out_tracks and out_count are required");
  return guard_video("unknown exception while reading Bink 2 audio tracks", [&] {
    std::vector<radicle_bk2_audio_track> rows;
    rows.reserve(container->info.audio_tracks.size());
    for (const auto& t : container->info.audio_tracks) {
      rows.push_back(radicle_bk2_audio_track{
          t.track_id, t.max_decoded_size, t.sample_rate, t.flags, t.channels(),
          static_cast<uint16_t>(t.uses_dct() ? 1 : 0)});
    }
    return copy_out(rows, out_tracks, out_count,
                    {"container, out_tracks and out_count are required", "failed to allocate Bink 2 audio tracks"});
  });
}

void radicle_free_bk2_audio_tracks(radicle_bk2_audio_track* tracks) {
  std::free(tracks);
}

radicle_status radicle_bk2_container_frames(const radicle_bk2_container* container,
    radicle_bk2_frame_entry** out_frames, size_t* out_count) {
  clear_error();
  zero_outs(out_frames, out_count);
  if (!all_present(container, out_frames, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "container, out_frames and out_count are required");
  return guard_video("unknown exception while reading Bink 2 frame table", [&] {
    std::vector<radicle_bk2_frame_entry> rows;
    rows.reserve(container->info.frames.size());
    for (const auto& f : container->info.frames) {
      rows.push_back(radicle_bk2_frame_entry{f.offset, f.size, f.keyframe ? 1 : 0});
    }
    return copy_out(rows, out_frames, out_count,
                    {"container, out_frames and out_count are required", "failed to allocate Bink 2 frame entries"});
  });
}

void radicle_free_bk2_frames(radicle_bk2_frame_entry* frames) {
  std::free(frames);
}

radicle_status radicle_bk2_runtime_available(const char* library_path, int32_t* out_available) {
  clear_error();
  if (out_available) *out_available = 0;
  if (!out_available) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_available is required");
  return guard_video("unknown exception while probing Bink 2 runtime", [&] {
    const std::filesystem::path path =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    *out_available = fo4::video::bink2_runtime_available(path) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_file(const char* path,  const char* library_path,  int32_t audio_track_index, 
    radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!path || !*path || !out_decoder) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_decoder are required");
  return guard_video("unknown exception while opening Bink 2 file decoder", [&] {
    const std::filesystem::path lib =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    auto dec = fo4::video::Bink2Decoder::open_file(utf8_path(path), lib, audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_memory(const uint8_t* bytes,  size_t size,  const char* library_path, 
    int32_t audio_track_index,  radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!bytes || size == 0 || !out_decoder) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_decoder are required");
  return guard_video("unknown exception while opening Bink 2 memory decoder", [&] {
    const std::filesystem::path lib =
        (library_path && *library_path) ? utf8_path(library_path) : std::filesystem::path{};
    auto dec = fo4::video::Bink2Decoder::open_memory(
        radicle_c_detail::as_bytes(bytes, size), lib, audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_file_native(const char* path,  int32_t audio_track_index, 
    radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!path || !*path || !out_decoder) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_decoder are required");
  return guard_video("unknown exception while opening native Bink 2 file decoder", [&] {
    auto dec = fo4::video::Bink2Decoder::open_file_native(utf8_path(path), audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_open_memory_native(const uint8_t* bytes,  size_t size,  int32_t audio_track_index, 
    radicle_bk2_decoder** out_decoder) {
  clear_error();
  if (out_decoder) *out_decoder = nullptr;
  if (!bytes || size == 0 || !out_decoder) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_decoder are required");
  return guard_video("unknown exception while opening native Bink 2 memory decoder", [&] {
    auto dec = fo4::video::Bink2Decoder::open_memory_native(
        radicle_c_detail::as_bytes(bytes, size), audio_track_index);
    auto holder = std::make_unique<radicle_bk2_decoder>(radicle_bk2_decoder{std::move(dec)});
    *out_decoder = holder.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_bk2_decoder_destroy(radicle_bk2_decoder* decoder) {
  delete decoder;
}

radicle_status radicle_bk2_decoder_get_info(const radicle_bk2_decoder* decoder, radicle_bk2_decoder_info* out_info) {
  clear_error();
  if (out_info) std::memset(out_info, 0, sizeof(*out_info));
  if (!decoder || !decoder->decoder || !out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder and out_info are required");
  *out_info = to_c_decoder_info(*decoder->decoder);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_bk2_decoder_decode_next_frame(radicle_bk2_decoder* decoder,  uint8_t* out_rgba, 
    size_t rgba_capacity,  uint8_t* out_pcm,  size_t pcm_capacity,  size_t* out_pcm_bytes,  int32_t* out_eof) {
  clear_error();
  radicle_c_detail::zero_outs(out_pcm_bytes, out_eof);
  if (!decoder || !decoder->decoder || !out_rgba || !out_pcm_bytes || !out_eof) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder, out_rgba, out_pcm_bytes and out_eof are required");
  }
  if (pcm_capacity > 0 && !out_pcm) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_pcm is required when pcm_capacity > 0");
  return guard_video("unknown exception while decoding Bink 2 frame", [&] {
    size_t pcm_written = 0;
    const std::span<std::byte> rgba_span(reinterpret_cast<std::byte*>(out_rgba), rgba_capacity);
    const std::span<std::byte> pcm_span =
        (out_pcm && pcm_capacity > 0)
            ? std::span<std::byte>(reinterpret_cast<std::byte*>(out_pcm), pcm_capacity)
            : std::span<std::byte>{};
    const bool decoded = decoder->decoder->decode_next_frame(rgba_span, pcm_span, pcm_written);
    *out_pcm_bytes = pcm_written;
    *out_eof = decoded ? 0 : 1;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_bk2_decoder_seek(radicle_bk2_decoder* decoder, uint32_t frame_index) {
  clear_error();
  if (!decoder || !decoder->decoder) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "decoder is required");
  return guard_video("unknown exception while seeking Bink 2 decoder", [&] {
    decoder->decoder->seek_frame(frame_index);
    return RADICLE_STATUS_OK;
  });
}

}

// --- c_api_hkx_file_ops.cpp ---
namespace {

constexpr CopyMessages k_hkx_text{"out_bytes and out_size are required", "failed to allocate HKX output bytes"};

}

extern "C" {

RADICLE_API radicle_status radicle_hkx_status_name(int32_t status, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("radicle_hkx_status_name failed", [&]() -> radicle_status {
    clear_error();
    const auto name = std::string(fo4::hkx::status_name(static_cast<fo4::hkx::HkxStatus>(status)));
    return radicle_c_detail::copy_out_bytes(name, out_bytes, out_size, k_hkx_text);
  });
}

RADICLE_API radicle_status radicle_hkx_read_file(const char* path, radicle_hkx** out_hkx) {
  return guard_io_exceptions("radicle_hkx_read_file failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path || !out_hkx) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_hkx are required");
    *out_hkx = nullptr;
    const auto bytes = fo4::io::read_binary_file(utf8_path(path));
    return radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), out_hkx);
  });
}

RADICLE_API radicle_status radicle_hkx_file_sha256(const char* path, uint8_t** out_bytes, size_t* out_size) {
  return guard_io_exceptions("radicle_hkx_file_sha256 failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path is required");
    const auto digest = fo4::io::sha256_hex(fo4::io::read_binary_file(utf8_path(path)));
    return radicle_c_detail::copy_out_bytes(digest, out_bytes, out_size, k_hkx_text);
  });
}

RADICLE_API radicle_status radicle_hkx_skeleton_bone_names_file(const char* path,
                                                                char*** out_names,
                                                                size_t* out_count) {
  return guard_io_exceptions("radicle_hkx_skeleton_bone_names_file failed", [&]() -> radicle_status {
    clear_error();
    if (!path || !*path || !out_names || !out_count) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path, out_names and out_count are required");
    }
    const auto names = fo4::hkx::read_skeleton_bone_names_file(utf8_path(path));
    return copy_strings(names, out_names, out_count);
  });
}

}

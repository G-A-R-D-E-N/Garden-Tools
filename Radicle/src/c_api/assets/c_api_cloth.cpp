#include "fo4/c_api_collision_plain.h"

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"
#include "fo4/cloth/cloth_profile.hpp"
#include "fo4/nif/havok/hcl_cloth.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <vector>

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
  const auto& rows = cloth->value.*member;
  if (index >= rows.size()) {
    std::string message = std::string(what) + " index is out of range";
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    return nullptr;
  }
  return &rows[index];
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
    if (!bytes || size == 0 || !out_cloth) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and out_cloth are required");
    }
    const auto pack = fo4::nif::read_hknp_packfile(
        std::span<const std::byte>(reinterpret_cast<const std::byte*>(bytes), size));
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
    if (!nif || !out_cloth) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out_cloth are required");
    }
    const auto& blocks = nif->file.blocks();
    if (block >= blocks.size()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block index is out of range");
    }
    const auto& info = blocks[block];
    if (info.type != "BSClothExtraData") {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "block is not a BSClothExtraData block");
    }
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

radicle_status radicle_cloth_read_summary(const radicle_cloth* cloth, radicle_cloth_summary* out_summary) {
  return guard_exceptions("unknown exception while reading cloth summary", [&]() -> radicle_status {
    clear_error();
    if (!cloth || !out_summary) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "cloth and out_summary are required");
    }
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

radicle_status radicle_cloth_collidable_read(const radicle_cloth* cloth,
                                             size_t index,
                                             radicle_cloth_collidable_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth collidable", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::collidables, index, "collidable", status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    radicle_cloth_collidable_info info{};
    info.object = row->object;
    for (size_t r = 0; r < 4; ++r) {
      for (size_t c = 0; c < 4; ++c) info.transform[r * 4 + c] = row->transform[r][c];
    }
    info.pinch_detection_radius = row->pinch_detection_radius;
    info.shape_object =
        row->shape_object == fo4::nif::k_no_object ? int64_t{-1} : static_cast<int64_t>(row->shape_object);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_collidable_name(const radicle_cloth* cloth,
                                             size_t index,
                                             uint8_t** out_bytes,
                                             size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth collidable name", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::collidables, index, "collidable", status);
    if (!row) return status;
    return copy_out(row->name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_capsule_read(const radicle_cloth* cloth,
                                          size_t index,
                                          radicle_cloth_capsule_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth capsule", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::capsules, index, "capsule", status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    radicle_cloth_capsule_info info{};
    info.object = row->object;
    std::memcpy(info.start, row->start.data(), sizeof info.start);
    std::memcpy(info.end, row->end.data(), sizeof info.end);
    std::memcpy(info.dir, row->dir.data(), sizeof info.dir);
    info.radius = row->radius;
    info.cap_len_sqr_inv = row->cap_len_sqr_inv;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_tapered_capsule_read(const radicle_cloth* cloth,
                                                  size_t index,
                                                  radicle_cloth_tapered_capsule_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth tapered capsule", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::tapered_capsules, index, "tapered capsule", status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    radicle_cloth_tapered_capsule_info info{};
    info.object = row->object;
    info.small_radius = row->small_radius;
    info.big_radius = row->big_radius;
    info.length = row->length;
    info.depth = row->depth;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_bone_name(const radicle_cloth* cloth,
                                       size_t index,
                                       uint8_t** out_bytes,
                                       size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth bone name", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::bone_names, index, "bone", status);
    if (!row) return status;
    return copy_out(*row, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_sim_mesh_read(const radicle_cloth* cloth,
                                           size_t index,
                                           radicle_cloth_sim_mesh_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth sim mesh", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh", status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    radicle_cloth_sim_mesh_info info{};
    info.object = row->object;
    std::memcpy(info.gravity, row->gravity.data(), sizeof info.gravity);
    info.global_damping_per_second = row->global_damping_per_second;
    info.collision_tolerance = row->collision_tolerance;
    info.sub_steps = row->sub_steps;
    info.pinch_detection_enabled = row->pinch_detection_enabled ? 1 : 0;
    info.landscape_collision_enabled = row->landscape_collision_enabled ? 1 : 0;
    info.transfer_motion_enabled = row->transfer_motion_enabled ? 1 : 0;
    info.particle_count = row->particle_count;
    info.fixed_particle_count = row->fixed_particles.size();
    info.triangle_index_count = row->triangle_indices.size();
    info.total_mass = row->total_mass;
    info.max_collision_pairs = row->max_collision_pairs;
    info.max_particle_radius = row->max_particle_radius;
    info.do_normals = row->do_normals ? 1 : 0;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_sim_mesh_name(const radicle_cloth* cloth,
                                           size_t index,
                                           uint8_t** out_bytes,
                                           size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth sim mesh name", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh", status);
    if (!row) return status;
    return copy_out(row->name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_sim_mesh_fixed_particles(const radicle_cloth* cloth,
                                                      size_t index,
                                                      uint16_t** out_values,
                                                      size_t* out_count) {
  return guard_exceptions("unknown exception while reading cloth fixed particles", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh", status);
    if (!row) return status;
    return copy_out(row->fixed_particles, out_values, out_count, k_u16s);
  });
}

radicle_status radicle_cloth_sim_mesh_triangle_indices(const radicle_cloth* cloth,
                                                       size_t index,
                                                       uint16_t** out_values,
                                                       size_t* out_count) {
  return guard_exceptions("unknown exception while reading cloth triangle indices", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::sim_cloths, index, "sim mesh", status);
    if (!row) return status;
    return copy_out(row->triangle_indices, out_values, out_count, k_u16s);
  });
}

radicle_status radicle_cloth_buffer_read(const radicle_cloth* cloth,
                                         size_t index,
                                         radicle_cloth_buffer_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth buffer metadata", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::buffers, index, "buffer", status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    radicle_cloth_buffer_info info{};
    info.object = row->object;
    info.type = row->type;
    info.sub_type = row->sub_type;
    info.num_vertices = row->num_vertices;
    info.num_triangles = row->num_triangles;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_buffer_name(const radicle_cloth* cloth,
                                         size_t index,
                                         uint8_t** out_bytes,
                                         size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth buffer name", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::buffers, index, "buffer", status);
    if (!row) return status;
    return copy_out(row->name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_buffer_class_name(const radicle_cloth* cloth,
                                               size_t index,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth buffer class name", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = pick_row(cloth, &fo4::nif::HclCloth::buffers, index, "buffer", status);
    if (!row) return status;
    return copy_out(row->class_name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_profile_path(const char* outfit_nif, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while resolving cloth profile path", [&]() -> radicle_status {
    clear_error();
    if (!outfit_nif) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "outfit_nif is required");
    const std::string path = fo4::cloth::cloth_profile_path(outfit_nif);
    return copy_out(path, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_profile_parse(const char* json, radicle_cloth_profile** out_profile) {
  return guard_exceptions("unknown exception while parsing cloth profile", [&]() -> radicle_status {
    clear_error();
    if (out_profile) *out_profile = nullptr;
    if (!json || !out_profile) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "json and out_profile are required");
    }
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
    if (!profile || !out_count) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile and out_count are required");
    }
    *out_count = profile->value.bones.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_profile_bone_read(const radicle_cloth_profile* profile,
                                               size_t index,
                                               radicle_cloth_profile_bone_info* out_info) {
  return guard_exceptions("unknown exception while reading cloth profile bone", [&]() -> radicle_status {
    clear_error();
    if (!profile || !out_info) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile and out_info are required");
    }
    if (index >= profile->value.bones.size()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone index is out of range");
    }
    const auto& bone = profile->value.bones[index];
    radicle_cloth_profile_bone_info info{};
    info.scale_x = bone.scale.x;
    info.scale_y = bone.scale.y;
    info.scale_z = bone.scale.z;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_cloth_profile_bone_name(const radicle_cloth_profile* profile,
                                               size_t index,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  return guard_exceptions("unknown exception while reading cloth profile bone name", [&]() -> radicle_status {
    clear_error();
    if (!profile) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile is required");
    if (index >= profile->value.bones.size()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bone index is out of range");
    }
    return copy_out(profile->value.bones[index].name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_cloth_profile_serialize(const radicle_cloth_profile* profile,
                                               uint8_t** out_bytes,
                                               size_t* out_size) {
  return guard_exceptions("unknown exception while serializing cloth profile", [&]() -> radicle_status {
    clear_error();
    if (!profile) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "profile is required");
    const std::string text = fo4::cloth::serialize_cloth_profile(profile->value);
    return copy_out(text, out_bytes, out_size, k_string);
  });
}

}  // extern "C"

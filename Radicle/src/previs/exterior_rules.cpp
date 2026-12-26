#include "fo4/previs/precombine_plan.hpp"
#include "precombine_math.hpp"
#include "fo4/forms/cell.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include "fo4/core/hash.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include <cctype>
#include <exception>
#include <string_view>

namespace fo4::previs {
namespace {

constexpr double k_workshop_point_lift = 3.0;
constexpr const char* k_workshop_primitive_keyword = "WorkshopLinkedPrimitive";
constexpr std::array k_link_sources{"REFR", "ACHR", "PGRE", "PHZD", "PMIS", "PARW", "PBAR", "PBEA", "PCON", "PFLA"};

void collect_persistent_references(const env::Environment& env, const FormKey& world, ExteriorWorkshop& out) {
  const auto index = env.find_plugin(world.owner().filename());
  if (!index) return;
  const auto* cell = forms::find_persistent_exterior_cell(env.plugin(*index), world);
  if (cell == nullptr) return;
  for (auto& row : env::list_cell_references(env, cell->form_key).references) {
    if (!row.persistent) continue;
    const auto grid = std::make_pair(static_cast<std::int32_t>(std::floor(row.transform.x / 4096.0)),
                                     static_cast<std::int32_t>(std::floor(row.transform.y / 4096.0)));
    out.persistent_by_grid[grid].push_back(std::move(row));
  }
}

}  // namespace

ExteriorWorkshop build_exterior_workshop(const env::Environment& env, const FormKey& world) {
  ExteriorWorkshop out;
  const auto lnam = Signature::from_string("LNAM");
  std::map<FormKey, std::vector<FormKey>> lists;
  for (const auto* ref : env.winners_of(Signature::from_string("FLST"))) {
    if (ref == nullptr || ref->record == nullptr) continue;
    auto& members = lists[ref->record->form_key];
    for (const auto& sub : ref->record->subrecords) {
      if (sub.signature != lnam || sub.data.size() < 4) continue;
      members.push_back(env.resolve_link(*ref, RawFormId{detail::read_u32_le(sub.data, 0)}));
    }
  }
  for (const auto* ref : env.winners_of(Signature::from_string("COBJ"))) {
    if (ref == nullptr || ref->record == nullptr) continue;
    const auto* cnam = find_subrecord(*ref->record, Signature::from_string("CNAM"));
    if (cnam == nullptr || cnam->data.size() < 4) continue;
    const auto created = env.resolve_link(*ref, RawFormId{detail::read_u32_le(cnam->data, 0)});
    if (created.owner().empty()) continue;
    out.items.insert(created);
    if (const auto found = lists.find(created); found != lists.end()) out.items.insert(found->second.begin(), found->second.end());
  }
  const auto xlkr = Signature::from_string("XLKR");
  for (const char* source : k_link_sources) {
    for (const auto* ref : env.winners_of(Signature::from_string(source))) {
      if (ref == nullptr || ref->record == nullptr) continue;
      for (const auto& sub : ref->record->subrecords) {
        if (sub.signature != xlkr || sub.data.size() < 8) continue;
        if (detail::is_ignored_link_keyword(env.resolve_link(*ref, RawFormId{detail::read_u32_le(sub.data, 0)}))) continue;
        out.link_targets.insert(env.resolve_link(*ref, RawFormId{detail::read_u32_le(sub.data, 4)}));
      }
    }
  }
  collect_persistent_references(env, world, out);
  const auto* keyword = env.find_by_editor_id(k_workshop_primitive_keyword, Signature::from_string("KYWD"));
  if (keyword == nullptr || keyword->record == nullptr) return out;
  const auto wanted = keyword->record->form_key;
  for (const auto* ref : env.winners_of(Signature::from_string("REFR"))) {
    if (ref == nullptr || ref->record == nullptr || ref->world == env::RecordRef::k_no_container) continue;
    if (env.container(ref->world) != world) continue;
    const auto* xprm = find_subrecord(*ref->record, Signature::from_string("XPRM"));
    const auto* data = find_subrecord(*ref->record, Signature::from_string("DATA"));
    if (xprm == nullptr || xprm->data.size() < 12 || data == nullptr || data->data.size() < 24) continue;
    const bool linked = std::ranges::any_of(ref->record->subrecords, [&](const Subrecord& sub) {
      return sub.signature == xlkr && sub.data.size() >= 4 &&
             env.resolve_link(*ref, RawFormId{detail::read_u32_le(sub.data, 0)}) == wanted;
    });
    if (!linked) continue;
    ExteriorWorkshopBox box;
    for (std::size_t a = 0; a < 3; ++a) {
      box.centre[a] = detail::read_f32_le(data->data, 4 * a);
      box.half[a] = detail::read_f32_le(xprm->data, 4 * a);
    }
    box.rotation = detail::euler_matrix(detail::read_f32_le(data->data, 12), detail::read_f32_le(data->data, 16),
                                        detail::read_f32_le(data->data, 20));
    const double diagonal = std::sqrt(box.half[0] * box.half[0] + box.half[1] * box.half[1] + box.half[2] * box.half[2]);
    box.reach_squared = (diagonal + k_workshop_point_lift) * (diagonal + k_workshop_point_lift);
    out.boxes.push_back(box);
  }
  return out;
}

bool exterior_workshop_covers(const ExteriorWorkshop& workshop, const FormKey& base, const std::array<double, 3>& position) {
  if (!workshop.items.contains(base)) return false;
  const std::array<double, 3> point{position[0], position[1], position[2] + k_workshop_point_lift};
  for (const auto& box : workshop.boxes) {
    std::array<double, 3> delta{};
    for (std::size_t a = 0; a < 3; ++a) delta[a] = point[a] - box.centre[a];
    if (delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2] > box.reach_squared) continue;
    bool inside = true;
    for (std::size_t k = 0; k < 3 && inside; ++k) {
      double along = 0.0;
      for (std::size_t a = 0; a < 3; ++a) along += box.rotation[a][k] * delta[a];
      inside = std::abs(along) <= box.half[k];
    }
    if (inside) return true;
  }
  return false;
}

std::vector<ExteriorBoundSphere> scol_bound_spheres(
    std::span<const env::ScolPart> parts,
    const std::function<std::vector<ExteriorBoundSphere>(std::string_view model_path)>& model_spheres) {
  std::vector<ExteriorBoundSphere> out;
  for (const auto& part : parts) {
    const auto spheres = model_spheres(part.model_path);
    for (const auto& placement : part.placements) {
      const auto rotation = detail::euler_matrix(placement.rx, placement.ry, placement.rz);
      const double scale = placement.scale;
      for (const auto& sphere : spheres) {
        const std::array<double, 3> local{sphere.centre[0] * scale, sphere.centre[1] * scale, sphere.centre[2] * scale};
        ExteriorBoundSphere placed;
        placed.radius = sphere.radius * scale;
        const std::array<double, 3> position{placement.x, placement.y, placement.z};
        for (std::size_t a = 0; a < 3; ++a) {
          placed.centre[a] = position[a] + rotation[a][0] * local[0] + rotation[a][1] * local[1] + rotation[a][2] * local[2];
        }
        out.push_back(placed);
      }
    }
  }
  return out;
}

}  // namespace fo4::previs

namespace fo4::previs {
namespace {

std::string normalize_path_key(std::string path) {
  std::ranges::transform(path, path.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  std::ranges::replace(path, '/', '\\');
  return path;
}

bool has_usable_model(const fo4::env::CellReferenceListing& row) {
  if (row.initially_disabled) return false;
  if (!row.base_info.has_value()) return false;
  if (row.base_info->editor_marker) return false;
  return !row.base_info->model_path.empty();
}

bool is_stat_group(const fo4::env::CellReferenceListing& row) {
  return has_usable_model(row) && row.base_info->signature == fo4::Signature::from_string("STAT");
}

bool has_subrecord(const Record& record, Signature signature) {
  return std::ranges::any_of(record.subrecords, [&](const Subrecord& sub) { return sub.signature == signature; });
}

std::string own_model_path(const Record& base) {
  for (const auto& sub : base.subrecords) {
    if (sub.signature != Signature::from_string("MODL")) continue;
    std::string text;
    for (const auto byte : sub.data) {
      if (byte == std::byte{0}) break;
      text.push_back(static_cast<char>(byte));
    }
    return text;
  }
  return {};
}

constexpr std::uint32_t k_marker_flag = 0x00800000u;
// Invariant: every XLKR counts, and a link whose keyword is not the ignored one marks the reference linked.
bool has_linked_reference(const env::Environment& env, const env::RecordRef& reference) {
  for (const auto& sub : reference.record->subrecords) {
    if (sub.signature != Signature::from_string("XLKR")) continue;
    if (sub.data.size() < 4) return true;
    if (!detail::is_ignored_link_keyword(env.resolve_link(reference, RawFormId{detail::read_u32_le(sub.data, 0)}))) return true;
  }
  return false;
}

// Constraint: data-fitted to vanilla; the only place exterior eligibility is decided, and an empty result refuses.
std::string exterior_ck_model(const env::Environment& env,
                              const fo4::env::CellReferenceListing& row,
                              const env::RecordRef& reference,
                              const ExteriorWorkshop& workshop) {
  if (row.initially_disabled || !row.base_info.has_value() || !row.base.has_value()) return {};
  const auto signature = row.base_info->signature;
  if (signature != Signature::from_string("STAT") && signature != Signature::from_string("SCOL")) return {};
  const auto* base = env.winner(*row.base);
  if (base == nullptr || base->record == nullptr || base->record->header.flags.test(k_marker_flag)) return {};
  auto model = own_model_path(*base->record);
  if (model.empty()) return {};
  static const std::array<Signature, 3> dynamic{Signature::from_string("XATR"), Signature::from_string("XLRT"),
                                                Signature::from_string("XEMI")};
  if (std::ranges::any_of(dynamic, [&](Signature sub) { return has_subrecord(*reference.record, sub); })) return {};
  if (has_linked_reference(env, reference)) return {};
  const std::array<double, 3> position{row.transform.x, row.transform.y, row.transform.z};
  if (exterior_workshop_covers(workshop, *row.base, position)) return {};
  return model;
}

// Invariant: the first matching reason wins, so each refused reference is counted once.
bool refused_reference(const env::Environment& env, const FormKey& reference, PrecombineSkipCounts& skipped) {
  const auto* ref = env.winner(reference);
  if (ref == nullptr || ref->record == nullptr || ref->record->header.flags.is_deleted()) return true;
  if (has_subrecord(*ref->record, Signature::from_string("VMAD"))) {
    ++skipped.scripted;
    return true;
  }
  if (has_subrecord(*ref->record, Signature::from_string("XESP"))) {
    ++skipped.enable_parent;
    return true;
  }
  return false;
}

std::string plugin_name_at(const fo4::env::Environment& env, std::size_t plugin_index) {
  if (plugin_index >= env.plugins().size()) return {};
  return std::string(env.plugins()[plugin_index].key.filename());
}

}

std::optional<PrecombinePlan> build_precombine_plan(const env::Environment& env,
                                                      const FormKey& cell,
                                                      std::string_view plugin_filename,
                                                      std::size_t min_instances,
                                                      const PrecombineLodTargets& lod_targets,
                                                      bool exterior_ck_filter,
                                                      const ExteriorWorkshop* workshop) {
  if (min_instances < 1) min_instances = 1;
  const auto summary = env::describe_cell(env, cell);
  if (!summary) return std::nullopt;
  // Constraint: exterior cells plan their own temporary children, so only an unknown cell is refused here.

  PrecombinePlan out;
  out.cell = cell;
  out.plugin = std::string(plugin_filename);
  out.interior = summary->interior;
  if (!summary->interior) out.grid = summary->grid;
  const bool ck_filter = exterior_ck_filter && out.grid.has_value();
  std::optional<ExteriorWorkshop> built_workshop;
  if (ck_filter && workshop == nullptr) {
    built_workshop = build_exterior_workshop(env, summary->worldspace.value_or(FormKey{}));
    workshop = &*built_workshop;
  }

  const auto listing = env::list_cell_references(env, cell);
  const auto own_plugin_key = normalize_path_key(std::string(plugin_filename));
  std::map<std::string, std::pair<std::string, std::vector<PrecombinePlanInstance>>, std::less<>> groups;

  std::vector<const env::CellReferenceListing*> rows;
  for (const auto& row : listing.references) rows.push_back(&row);
  if (ck_filter) {
    const auto found = workshop->persistent_by_grid.find({out.grid->x, out.grid->y});
    if (found != workshop->persistent_by_grid.end()) {
      for (const auto& row : found->second) rows.push_back(&row);
    }
  }
  for (const auto* row_ptr : rows) {
    const auto& row = *row_ptr;
    // Constraint: with the exterior filter a persistent reference joins unless an XLKR targets it.
    if (row.persistent && !(ck_filter && !workshop->link_targets.contains(row.key))) continue;
    ++out.temporary_considered;
    std::string model_path;
    if (ck_filter) {
      const auto* winner = env.winner(row.key);
      if (winner == nullptr || winner->record == nullptr) continue;
      model_path = exterior_ck_model(env, row, *winner, *workshop);
      if (model_path.empty()) continue;
    } else if (is_stat_group(row)) {
      model_path = row.base_info->model_path;
    } else {
      continue;
    }
    if (!row.base.has_value()) continue;
    const auto owner = normalize_path_key(plugin_name_at(env, row.winning_plugin));
    if (owner.empty() || owner != own_plugin_key) {
      if (owner.empty()) ++out.skipped.unresolved_plugin;
      else ++out.skipped.foreign_plugin;
      continue;
    }
    if (refused_reference(env, row.key, out.skipped)) continue;

    PrecombinePlanInstance inst;
    inst.reference = row.key;
    // Constraint: the base object's own NonOccluder bit decides it, so a NonOccluder object is never an occluder box.
    if (const auto* base = env.winner(*row.base)) {
      inst.occludes = !base->record->header.flags.test(RecordFlags::non_occluder);
      inst.bounds = env::decode_object_bounds(*base->record);
    }
    if (!row.editor_id.empty()) inst.editor_id = row.editor_id;
    if (ck_filter && row.base_info.has_value()) inst.scol_parts = row.base_info->scol_parts;
    inst.transform.x = row.transform.x;
    inst.transform.y = row.transform.y;
    inst.transform.z = row.transform.z;
    inst.transform.rx = row.transform.rx;
    inst.transform.ry = row.transform.ry;
    inst.transform.rz = row.transform.rz;
    inst.scale = row.scale;
    const auto key = normalize_path_key(model_path);
    auto& bucket = groups[key];
    if (bucket.first.empty()) bucket.first = model_path;
    bucket.second.push_back(std::move(inst));
  }

  for (auto& [key, bucket] : groups) {
    if (bucket.second.size() < min_instances) continue;
    std::ranges::sort(bucket.second, [](const PrecombinePlanInstance& left, const PrecombinePlanInstance& right) {
      return left.reference.local() < right.reference.local();
    });
    out.groups.push_back(PrecombineModelGroup{
        .model_path = bucket.first, .instances = std::move(bucket.second), .lod_target = std::nullopt});
  }
  std::ranges::sort(out.groups, [](const PrecombineModelGroup& left, const PrecombineModelGroup& right) {
    return left.model_path < right.model_path;
  });
  attach_lod_targets(out, lod_targets);
  return out;
}

void attach_lod_targets(PrecombinePlan& plan, const PrecombineLodTargets& lod_targets) {
  PrecombineLodTargets normalized;
  for (const auto& [path, target] : lod_targets) {
    normalized[normalize_path_key(path)] = target;
  }
  plan.lod_targets = normalized;
  for (auto& group : plan.groups) {
    // Constraint: a stale pin must not survive a re-attach, so every group starts without one.
    group.lod_target.reset();
    if (const auto pinned = normalized.find(normalize_path_key(group.model_path)); pinned != normalized.end()) {
      group.lod_target = pinned->second;
    }
  }
}

namespace {

constexpr double k_cell_size = 4096.0;
constexpr int k_levels_xy = 2;
constexpr int k_levels_z = 4;
constexpr double k_small_radius = 100.0;
constexpr std::uint32_t k_class_shift = 2;
constexpr std::uint32_t k_category_shift = 30;
constexpr std::size_t k_bitmap_dwords = 5;

using detail::Matrix;
using detail::euler_matrix;
using detail::merge_spheres;

struct Affine {
  std::array<double, 3> t{};
  std::array<double, 9> r{};
  double s{1.0};
};

Affine to_affine(const nif::Transform& transform) {
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) out.t[i] = transform.t[i];
  for (std::size_t i = 0; i < 9; ++i) out.r[i] = transform.r[i];
  out.s = transform.s;
  return out;
}

Affine compose(const Affine& outer, const Affine& inner) {
  Affine out;
  for (std::size_t a = 0; a < 3; ++a) {
    double moved = 0.0;
    for (std::size_t b = 0; b < 3; ++b) moved += outer.r[3 * a + b] * inner.t[b];
    out.t[a] = outer.s * moved + outer.t[a];
    for (std::size_t b = 0; b < 3; ++b) {
      double value = 0.0;
      for (std::size_t k = 0; k < 3; ++k) value += outer.r[3 * a + k] * inner.r[3 * k + b];
      out.r[3 * a + b] = value;
    }
  }
  out.s = outer.s * inner.s;
  return out;
}

bool by_reference(const PrecombineMeshMember& left, const PrecombineMeshMember& right) {
  return left.instance.reference.local() < right.instance.reference.local();
}

}  // namespace

namespace {

constexpr std::size_t k_constraint_count_at = 0x58;
constexpr std::uint32_t k_array_size_mask = 0x3FFFFFFFu;

std::vector<ExteriorBoundSphere> placed_shape_spheres(const nif::NifFile& file) {
  std::vector<ExteriorBoundSphere> out;
  for (std::uint32_t block = 0; block < file.blocks().size(); ++block) {
    if (!nif::is_shape_block_type(file.blocks()[block].type)) continue;
    const auto sphere = nif::shape_bounding_sphere(file, block);
    if (sphere[3] <= 0.0f) continue;
    auto at = to_affine(nif::block_transform(file, block));
    std::uint32_t current = block;
    for (std::size_t steps = 0; steps < file.blocks().size(); ++steps) {
      const auto parent = file.parent(current);
      if (parent < 0 || file.parent(static_cast<std::uint32_t>(parent)) < 0) break;
      current = static_cast<std::uint32_t>(parent);
      at = compose(to_affine(nif::block_transform(file, current)), at);
    }
    ExteriorBoundSphere placed;
    for (std::size_t a = 0; a < 3; ++a) {
      double moved = 0.0;
      for (std::size_t b = 0; b < 3; ++b) moved += at.r[3 * a + b] * static_cast<double>(sphere[b]);
      placed.centre[a] = moved * at.s + at.t[a];
    }
    placed.radius = static_cast<double>(sphere[3]) * at.s;
    out.push_back(placed);
  }
  return out;
}

// Invariant: the oracle matches these substrings of every block type name, so a type that merely contains one counts.
bool names_a_controller(std::string_view type) {
  static constexpr std::array<std::string_view, 4> parts{"Controller", "Interpolator", "PSys", "Billboard"};
  return std::ranges::any_of(parts, [&](std::string_view part) { return type.find(part) != std::string_view::npos; });
}

bool has_physics_constraints(const nif::NifFile& file) {
  try {
    for (const auto& blob : nif::read_collision_blobs(file)) {
      if (blob.type != nif::k_physics_system_type) continue;
      const auto pack = nif::read_hknp_packfile(blob.bytes);
      if (pack.objects.empty() || pack.objects.front().bytes.size() < k_constraint_count_at + 4) continue;
      if ((detail::read_u32_le(pack.objects.front().bytes, k_constraint_count_at) & k_array_size_mask) != 0) return true;
    }
  } catch (const std::exception&) {
    return false;
  }
  return false;
}

}  // namespace

std::vector<ExteriorBoundSphere> model_bound_spheres(std::span<const std::byte> nif_bytes) {
  try {
    return placed_shape_spheres(nif::read_nif(nif_bytes));
  } catch (const std::exception&) {
    return {};
  }
}

ExteriorModelFacts exterior_model_facts(std::span<const std::byte> nif_bytes) {
  ExteriorModelFacts out;
  try {
    const auto file = nif::read_nif(nif_bytes);
    out.spheres = placed_shape_spheres(file);
    for (const auto& block : file.blocks()) {
      const bool controller = names_a_controller(block.type);
      out.traits.controlled = out.traits.controlled || controller;
      out.traits.animated = out.traits.animated || controller || block.type == "BSOrderedNode" ||
                            block.type == "BSBehaviorGraphExtraData";
    }
    out.traits.constrained = has_physics_constraints(file);
  } catch (const std::exception&) {
    return {};
  }
  return out;
}

double cell_land_min_height(const env::Environment& env, const FormKey& cell) {
  const auto* land = env.cell_landscape(cell);
  if (land == nullptr || land->record == nullptr || land->record->header.flags.is_deleted()) return 0.0;
  try {
    const auto heights = env::decode_land_heights(env::decode_landscape(env, *land));
    if (!heights) return 0.0;
    return static_cast<double>(*std::ranges::min_element(heights->heights));
  } catch (const env::WorldDecodeError&) {
    return 0.0;
  }
}

std::array<std::uint32_t, 5> exterior_voxel_bitmap(const std::array<double, 3>& centre, double radius) {
  std::array<std::uint32_t, k_bitmap_dwords> bitmap{};
  constexpr double half_xy = k_cell_size / 2 / k_levels_xy;
  constexpr double half_z = k_cell_size / 2 / k_levels_z;
  for (int x = 0; x < k_levels_xy; ++x) {
    for (int y = 0; y < k_levels_xy; ++y) {
      for (int z = 0; z < k_levels_z; ++z) {
        if (std::abs(centre[0] - (x * 2 + 1) * half_xy) <= half_xy + radius &&
            std::abs(centre[1] - (y * 2 + 1) * half_xy) <= half_xy + radius &&
            std::abs(centre[2] - (z * 2 + 1) * half_z) <= half_z + radius) {
          bitmap[static_cast<std::size_t>(z)] |= 1u << (x * (k_levels_xy + 1) + y);
        }
      }
    }
  }
  return bitmap;
}

std::uint32_t exterior_bitmap_class(const std::array<std::uint32_t, 5>& bitmap) {
  std::array<std::byte, 4 * k_bitmap_dwords> bytes{};
  for (std::size_t i = 0; i < k_bitmap_dwords; ++i) {
    for (std::size_t b = 0; b < 4; ++b) bytes[4 * i + b] = static_cast<std::byte>((bitmap[i] >> (8 * b)) & 0xFFu);
  }
  return fo4::crc32_raw(bytes) >> k_class_shift;
}

std::optional<ExteriorBoundSphere> precombine_world_bound(const PrecombinePlanInstance& instance,
                                                          std::span<const ExteriorBoundSphere> spheres,
                                                          const std::array<double, 3>& origin) {
  const double scale = instance.scale;
  const auto rotation = euler_matrix(instance.transform.rx, instance.transform.ry, instance.transform.rz);
  const std::array<double, 3> position{instance.transform.x, instance.transform.y, instance.transform.z};
  std::optional<ExteriorBoundSphere> merged;
  for (const auto& sphere : spheres) {
    const std::array<double, 3> local{sphere.centre[0] * scale, sphere.centre[1] * scale, sphere.centre[2] * scale};
    ExteriorBoundSphere world;
    world.radius = sphere.radius * scale;
    for (std::size_t a = 0; a < 3; ++a) {
      world.centre[a] = position[a] - origin[a] + rotation[a][0] * local[0] + rotation[a][1] * local[1] +
                        rotation[a][2] * local[2];
    }
    merged = merged ? merge_spheres(*merged, world) : world;
  }
  return merged;
}

std::optional<std::uint32_t> precombine_mesh_id(const PrecombinePlanInstance& instance,
                                                std::span<const ExteriorBoundSphere> spheres,
                                                const env::CellGrid& grid,
                                                double land_min_height) {
  const std::array<double, 3> origin{grid.x * k_cell_size, grid.y * k_cell_size, land_min_height};
  const auto merged = precombine_world_bound(instance, spheres, origin);
  if (!merged) return std::nullopt;
  const std::uint32_t category = (merged->radius < k_small_radius ? 1u : 0u) | (instance.occludes ? 0u : 2u);
  return category << k_category_shift | exterior_bitmap_class(exterior_voxel_bitmap(merged->centre, merged->radius));
}

ExteriorGrouping group_exterior_instances(const PrecombinePlan& plan, const ExteriorGroupingSources& sources) {
  ExteriorGrouping out;
  std::map<std::uint32_t, PrecombineMeshGroup> by_id;
  std::map<std::string, std::vector<ExteriorBoundSphere>, std::less<>> part_spheres;
  std::map<std::string, ExteriorModelTraits, std::less<>> traits_of;
  const auto traits_for = [&](const std::string& model) {
    if (!plan.grid.has_value() || !sources.model_traits) return ExteriorModelTraits{};
    const auto found = traits_of.find(model);
    return found != traits_of.end() ? found->second : traits_of.emplace(model, sources.model_traits(model)).first->second;
  };
  const auto spheres_for_part = [&](std::string_view model) {
    const std::string key(model);
    auto found = part_spheres.find(key);
    if (found == part_spheres.end()) {
      found = part_spheres.emplace(key, sources.model_spheres ? sources.model_spheres(model)
                                                               : std::vector<ExteriorBoundSphere>{}).first;
    }
    return found->second;
  };
  for (const auto& group : plan.groups) {
    const auto traits = traits_for(group.model_path);
    const bool group_refused = traits.animated || traits.constrained;
    std::vector<ExteriorBoundSphere> spheres;
    if (plan.grid.has_value() && sources.model_spheres && !group_refused) spheres = sources.model_spheres(group.model_path);
    for (const auto& instance : group.instances) {
      PrecombineMeshMember member{group.model_path, instance};
      const bool part_animated = std::ranges::any_of(instance.scol_parts, [&](const env::ScolPart& part) {
        return traits_for(part.model_path).controlled;
      });
      if (group_refused || part_animated) {
        out.refused.push_back(std::move(member));
        continue;
      }
      std::optional<std::uint32_t> id;
      if (plan.grid.has_value()) {
        const auto placed = scol_bound_spheres(instance.scol_parts, spheres_for_part);
        id = precombine_mesh_id(instance, placed.empty() ? spheres : placed, *plan.grid, sources.land_min_height);
      }
      if (!id.has_value()) {
        out.unbounded.push_back(std::move(member));
        continue;
      }
      auto& slot = by_id[*id];
      slot.mesh_id = *id;
      slot.members.push_back(std::move(member));
    }
  }
  for (auto& entry : by_id) {
    std::ranges::stable_sort(entry.second.members, by_reference);
    out.groups.push_back(std::move(entry.second));
  }
  std::ranges::stable_sort(out.unbounded, by_reference);
  std::ranges::stable_sort(out.refused, by_reference);
  return out;
}

XcriRaw xcri_from_exterior_grouping(const ExteriorGrouping& grouping, const PluginFormIdContext& dest) {
  XcriRaw out;
  for (const auto& group : grouping.groups) {
    out.mesh_ids.push_back(group.mesh_id);
    for (const auto& member : group.members) {
      out.refs.emplace_back(encode_plugin_form_id(member.instance.reference, dest).value(), group.mesh_id);
    }
  }
  std::ranges::sort(out.mesh_ids);
  out.mesh_ids.erase(std::unique(out.mesh_ids.begin(), out.mesh_ids.end()), out.mesh_ids.end());
  std::ranges::sort(out.refs, [](const auto& left, const auto& right) { return left.first < right.first; });
  return out;
}

PrecombineLodTargets lod_targets_from_json(const nlohmann::json& document) {
  PrecombineLodTargets targets;
  if (!document.is_object()) return targets;
  for (const auto& [path, entry] : document.items()) {
    if (path.empty()) continue;
    float level1 = 0.0f;
    float level2 = 0.0f;
    if (entry.is_array() && entry.size() == 2) {
      // Constraint: a pair is [level1, level2] triangle fractions, so a non-numeric member cannot pin a level.
      if (entry[0].is_number()) level1 = entry[0].get<float>();
      if (entry[1].is_number()) level2 = entry[1].get<float>();
    } else if (entry.is_object()) {
      if (entry.contains("level1") && entry["level1"].is_number()) level1 = entry["level1"].get<float>();
      if (entry.contains("level2") && entry["level2"].is_number()) level2 = entry["level2"].get<float>();
    } else {
      continue;
    }
    targets[path] = PrecombineLodTarget{level1, level2};
  }
  return targets;
}

XcriRaw xcri_from_plan(const PrecombinePlan& plan,
                       std::span<const std::uint32_t> oc_ids,
                       const PluginFormIdContext& dest) {
  XcriRaw out;
  if (oc_ids.size() != plan.groups.size()) return out;
  out.mesh_ids.assign(oc_ids.begin(), oc_ids.end());
  for (std::size_t group = 0; group < plan.groups.size(); ++group) {
    for (const auto& instance : plan.groups[group].instances) {
      out.refs.emplace_back(encode_plugin_form_id(instance.reference, dest).value(), oc_ids[group]);
    }
  }
  std::ranges::sort(out.refs, [](const auto& left, const auto& right) {
    return left.first < right.first;
  });
  return out;
}

XcriRaw xcri_from_group_ids(const PrecombinePlan& plan,
                           std::span<const std::uint32_t> group_ids,
                           const PluginFormIdContext& dest) {
  XcriRaw out;
  if (group_ids.size() != plan.groups.size()) return out;
  for (std::size_t group = 0; group < plan.groups.size(); ++group) {
    for (const auto& instance : plan.groups[group].instances) {
      out.refs.emplace_back(encode_plugin_form_id(instance.reference, dest).value(), group_ids[group]);
    }
  }
  std::ranges::sort(out.refs, [](const auto& left, const auto& right) {
    return left.first < right.first;
  });
  out.mesh_ids.assign(group_ids.begin(), group_ids.end());
  std::ranges::sort(out.mesh_ids);
  out.mesh_ids.erase(std::unique(out.mesh_ids.begin(), out.mesh_ids.end()), out.mesh_ids.end());
  return out;
}

PrecombineMaterialOrder order_plan_by_material(
    const PrecombinePlan& plan,
    const std::map<std::string, std::string, std::less<>>& material_by_model) {
  PrecombineMaterialOrder out;
  out.plan = plan;
  out.plan.groups.clear();
  std::vector<std::size_t> order(plan.groups.size());
  for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
  const auto material_of = [&](std::size_t index) {
    const auto found = material_by_model.find(plan.groups[index].model_path);
    return found == material_by_model.end() ? std::string{} : found->second;
  };
  std::ranges::stable_sort(order, [&](std::size_t left, std::size_t right) {
    const auto left_material = material_of(left);
    const auto right_material = material_of(right);
    if (left_material != right_material) return left_material < right_material;
    return plan.groups[left].model_path < plan.groups[right].model_path;
  });
  out.plan.groups.reserve(plan.groups.size());
  out.materials.reserve(plan.groups.size());
  for (const auto index : order) {
    out.plan.groups.push_back(plan.groups[index]);
    out.materials.push_back(material_of(index));
  }
  return out;
}

}

#include "fo4/previs/precombine_plan.hpp"

#include "precombine_math.hpp"

#include "fo4/forms/cell.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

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

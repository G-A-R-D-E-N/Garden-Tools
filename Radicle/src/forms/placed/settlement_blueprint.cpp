#include "fo4/forms/settlement_blueprint.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "../placed_reference_copy_internal.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <exception>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <numbers>
#include <system_error>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::uintmax_t k_file_size_limit = 64u * 1024u * 1024u;
constexpr std::uint32_t k_light_local_limit = 0xFFFu;

std::string text_of(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

std::string id_text_of(const nlohmann::json& object, const char* text_key, const char* decimal_key) {
  auto text = text_of(object, text_key);
  if (!text.empty()) return text;
  const auto found = object.find(decimal_key);
  if (found == object.end() || !found->is_number_unsigned()) return {};
  return std::format("{:X}", found->get<std::uint64_t>());
}

bool carries_data(const nlohmann::json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return false;
  if (found->is_string()) return !found->get<std::string>().empty();
  if (found->is_array() || found->is_object()) return !found->empty();
  return true;
}

bool read_number(const nlohmann::json& object, const char* key, double& value) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number()) return false;
  value = found->get<double>();
  return true;
}

BlueprintItem read_item(const nlohmann::json& source) {
  BlueprintItem item;
  if (!source.is_object()) {
    item.numbers_valid = false;
    return item;
  }
  item.name = text_of(source, "name");
  item.plugin_name = text_of(source, "plugin_name");
  item.form_id = id_text_of(source, "FormID", "FormID_dec");
  const char* const position_keys[] = {"posX", "posY", "posZ"};
  const char* const rotation_keys[] = {"rotX", "rotY", "rotZ"};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (!read_number(source, position_keys[axis], item.position[axis]) ||
        !read_number(source, rotation_keys[axis], item.rotation_degrees[axis])) {
      item.numbers_valid = false;
    }
  }
  if (source.contains("Scale") && !read_number(source, "Scale", item.scale)) item.numbers_valid = false;
  item.has_connected_objects = carries_data(source, "ConnectedObjects");
  item.has_extra_data = carries_data(source, "ExtraData");
  return item;
}

std::optional<std::uint32_t> parse_local_id(const std::string& text) {
  if (text.empty() || text.size() > 6) return std::nullopt;
  std::uint32_t value = 0;
  for (const char digit : text) {
    value <<= 4;
    if (digit >= '0' && digit <= '9') value |= static_cast<std::uint32_t>(digit - '0');
    else if (digit >= 'a' && digit <= 'f') value |= static_cast<std::uint32_t>(digit - 'a' + 10);
    else if (digit >= 'A' && digit <= 'F') value |= static_cast<std::uint32_t>(digit - 'A' + 10);
    else return std::nullopt;
  }
  return value;
}

bool finite_all(const std::array<double, 3>& values) {
  for (const double value : values) {
    if (!std::isfinite(value) || std::fabs(value) > 3.0e38) return false;
  }
  return true;
}

}  // namespace

std::string_view blueprint_skip_reason_name(BlueprintSkipReason reason) noexcept {
  switch (reason) {
    case BlueprintSkipReason::bad_value: return "bad_value";
    case BlueprintSkipReason::unsupported_id: return "unsupported_id";
    case BlueprintSkipReason::plugin_missing: return "plugin_missing";
    case BlueprintSkipReason::record_missing: return "record_missing";
    case BlueprintSkipReason::not_placeable: return "not_placeable";
    case BlueprintSkipReason::no_cell: return "no_cell";
  }
  return "bad_value";
}

SettlementBlueprint parse_settlement_blueprint(std::string_view json) {
  const auto document = nlohmann::json::parse(json, nullptr, false);
  if (document.is_discarded() || !document.is_object()) throw BlueprintError("Blueprint is not a JSON object");
  const auto items = document.find("items");
  if (items == document.end() || !items->is_array()) throw BlueprintError("Blueprint has no items list");
  if (items->size() > k_blueprint_item_limit) throw BlueprintError("Blueprint has too many items");

  SettlementBlueprint blueprint;
  const auto header = document.find("header");
  if (header != document.end() && header->is_object()) {
    blueprint.cell_plugin = text_of(*header, "cell_plugin");
    blueprint.cell_id = id_text_of(*header, "cell_id", "cell_id_dec");
    blueprint.settlement_name = text_of(*header, "settlement_name");
    const auto interior = header->find("isInterior");
    blueprint.interior = interior != header->end() && interior->is_number() && interior->get<double>() != 0.0;
  }
  blueprint.items.reserve(items->size());
  for (const auto& source : *items) blueprint.items.push_back(read_item(source));
  return blueprint;
}

SettlementBlueprint read_settlement_blueprint(const std::filesystem::path& path) {
  std::error_code error;
  const auto size = std::filesystem::file_size(path, error);
  if (error) throw BlueprintError("Blueprint file could not be read");
  if (size > k_file_size_limit) throw BlueprintError("Blueprint file is too large");
  std::ifstream in{path, std::ios::binary};
  if (!in) throw BlueprintError("Blueprint file could not be read");
  const std::string text{std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{}};
  return parse_settlement_blueprint(text);
}

std::optional<FormKey> blueprint_header_cell(const fo4::env::Environment& env, const SettlementBlueprint& blueprint) {
  const auto plugin = env.find_plugin(blueprint.cell_plugin);
  const auto local = parse_local_id(blueprint.cell_id);
  if (!plugin || !local) return std::nullopt;
  const FormKey key{env.plugins()[*plugin].key, LocalFormId{*local}};
  const auto* winner = env.winner(key);
  if (winner == nullptr || winner->record == nullptr || winner->record->header.flags.is_deleted() ||
      winner->record->header.signature != Signature::from_string("CELL")) {
    return std::nullopt;
  }
  return key;
}

BlueprintPlan plan_settlement_blueprint(const fo4::env::Environment& env,
                                        const SettlementBlueprint& blueprint,
                                        const FormKey& cell,
                                        const PlaceableBasePredicate& placeable) {
  const auto summary = fo4::env::describe_cell(env, cell);
  if (!summary) throw BlueprintError("Target cell is not loaded");

  BlueprintPlan plan;
  plan.cell = cell;
  plan.interior = summary->interior;
  std::map<std::pair<std::int32_t, std::int32_t>, std::optional<FormKey>> grid_cells;
  constexpr double k_radians_per_degree = std::numbers::pi / 180.0;

  for (std::size_t index = 0; index < blueprint.items.size(); ++index) {
    const auto& item = blueprint.items[index];
    if (item.has_connected_objects) ++plan.connected_objects_skipped;
    if (item.has_extra_data) ++plan.extra_data_skipped;
    const auto skip = [&](BlueprintSkipReason reason) {
      plan.skipped.push_back({index, item.name, item.plugin_name, item.form_id, reason});
    };

    if (!item.numbers_valid || item.plugin_name.empty() || item.form_id.empty() || !finite_all(item.position) ||
        !finite_all(item.rotation_degrees) || !std::isfinite(item.scale) || item.scale <= 0.0 ||
        item.scale > 3.0e38) {
      skip(BlueprintSkipReason::bad_value);
      continue;
    }
    const auto local = parse_local_id(item.form_id);
    if (!local) {
      skip(BlueprintSkipReason::unsupported_id);
      continue;
    }
    const auto plugin = env.find_plugin(item.plugin_name);
    if (!plugin) {
      skip(BlueprintSkipReason::plugin_missing);
      continue;
    }
    const auto& info = env.plugins()[*plugin];
    if (info.kind == PluginKind::light && *local > k_light_local_limit) {
      skip(BlueprintSkipReason::unsupported_id);
      continue;
    }
    const FormKey base{info.key, LocalFormId{*local}};
    const auto* winner = env.winner(base);
    if (winner == nullptr || winner->record == nullptr || winner->record->header.flags.is_deleted()) {
      skip(BlueprintSkipReason::record_missing);
      continue;
    }
    if (!placeable(winner->record->header.signature.to_string())) {
      skip(BlueprintSkipReason::not_placeable);
      continue;
    }

    BlueprintPlacement placement;
    placement.index = index;
    placement.name = item.name;
    placement.base = base;
    placement.cell = cell;
    placement.transform = PositionRotation{
        .x = static_cast<float>(item.position[0]),
        .y = static_cast<float>(item.position[1]),
        .z = static_cast<float>(item.position[2]),
        .rx = static_cast<float>(item.rotation_degrees[0] * k_radians_per_degree),
        .ry = static_cast<float>(item.rotation_degrees[1] * k_radians_per_degree),
        .rz = static_cast<float>(item.rotation_degrees[2] * k_radians_per_degree),
    };
    if (item.scale != 1.0) placement.scale = static_cast<float>(item.scale);

    if (!summary->interior) {
      std::optional<FormKey> target;
      try {
        const auto gx = detail::grid_coordinate(placement.transform.x);
        const auto gy = detail::grid_coordinate(placement.transform.y);
        const auto slot = grid_cells.find({gx, gy});
        if (slot != grid_cells.end()) {
          target = slot->second;
        } else {
          if (summary->worldspace) target = fo4::env::find_cell_at_grid(env, *summary->worldspace, gx, gy);
          grid_cells.emplace(std::pair{gx, gy}, target);
        }
      } catch (const std::exception&) {
        target.reset();
      }
      if (!target) {
        skip(BlueprintSkipReason::no_cell);
        continue;
      }
      placement.cell = *target;
    }
    plan.placements.push_back(std::move(placement));
  }
  return plan;
}

}  // namespace fo4::forms

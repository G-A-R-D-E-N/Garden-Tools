#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/plugin/placed_decode.hpp"

#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fo4::forms {
class BlueprintError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct BlueprintItem {
  std::string name;
  std::string plugin_name;
  std::string form_id;
  std::array<double, 3> position{};
  std::array<double, 3> rotation_degrees{};
  double scale{1.0};
  bool numbers_valid{true};
  bool has_connected_objects{false};
  bool has_extra_data{false};
};

// Invariant: the header's player name is never read, so no member of this struct can carry it.
struct SettlementBlueprint {
  std::string cell_plugin;
  std::string cell_id;
  std::string settlement_name;
  bool interior{false};
  std::vector<BlueprintItem> items;
};

inline constexpr std::size_t k_blueprint_item_limit = 5000;

// Invariant: BlueprintError carries a fixed message that never quotes the file.
SettlementBlueprint parse_settlement_blueprint(std::string_view json);
SettlementBlueprint read_settlement_blueprint(const std::filesystem::path& path);

std::optional<FormKey> blueprint_header_cell(const fo4::env::Environment& env, const SettlementBlueprint& blueprint);

enum class BlueprintSkipReason {
  bad_value,
  unsupported_id,
  plugin_missing,
  record_missing,
  not_placeable,
  no_cell,
};

std::string_view blueprint_skip_reason_name(BlueprintSkipReason reason) noexcept;

struct BlueprintPlacement {
  std::size_t index{0};
  std::string name;
  FormKey base;
  FormKey cell;
  PositionRotation transform{};
  std::optional<float> scale;
};

struct BlueprintSkipped {
  std::size_t index{0};
  std::string name;
  std::string plugin_name;
  std::string form_id;
  BlueprintSkipReason reason{BlueprintSkipReason::bad_value};
};

struct BlueprintPlan {
  FormKey cell;
  bool interior{false};
  std::vector<BlueprintPlacement> placements;
  std::vector<BlueprintSkipped> skipped;
  std::size_t connected_objects_skipped{0};
  std::size_t extra_data_skipped{0};
};

using PlaceableBasePredicate = std::function<bool(std::string_view signature)>;

// Requires: cell is a loaded CELL. Interior items go to that cell; exterior items go to the cell at their grid position in its worldspace.
BlueprintPlan plan_settlement_blueprint(const fo4::env::Environment& env,
                                        const SettlementBlueprint& blueprint,
                                        const FormKey& cell,
                                        const PlaceableBasePredicate& placeable);

using fo4::StaticCollectionError;
using fo4::StaticPlacementView;
using fo4::StaticCollectionPartView;
using fo4::placed_decode::decode_static_collection_parts;

using StaticPartTargetResolver = std::function<const Record*(const FormKey&)>;

bool add_static_collection_part(Plugin& plugin,
                                const FormKey& scol,
                                const FormKey& static_record,
                                std::span<const StaticPlacementView> placements,
                                const StaticPartTargetResolver& resolve_target = {});

bool remove_static_collection_part(Plugin& plugin, const FormKey& scol, std::size_t part_index);

bool set_static_collection_part_placements(Plugin& plugin,
                                           const FormKey& scol,
                                           std::size_t part_index,
                                           std::span<const StaticPlacementView> placements);
}  // namespace fo4::forms

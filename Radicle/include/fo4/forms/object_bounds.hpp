#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <optional>
#include <string>

namespace fo4::forms {

// Invariant: nullopt when the record has no OBND or its OBND is not 12 bytes.
std::optional<ObjectBounds> read_object_bounds(const Record& record);

// Invariant: true when the record type's schema allows an OBND.
bool takes_object_bounds(Signature record);

// Invariant: ARMO bounds come from its world model, MOD2 and then MOD4; every other record uses MODL. Empty paths count as absent.
std::optional<std::string> object_bounds_model(const Record& record);

// Constraint: low is floored and high is ceiled so the box encloses the extent; nullopt for a non-finite or inverted extent.
std::optional<ObjectBounds> object_bounds_from_extent(const std::array<double, 3>& low, const std::array<double, 3>& high);

bool same_object_bounds(const ObjectBounds& left, const ObjectBounds& right);

enum class ObjectBoundsWrite { written, unchanged, record_missing, unsupported_record };

// Constraint: the OBND is written right after EDID and VMAD, replacing any existing one, when the schema allows it.
ObjectBoundsWrite set_object_bounds(Plugin& plugin, const FormKey& record_key, const ObjectBounds& bounds);

}  // namespace fo4::forms

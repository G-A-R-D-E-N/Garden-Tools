#pragma once

#include "fo4/vehicle/vehicle_model.hpp"

#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

namespace fo4::vehicle::detail {

inline double rounded(float value) { return std::round(static_cast<double>(value) * 1000.0) / 1000.0; }

inline Json point_json(const Point& point) { return Json::array({rounded(point[0]), rounded(point[1]), rounded(point[2])}); }

inline float number_of(const Json& value, std::string_view what) {
  if (!value.is_number()) throw std::invalid_argument(std::string(what) + " must be a number");
  const auto number = value.get<float>();
  if (!std::isfinite(number)) throw std::invalid_argument(std::string(what) + " must be a finite number");
  return number;
}

inline Point point_of(const Json& value, std::string_view what) {
  if (!value.is_array() || value.size() != 3) throw std::invalid_argument(std::string(what) + " must be [x, y, z]");
  return {number_of(value[0], what), number_of(value[1], what), number_of(value[2], what)};
}

inline Json parse_object(std::string_view text, std::string_view what) {
  Json value = Json::parse(text, nullptr, false);
  if (value.is_discarded() || !value.is_object()) {
    throw std::invalid_argument(std::string(what) + " is not a JSON object");
  }
  return value;
}

inline Json& object_at(Json& parent, const char* key) {
  auto found = parent.find(key);
  if (found == parent.end()) {
    parent[key] = Json::object();
    return parent[key];
  }
  if (!found->is_object()) throw std::invalid_argument(std::string(key) + " must be an object");
  return *found;
}

inline Json& array_at(Json& parent, const char* key) {
  auto found = parent.find(key);
  if (found == parent.end()) {
    parent[key] = Json::array();
    return parent[key];
  }
  if (!found->is_array()) throw std::invalid_argument(std::string(key) + " must be an array");
  return *found;
}

inline void set_absent(Json& object, const char* key, Json value) {
  if (!object.contains(key)) object[key] = std::move(value);
}

inline Json* row_with(Json& rows, const char* key, const std::string& name) {
  for (auto& row : rows) {
    if (!row.is_object()) continue;
    const auto found = row.find(key);
    if (found != row.end() && found->is_string() && found->get<std::string>() == name) return &row;
  }
  return nullptr;
}

inline Json& merged_row(Json& rows, const std::string& node) {
  if (Json* row = row_with(rows, "node", node)) return *row;
  rows.push_back(Json{{"node", node}});
  return rows.back();
}

}

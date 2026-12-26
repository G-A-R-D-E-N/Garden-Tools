#pragma once

#include "fo4/vehicle/vehicle_model.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::vehicle {

struct CatalogVehicle {
  std::string key;
  Json entry;
};

struct CatalogMatch {
  std::filesystem::path path;
  std::string key;
  std::string editor_id;
};

std::string vehicle_key(std::string_view plugin, std::uint32_t form_id);

Json build_entry(const Project& project, std::vector<std::string>& warnings);

std::string write_catalog(std::string_view existing, const std::string& key, const Json& entry);
std::vector<CatalogVehicle> read_catalog(std::string_view text);

std::optional<std::string> write_mounts(std::string_view existing, const std::string& key,
                                        const std::vector<ModPoint>& points);
std::vector<ModPoint> read_mounts(std::string_view text, const std::string& key);

Project open_vehicle(std::string_view catalog_text, const std::string& key, std::string_view mounts_text);

std::vector<CatalogMatch> find_vehicle_catalogs(const std::filesystem::path& nif_path);

}

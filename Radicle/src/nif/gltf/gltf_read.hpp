#pragma once

#include "fo4/nif/nif_import.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif::gltf_detail {

struct Document {
  nlohmann::json json;
  std::vector<std::vector<std::byte>> buffers;
};

Document open_document(std::span<const std::byte> bytes, const GltfUriLoader& load_uri);
std::vector<double> read_accessor(const Document& doc, std::size_t accessor, std::string_view type);
std::string accessor_type(const Document& doc, std::size_t accessor);
const nlohmann::json& element(const nlohmann::json& json, std::string_view array, std::size_t index);
std::string decode_uri(std::string_view uri);

}

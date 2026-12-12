#include "gltf_internal.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif::gltf {

std::size_t BinaryChunk::add_view(const std::vector<std::byte>& data) {
  while (bytes_.size() % 4 != 0)
    bytes_.push_back(std::byte{0});
  views_.push_back({{"buffer", 0}, {"byteOffset", bytes_.size()}, {"byteLength", data.size()}});
  bytes_.insert(bytes_.end(), data.begin(), data.end());
  return views_.size() - 1;
}

std::size_t BinaryChunk::add_accessor(const std::vector<std::byte>& data, std::uint32_t component, std::size_t count,
                                      std::string_view type, const nlohmann::json& bounds) {
  const auto view = add_view(data);
  accessors_.push_back(
      {{"bufferView", view}, {"componentType", component}, {"count", count}, {"type", std::string(type)}});
  accessors_.back().update(bounds);
  return accessors_.size() - 1;
}

void BinaryChunk::finish(nlohmann::json& document) {
  if (bytes_.empty())
    return;
  while (bytes_.size() % 4 != 0)
    bytes_.push_back(std::byte{0});
  nlohmann::json buffers = nlohmann::json::array();
  buffers.push_back({{"byteLength", bytes_.size()}});
  document["buffers"] = buffers;
  document["bufferViews"] = views_;
  document["accessors"] = accessors_;
}

}  // namespace fo4::nif::gltf

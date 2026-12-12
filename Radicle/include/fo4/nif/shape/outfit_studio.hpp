#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct OsdOffset {
  std::uint16_t vertex{0};
  std::array<float, 3> delta{0.0f, 0.0f, 0.0f};
};

struct OsdDataSet {
  std::string name;
  std::vector<OsdOffset> offsets;
};

struct OsdFile {
  std::uint32_t version{0};
  std::vector<OsdDataSet> sets;

  const OsdDataSet* find(std::string_view name) const;
};

OsdFile parse_osd(std::span<const std::byte> bytes);

struct OspData {
  std::string name;
  std::string target;
  bool local{false};
  std::string file;
  std::string name_in_file;
  bool legacy_bsd{false};
};

struct OspSlider {
  std::string name;
  bool invert{false};
  bool hidden{false};
  bool zap{false};
  bool uv{false};
  float small_value{0.0f};
  float big_value{0.0f};
  std::vector<OspData> data;
};

struct OspShape {
  std::string name;
  std::string target;
  std::string data_folder;
};

struct OspSet {
  std::string name;
  std::string data_folder;
  std::string source_file;
  std::string output_path;
  std::string output_file;
  std::vector<OspShape> shapes;
  std::vector<OspSlider> sliders;

  const OspSlider* find_slider(std::string_view name) const;
  const OspShape* find_shape(std::string_view name) const;
};

struct OspFile {
  std::uint32_t version{0};
  std::vector<OspSet> sets;

  const OspSet* find_set(std::string_view name) const;
};

OspFile parse_osp(std::string_view text);

const OsdDataSet* find_osd_diff(const OsdFile& osd, std::string_view osd_file_name, const OspSet& set,
                                std::string_view slider_name, std::string_view shape_name);

std::optional<std::string> apply_osd_diff(std::span<float> positions, const OsdDataSet& diff, float weight);

std::vector<std::byte> apply_osd_to_shape(const NifFile& nif, std::uint32_t block, const OsdDataSet& diff, float weight,
                                          std::size_t* moved = nullptr);

}

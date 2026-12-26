#pragma once

#include "fo4/c_api_lod.h"

#include "../core/c_api_internal.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/lod/generate_support.hpp"
#include "fo4/lod/lod.hpp"
#include "fo4/lod/object_tile.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

struct radicle_lod {
  std::unique_ptr<fo4::env::Environment> environment;
  std::unique_ptr<fo4::archive::AssetResolver> assets;
  std::filesystem::path data_dir;
  // Invariant: the plugin files are digested once per session, so every tile shares one input list.
  std::vector<fo4::lod::LodInput> plugin_inputs;
  // Invariant: a replaced archive must reopen the tiles its assets fed, so each one is an input by name and stamp.
  std::vector<fo4::lod::LodInput> archive_inputs;
  // Invariant: set only through radicle_lod_set_options; every object bake, preview, plan and verify reads these.
  fo4::lod::ObjectLodOptions options;
};

namespace radicle_lod_detail {

inline constexpr radicle_c_detail::CopyMessages k_payload_messages{"out bytes and size are required",
                                                                   "payload allocation failed"};

using LodInputList = std::vector<fo4::lod::LodInput>;
using LodInputsByTile = std::map<std::string, LodInputList>;

void release_payload(uint8_t* bytes);
std::vector<std::uint8_t> to_payload(std::string_view text);
LodInputList tile_inputs(const radicle_lod& lod, const fo4::lod::LodWorld& world);
LodInputList object_inputs_of(const LodInputList& shared, const fo4::lod::ObjectLodOptions& options);
LodInputsByTile loose_inputs_by_tile(const radicle_lod& lod, const fo4::lod::LodWorld& world,
                                     std::int32_t level_min, std::int32_t level_max,
                                     fo4::lod::ObjectLooseMeshCache& meshes);
LodInputList tile_input_list(const LodInputList& shared, const LodInputsByTile& extras, const std::string& key);
std::vector<fo4::lod::LodTile> archive_tiles(const radicle_lod& lod, const std::string& world,
                                             std::map<std::string, std::uintmax_t>& sizes);

struct GenerateOutputs {
  uint8_t** report{nullptr};
  size_t* report_size{nullptr};
  uint8_t** ledger{nullptr};
  size_t* ledger_size{nullptr};
};

struct GenerateReportRequest {
  const radicle_lod* lod{nullptr};
  const char* world{nullptr};
  const char* ledger_text{nullptr};
  int32_t apply{0};
  const radicle_lod_scope* scope{nullptr};
  GenerateOutputs out{};
};

radicle_status generate_report(const GenerateReportRequest& request);

}  // namespace radicle_lod_detail

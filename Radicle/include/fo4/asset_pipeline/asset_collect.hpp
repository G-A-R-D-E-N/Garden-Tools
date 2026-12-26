#pragma once

#include "fo4/archive/asset_scan.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// --- asset_collect.hpp ---
namespace fo4::archive {

enum class AssetFate : std::uint8_t {
  loose,
  archive,
  missing,
  unusable,
  unpackable,
};

struct CollectedAsset {
  std::string path;
  std::string data_path;
  AssetFate fate{AssetFate::missing};
  bool in_scope{false};
  bool discovered{false};
  AssetLocation location;
  std::string detail;

  // Invariant: only a loose file inside the scope root is ever packed.
  bool packable() const noexcept { return fate == AssetFate::loose && in_scope; }
};

struct AssetCollectOptions {
  // Invariant: an empty scope_root puts every loose hit in scope.
  std::filesystem::path scope_root;
  bool follow_dependencies{true};
  // Invariant: every file the resolver lists under each of these Data-relative folders is added once as a discovered row, such as a plugin's voice folder.
  std::vector<std::string> folders;
};

struct AssetCollection {
  std::vector<CollectedAsset> assets;
  std::vector<std::string> warnings;
};

// Requires every path to be one a record names (see collect_asset_references); a path the resolver refuses becomes an unusable row.
// Invariant: a loose hit beats an archive hit, an archive hit is never packed, and one unreadable NIF or material adds a warning and stops only its own expansion.
// Invariant: only loose in-scope .nif, .bgsm and .bgem files are expanded; the textures and materials they name are added once as discovered rows.
AssetCollection collect_assets(std::span<const std::string> paths,
                               const AssetResolver& resolver,
                               const AssetCollectOptions& options = {});

std::string_view asset_fate_name(AssetFate fate) noexcept;

}  // namespace fo4::archive

// --- asset_optimize.hpp ---
namespace fo4::archive {

enum class OptimizeAction : std::uint8_t {
  unchanged,
  fixed,
  generated_mips,
  converted,
  needs_mips,
  failed,
};

struct OptimizeItem {
  std::string path;
  std::string kind;
  OptimizeAction action{OptimizeAction::unchanged};
  std::string detail;
  std::vector<std::string> checks;
  bool written{false};
};

struct OptimizeOptions {
  bool nif{true};
  bool dds{true};
  // Invariant: when true, an uncompressed 8-bit RGBA or BGRA texture is converted with suggested_compressed_format and gets a full mip chain; every other texture keeps its format.
  bool compress_textures{false};
  // Invariant: nothing is written while this is false; every file is still processed, so the rows match an apply.
  bool apply{false};
};

struct OptimizeReport {
  std::vector<OptimizeItem> items;
  std::size_t nif_files{0};
  std::size_t dds_files{0};
  std::size_t changed{0};
  std::size_t written{0};
  std::size_t failed{0};
  // Invariant: one entry per folder that could not be listed or was only partly listed, so a short report is never silent.
  std::vector<std::string> warnings;
};

// Requires input to be a directory and output to be neither input nor inside it; throws std::invalid_argument otherwise.
// Invariant: files are ordered by relative path, a changed file goes to the same relative path under output, an unchanged one is not copied, and an existing output file is never replaced.
OptimizeReport optimize_folder(const std::filesystem::path& input,
                               const std::filesystem::path& output,
                               const OptimizeOptions& options = {});

std::string_view optimize_action_name(OptimizeAction action) noexcept;

}  // namespace fo4::archive

// --- script_assets.hpp ---
namespace fo4::archive {

struct ScriptReferenceScan {
  std::vector<AssetReference> references;
  std::vector<std::string> warnings;
};

// Invariant: every script a VMAD subrecord names (attached scripts, quest alias scripts and the fragment scripts of QUST, INFO, SCEN, PACK, PERK and TERM) yields one reference per record to the normalised "scripts/<name>.pex", with ':' namespace separators turned into folders.
// Invariant: overrides of master records are scanned too, because a patch often attaches its own script to a vanilla record; a script the game archives already serve is then classified as archive and never packed.
// Invariant: a VMAD that cannot be fully read adds one warning naming its record and keeps the scripts read before the failure.
ScriptReferenceScan collect_script_references(const Plugin& plugin);

// The scripts one record's VMAD names, as stored; `failure` is set when the VMAD was only partly read.
std::vector<std::string> record_script_names(const Record& record, std::string& failure);

// Invariant: the Data-relative folder the game reads a plugin's voice files from, "sound/voice/<plugin file name>".
std::string plugin_voice_folder(std::string_view plugin_filename);

}  // namespace fo4::archive

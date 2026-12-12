#pragma once

#include "fo4/archive/asset_scan.hpp"
#include "fo4/plugin_core/container.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

struct ScriptReferenceScan {
  std::vector<AssetReference> references;
  std::vector<std::string> warnings;
};

// Invariant: every script a VMAD subrecord names (attached scripts, quest alias scripts and the fragment scripts of QUST, INFO, SCEN, PACK, PERK and TERM) yields one reference per record to the normalised "scripts/<name>.pex", with ':' namespace separators turned into folders.
// Invariant: overrides of master records are scanned too, because a patch often attaches its own script to a vanilla record; a script the game archives already serve is then classified as archive and never packed.
// Invariant: a VMAD that cannot be fully read adds one warning naming its record and keeps the scripts read before the failure.
ScriptReferenceScan collect_script_references(const Plugin& plugin);

// Invariant: the Data-relative folder the game reads a plugin's voice files from, "sound/voice/<plugin file name>".
std::string plugin_voice_folder(std::string_view plugin_filename);

}  // namespace fo4::archive

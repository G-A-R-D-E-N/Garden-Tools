#pragma once

#include "fo4/mods/mod_manager.hpp"

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace fo4::mods {

// Indices are the document order of ModuleConfig.xml, not the order shown.
struct FomodChoice {
  std::size_t step = 0;
  std::size_t group = 0;
  std::vector<std::size_t> options;
};

struct FomodOption {
  std::size_t index = 0;
  std::string name;
  std::string description;
  std::string image;
  std::string type;
  bool selected = false;
  bool locked = false;
};

struct FomodGroup {
  std::size_t index = 0;
  std::string name;
  std::string type;
  std::vector<FomodOption> options;
};

struct FomodStep {
  std::size_t index = 0;
  std::string name;
  std::vector<FomodGroup> groups;
};

struct FomodFile {
  std::filesystem::path source;
  std::filesystem::path destination;
};

struct FomodPlan {
  std::filesystem::path root;
  std::string module_name;
  std::string module_image;
  // Why the installer refuses to run at all; empty when it can.
  std::string blocked;
  // Visible steps only, in the order the installer asks for them.
  std::vector<FomodStep> steps;
  std::vector<FomodFile> files;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
};

// A group without a choice takes its required and recommended options.
FomodPlan plan_fomod(const std::filesystem::path& instance_dir, const std::string& profile,
                     const std::filesystem::path& source, const std::vector<FomodChoice>& choices);

InstallResult install_fomod(const std::filesystem::path& instance_dir, const std::string& profile,
                            const InstallRequest& request, const std::vector<FomodChoice>& choices);

}  // namespace fo4::mods

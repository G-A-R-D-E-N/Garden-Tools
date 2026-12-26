#pragma once

#include "fo4/plugin/mod_project.hpp"
#include "text_export_format.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::mod::detail {

using Json = nlohmann::json;

inline constexpr std::string_view k_project_format = "fo4mod/1";
inline constexpr std::string_view k_package_format = "fo4package/1";
inline constexpr std::string_view k_deploy_format = "fo4deploy/1";

struct Project {
  std::filesystem::path root;
  std::string name;
  std::string plugin;
  bool loose{false};
};

Project load_project(const std::filesystem::path& root);
void require_plugin_name(const std::string& name);
ModProjectReport report_for(const Project& project, const ModProjectRequest& request);

inline std::filesystem::path package_dir(const Project& project) { return project.root / "build" / "package"; }
inline std::filesystem::path package_manifest(const Project& project) {
  return project.root / "build" / "package.json";
}
inline std::filesystem::path deploy_manifest(const Project& project) { return project.root / "deploy.json"; }

std::filesystem::path safe_relative(const std::string& relative);
void require_plain_path(const std::filesystem::path& base, const std::filesystem::path& relative);
Json read_manifest(const std::filesystem::path& path, std::string_view format);
void write_manifest(const std::filesystem::path& path, const Json& document);
std::vector<std::string> list_files(const std::filesystem::path& dir);
void remove_empty_directories(const std::filesystem::path& dir);
std::string file_sha256(const std::filesystem::path& path);
std::string lower_extension(const std::string& relative);
std::vector<std::string> read_package(const Project& project);

}  // namespace fo4::mod::detail

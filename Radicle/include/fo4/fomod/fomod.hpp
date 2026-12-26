#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// --- xml.hpp ---
namespace fo4::fomod {

struct FomodError {
  std::string code;
  std::string message;
};

template <class T>
using Result = std::expected<T, FomodError>;

namespace xml {

inline constexpr std::size_t k_max_xml_bytes = 8u * 1024u * 1024u;
inline constexpr int k_max_xml_depth = 128;

struct Element {
  std::string name;
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<Element> children;
  std::string text;

  const std::string* attribute(std::string_view key) const;
  std::string attribute_or(std::string_view key, std::string fallback = {}) const;
  const Element* child(std::string_view child_name) const;
  std::vector<const Element*> children_named(std::string_view child_name) const;
};

struct Document {
  Element root;
};

Result<Document> parse(std::string_view utf8);
std::string serialize(const Element& element, int indent_level = 0);
void append_utf8(std::string& out, std::uint32_t cp);

}  // namespace xml

}  // namespace fo4::fomod

// --- model.hpp ---
namespace fo4::fomod {

struct Extras {
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<xml::Element> elements;

  bool empty() const { return attributes.empty() && elements.empty(); }
};

// Invariant: kind must be file, flag, game, fomm or group; only a group uses children and op.
struct Dependency {
  std::string kind{"group"};
  std::string name;
  std::string value;
  std::string op{"And"};
  std::vector<Dependency> children;
  Extras extras;
};

struct FileItem {
  bool folder{false};
  std::string source;
  std::string destination;
  bool has_destination{false};
  bool always_install{false};
  bool install_if_usable{false};
  int priority{0};
  Extras extras;
};

struct Flag {
  std::string name;
  std::string value;
};

struct TypePattern {
  Dependency when;
  std::string type{"Optional"};
};

struct TypeDescriptor {
  bool dynamic{false};
  std::string type{"Optional"};
  std::string default_type{"Optional"};
  std::vector<TypePattern> patterns;
  Extras extras;
};

struct Plugin {
  std::string name;
  std::string description;
  std::string image;
  std::vector<FileItem> files;
  std::vector<Flag> flags;
  TypeDescriptor type_descriptor;
  Extras extras;
};

struct Group {
  std::string name;
  std::string type{"SelectAny"};
  std::string order{"Explicit"};
  std::vector<Plugin> plugins;
  Extras extras;
};

struct Step {
  std::string name;
  std::optional<Dependency> visible;
  std::string order{"Explicit"};
  std::vector<Group> groups;
  Extras extras;
};

struct ConditionalInstall {
  Dependency when;
  std::vector<FileItem> files;
  Extras extras;
};

struct ModuleImage {
  std::string path;
  std::string show_image;
  std::string show_fade;
  std::string height;
  Extras extras;
};

struct ModuleConfig {
  std::string module_name;
  std::string name_position;
  std::string name_colour;
  std::optional<ModuleImage> module_image;
  std::optional<Dependency> module_dependencies;
  std::vector<FileItem> required_files;
  std::string step_order{"Explicit"};
  std::vector<Step> steps;
  std::vector<ConditionalInstall> conditional_installs;
  Extras extras;
};

struct Info {
  std::string name;
  std::string author;
  std::string version;
  std::string website;
  std::string description;
  std::vector<std::string> groups;
  Extras extras;
};

enum class Encoding { utf8, utf16 };

struct FomodDocument {
  std::optional<Info> info;
  std::optional<ModuleConfig> config;
  Encoding info_encoding{Encoding::utf8};
  Encoding module_encoding{Encoding::utf8};
};

struct Finding {
  std::string severity;
  std::string code;
  std::string path;
  std::string message;
};

}  // namespace fo4::fomod

// --- fomod.hpp ---
namespace fo4::fomod {

inline std::string lower_ascii(std::string text) {
  for (char& c : text) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  return text;
}

inline std::filesystem::path utf8_path(const std::string& text) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

inline std::string utf8_text(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

Result<ModuleConfig> parse_module_config(std::string_view utf8);
Result<Info> parse_info(std::string_view utf8);

std::string write_module_config(const ModuleConfig& config, Encoding encoding = Encoding::utf8);
std::string write_info(const Info& info, Encoding encoding = Encoding::utf8);

struct DecodedText {
  std::string utf8;
  Encoding encoding{Encoding::utf8};
  std::string note;
};

Result<DecodedText> decode_bytes(std::string_view bytes);
std::string encode_bytes(std::string_view utf8, Encoding encoding);

std::optional<std::filesystem::path> resolve_in_folder(const std::filesystem::path& root,
                                                       std::string_view relative);
std::optional<std::string> unsafe_relative_path(std::string_view relative);

struct FomodFiles {
  std::filesystem::path folder;
  std::filesystem::path info_file;
  std::filesystem::path module_file;
};

FomodFiles locate_fomod_files(const std::filesystem::path& mod_folder);

struct ReadOutcome {
  FomodDocument document;
  std::vector<std::string> errors;
  std::vector<std::string> notes;
  FomodFiles files;
};

Result<ReadOutcome> read_fomod_folder(const std::filesystem::path& mod_folder);

struct WriteOutcome {
  std::vector<std::filesystem::path> written;
  std::vector<std::filesystem::path> backups;
  std::string info_xml;
  std::string module_xml;
};

Result<WriteOutcome> write_fomod_folder(const std::filesystem::path& mod_folder,
                                        const FomodDocument& document,
                                        bool dry_run);

std::vector<Finding> validate_fomod(const FomodDocument& document, const std::filesystem::path& mod_folder);

struct DirectoryEntry {
  std::string name;
  bool is_directory{false};
  std::uintmax_t size{0};
};

struct DirectoryListing {
  std::string relative;
  std::vector<DirectoryEntry> entries;
  bool truncated{false};
};

Result<DirectoryListing> list_directory(const std::filesystem::path& mod_folder,
                                        std::string_view relative,
                                        std::size_t max_entries = 2000u);

struct ImagePayload {
  std::string mime;
  std::string bytes;
};

Result<ImagePayload> read_image(const std::filesystem::path& mod_folder,
                                std::string_view relative,
                                std::uintmax_t max_bytes = 4u * 1024u * 1024u);

nlohmann::json to_json(const Dependency& value);
nlohmann::json to_json(const ModuleConfig& value);
nlohmann::json to_json(const Info& value);
nlohmann::json to_json(const Finding& value);
nlohmann::json to_json(const FomodDocument& value);

Result<FomodDocument> document_from_json(const nlohmann::json& json);

}  // namespace fo4::fomod

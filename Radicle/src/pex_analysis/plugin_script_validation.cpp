#include "fo4/pex_analysis/plugin_script_validation.hpp"
#include "fo4/io/path_text.hpp"

#include "fo4/pex/pex.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/vmad.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <vector>

namespace fo4::pex_analysis {
namespace {

using fo4::checks::ValidationReport;
using fo4::checks::ValidationSeverity;

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

bool same_name(std::string_view left, std::string_view right) {
  return ascii_lower(left) == ascii_lower(right);
}

std::string editor_id_of(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::Signature::from_string("EDID")) continue;
    std::string out;
    out.reserve(subrecord.data.size());
    for (const auto byte : subrecord.data) {
      const auto ch = static_cast<char>(std::to_integer<std::uint8_t>(byte));
      if (ch == '\0') break;
      out.push_back(ch);
    }
    return out;
  }
  return {};
}

const fo4::Subrecord* find_subrecord(const fo4::Record& record, fo4::Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}

enum class TypeShape {
  unknown,
  primitive,
  object,
  primitive_array,
  object_array,
};

TypeShape shape_of(std::uint8_t type) {
  switch (type) {
    case 2:
    case 3:
    case 4:
    case 5:
      return TypeShape::primitive;
    case 1:
      return TypeShape::object;
    case 12:
    case 13:
    case 14:
    case 15:
      return TypeShape::primitive_array;
    case 11:
      return TypeShape::object_array;
    default:
      return TypeShape::unknown;
  }
}

std::string_view primitive_name(std::uint8_t type) {
  switch (type) {
    case 2: return "String";
    case 3: return "Int";
    case 4: return "Float";
    case 5: return "Bool";
    case 12: return "String[]";
    case 13: return "Int[]";
    case 14: return "Float[]";
    case 15: return "Bool[]";
    default: return {};
  }
}

bool is_primitive_type(std::string_view type) {
  return same_name(type, "None") || same_name(type, "Int") || same_name(type, "Float") ||
         same_name(type, "String") || same_name(type, "Bool");
}

std::string type_mismatch(std::uint8_t vmad_type, std::string_view declared) {
  switch (shape_of(vmad_type)) {
    case TypeShape::unknown:
      return {};
    case TypeShape::primitive:
    case TypeShape::primitive_array:
      if (same_name(declared, primitive_name(vmad_type))) return {};
      return std::string(primitive_name(vmad_type));
    case TypeShape::object: {
      if (!declared.ends_with("[]") && !is_primitive_type(declared)) return {};
      return std::string("an object class name");
    }
    case TypeShape::object_array: {
      if (!declared.ends_with("[]")) return std::string("an object class array");
      std::string base(declared.substr(0, declared.size() - 2));
      if (!is_primitive_type(base)) return {};
      return std::string("an object class array");
    }
  }
  return {};
}

bool is_safe_vmad_script_name(std::string_view name) {
  if (name.empty()) return false;
  for (const char ch : name) {
    const auto code = static_cast<unsigned char>(ch);
    if (code < 0x20 || code == 0x7F) return false;
    if (std::string_view{"/\\<>\"|?*"}.find(ch) != std::string_view::npos) return false;
  }
  std::size_t start = 0;
  while (start <= name.size()) {
    const auto end = std::min(name.find(':', start), name.size());
    const auto part = name.substr(start, end - start);
    if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') {
      return false;
    }
    if (end == name.size()) break;
    start = end + 1;
  }
  return true;
}

bool is_within_root(const std::filesystem::path& canonical_candidate,
                    const std::filesystem::path& canonical_root) {
  const auto rel = canonical_candidate.lexically_relative(canonical_root);
  if (rel.empty() || rel.is_absolute()) return false;
  const auto first = *rel.begin();
  return first != std::filesystem::path(".") && first != std::filesystem::path("..");
}

std::filesystem::path resolve_script_file(const std::vector<std::filesystem::path>& roots,
                                          const std::string& name) {
  if (!is_safe_vmad_script_name(name)) return {};
  for (const auto& root : roots) {
    std::error_code root_ec;
    const auto canonical_root = std::filesystem::canonical(root, root_ec);
    if (root_ec || !std::filesystem::is_directory(canonical_root, root_ec) || root_ec) continue;
    std::vector<std::filesystem::path> candidates;
    if (name.find(':') == std::string::npos) {
      candidates.push_back(canonical_root / (name + ".pex"));
    } else {
      std::filesystem::path nested = canonical_root;
      std::size_t start = 0;
      for (auto colon = name.find(':'); colon != std::string::npos;
           start = colon + 1, colon = name.find(':', start)) {
        nested /= name.substr(start, colon - start);
      }
      candidates.push_back(nested / (name.substr(start) + ".pex"));
      std::string underscore = name;
      for (auto& ch : underscore) {
        if (ch == ':') ch = '_';
      }
      candidates.push_back(canonical_root / (underscore + ".pex"));
    }
    for (const auto& candidate : candidates) {
      std::error_code ec;
      const auto canonical_candidate = std::filesystem::canonical(candidate, ec);
      if (ec || !is_within_root(canonical_candidate, canonical_root)) continue;
      if (std::filesystem::is_regular_file(canonical_candidate, ec) && !ec) {
        return canonical_candidate;
      }
    }
  }
  return {};
}

std::optional<fo4::pex::PexFile> read_pex(const std::filesystem::path& path,
                                          std::string& failure) {
  std::ifstream file{path, std::ios::binary};
  if (!file) {
    failure = "Could not open " + fo4::io::utf8(path);
    return std::nullopt;
  }
  const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>{file},
                                        std::istreambuf_iterator<char>{}};
  try {
    return fo4::pex::PexFile::fromBytes(bytes);
  } catch (const std::exception& error) {
    failure = std::string("Could not decode ") + fo4::io::utf8(path.filename()) + ": " + error.what();
    return std::nullopt;
  }
}

std::string base_script_name(const std::string& name) {
  const auto colon = name.rfind(':');
  return colon == std::string::npos ? name : name.substr(colon + 1);
}

bool is_native_papyrus_type(std::string_view name) {
  static constexpr std::array<std::string_view, 36> k_native_types = {
      "Form",           "ObjectReference",     "Actor",           "ActorBase",
      "ActorValue",     "Ammo",                "Armor",           "ArmorAddon",
      "Cell",           "Component",           "ConstructibleObject", "DefaultObject",
      "Enchantment",    "EncounterZone",       "EquipSlot",       "FormList",
      "GlobalVariable", "HeadPart",            "Keyword",         "LeveledItem",
      "Location",       "MatSwap",             "MiscObject",      "ObjectMod",
      "Outfit",         "Perk",                "Projectile",      "Race",
      "Spell",          "WaterType",           "Weapon",          "ScriptObject",
      "Quest",          "Alias",               "ReferenceAlias",  "ActiveMagicEffect",
  };
  return std::any_of(k_native_types.begin(), k_native_types.end(),
                     [&](std::string_view native) { return same_name(native, name); });
}

struct ScriptProperty {
  std::string name;
  std::string type;
};

struct ScriptObject {
  std::string name;
  std::string parent;
  std::vector<ScriptProperty> properties;
};

struct LoadedScript {
  std::filesystem::path path;
  bool readable{false};
  std::string failure;
  std::vector<ScriptObject> objects;

  const ScriptObject* object(std::string_view name) const {
    for (const auto& candidate : objects) {
      if (same_name(candidate.name, name) ||
          same_name(candidate.name, base_script_name(std::string(name)))) {
        return &candidate;
      }
    }
    return nullptr;
  }
};

class ScriptCache {
 public:
  explicit ScriptCache(const std::vector<std::filesystem::path>& roots) : roots_(roots) {}

  const LoadedScript& load(const std::string& name) {
    const auto key = ascii_lower(name);
    if (const auto found = scripts_.find(key); found != scripts_.end()) return found->second;
    LoadedScript script;
    script.path = resolve_script_file(roots_, name);
    if (!script.path.empty()) {
      if (const auto pex = read_pex(script.path, script.failure)) {
        script.readable = true;
        script.objects.reserve(pex->objects.size());
        for (const auto& object : pex->objects) {
          ScriptObject slim{object.name, object.parentClassName, {}};
          slim.properties.reserve(object.properties.size());
          for (const auto& property : object.properties) {
            slim.properties.push_back({property.name, property.type});
          }
          script.objects.push_back(std::move(slim));
        }
      }
    }
    return scripts_.emplace(key, std::move(script)).first->second;
  }

 private:
  const std::vector<std::filesystem::path>& roots_;
  std::unordered_map<std::string, LoadedScript> scripts_;
};

const ScriptProperty* find_property(const ScriptObject& object, std::string_view name) {
  for (const auto& property : object.properties) {
    if (same_name(property.name, name)) return &property;
  }
  return nullptr;
}

struct PropertyLookup {
  const ScriptProperty* property{nullptr};
  std::string unresolved_parent;
};

PropertyLookup find_inherited(const ScriptObject& object,
                              std::string_view name,
                              ScriptCache& cache) {
  const ScriptObject* current = &object;
  for (int depth = 0; depth < 32; ++depth) {
    if (const auto* property = find_property(*current, name)) return {property, {}};
    const auto& parent = current->parent;
    if (parent.empty() || same_name(parent, "Object")) return {};
    const auto& script = cache.load(parent);
    if (!script.readable) {
      if (script.path.empty() && is_native_papyrus_type(parent)) return {};
      return {nullptr, parent};
    }
    const auto* next = script.object(parent);
    if (next == nullptr) return {nullptr, parent};
    current = next;
  }
  return {};
}

void check_script(const std::string& script_name,
                  const fo4::VmadScript& script,
                  ScriptCache& cache,
                  const fo4::Record& record,
                  ValidationSeverity minimum,
                  ValidationReport& report) {
  const auto form_key = record.form_key.to_string();
  const auto record_type = record.header.signature.to_string();
  const auto editor_id = editor_id_of(record);

  if (!is_safe_vmad_script_name(script_name)) {
    report.add("SCRIPT_UNREADABLE", ValidationSeverity::error, form_key, editor_id, record_type,
               "VMAD", "VMAD script name is not a valid Papyrus script path: " + script_name,
               minimum);
    return;
  }

  const auto& loaded = cache.load(script_name);
  const auto& path = loaded.path;
  if (path.empty()) {
    report.add("SCRIPT_MISSING", ValidationSeverity::warning, form_key, editor_id, record_type,
               "VMAD",
               "VMAD attaches script " + script_name + " but no compiled " + script_name +
                   ".pex is in the scripts folders searched; it may be packed in an archive, so the properties were not compared",
               minimum);
    return;
  }
  if (!loaded.readable) {
    report.add("SCRIPT_UNREADABLE", ValidationSeverity::error, form_key, editor_id, record_type,
               "VMAD", loaded.failure, minimum);
    return;
  }

  const auto* object = loaded.object(script_name);
  if (object == nullptr) {
    report.add("SCRIPT_OBJECT_MISSING", ValidationSeverity::error, form_key, editor_id,
               record_type, "VMAD",
               fo4::io::utf8(path.filename()) + " does not define the object " + script_name,
               minimum);
    return;
  }

  for (const auto& property : script.properties) {
    const auto lookup = find_inherited(*object, property.name, cache);
    if (lookup.property == nullptr && !lookup.unresolved_parent.empty()) {
      report.add("SCRIPT_PARENT_MISSING", ValidationSeverity::warning, form_key, editor_id,
                 record_type, property.name,
                 "VMAD property " + property.name + " is not declared by " + script_name +
                     ", and its parent " + lookup.unresolved_parent +
                     " has no readable .pex, so it may be inherited",
                 minimum);
      continue;
    }
    if (lookup.property == nullptr) {
      report.add("SCRIPT_PROPERTY_MISSING", ValidationSeverity::error, form_key, editor_id,
                 record_type, property.name,
                 "VMAD property " + property.name + " does not exist in " +
                     fo4::io::utf8(path.filename()) + " or its parents, so the binding is dropped "
                     "when the script loads",
                 minimum);
      continue;
    }
    const auto* declared = lookup.property;

    const auto mismatch = type_mismatch(property.type, declared->type);
    if (!mismatch.empty()) {
      report.add("SCRIPT_PROPERTY_TYPE_MISMATCH", ValidationSeverity::error, form_key, editor_id,
                 record_type, property.name,
                 "VMAD property " + property.name + " binds " + mismatch + " but " +
                     fo4::io::utf8(path.filename()) + " declares it as " + declared->type,
                 minimum);
    }

    if (property.type == 1) {
      const bool bound_to_form = property.object.has_value() && !property.object->is_null();
      const bool bound_to_alias = property.alias.value_or(-1) >= 0;
      if (!bound_to_form && !bound_to_alias) {
        report.add("SCRIPT_PROPERTY_UNBOUND", ValidationSeverity::warning, form_key, editor_id,
                   record_type, property.name,
                   "VMAD property " + property.name +
                       " is an object property with no form and no alias, so the script sees None",
                   minimum);
      }
    } else if (property.type == 11 && property.object_elements.has_value()) {
      const auto& elements = *property.object_elements;
      const bool all_bound = std::all_of(elements.begin(), elements.end(),
                                         [](const fo4::VmadObjectElement& element) {
                                           return !element.object.is_null();
                                         });
      if (!all_bound) {
        report.add("SCRIPT_PROPERTY_UNBOUND", ValidationSeverity::warning, form_key, editor_id,
                   record_type, property.name,
                   "VMAD array property " + property.name +
                       " has an element that is None, so the script sees None for that entry",
                   minimum);
      }
    }
  }
}

}  // namespace

void validate_plugin_scripts(const fo4::Plugin& plugin,
                             const std::vector<std::filesystem::path>& scripts_directories,
                             ValidationSeverity minimum,
                             ValidationReport& report) {
  if (scripts_directories.empty()) {
    report.add("SCRIPT_CHECK_SKIPPED", ValidationSeverity::info, {}, {}, {}, "VMAD",
               "No script directory was supplied, so VMAD scripts were not compared with "
               "compiled .pex files",
               minimum);
    return;
  }

  ScriptCache cache(scripts_directories);
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature == fo4::sig_tes4) continue;
    const auto* vmad = find_subrecord(*record, fo4::Signature::from_string("VMAD"));
    if (vmad == nullptr) continue;

    fo4::VmadScripts scripts;
    try {
      scripts = fo4::read_vmad_scripts(vmad->data);
    } catch (const std::exception& error) {
      report.add("VMAD_UNREADABLE", ValidationSeverity::warning, record->form_key.to_string(),
                 editor_id_of(*record), record->header.signature.to_string(), "VMAD",
                 std::string("VMAD could not be decoded: ") + error.what(), minimum);
      continue;
    }
    if (scripts.unsupported) {
      report.add("VMAD_UNREADABLE", ValidationSeverity::warning, record->form_key.to_string(),
                 editor_id_of(*record), record->header.signature.to_string(), "VMAD",
                 "VMAD holds a property shape this reader stops at, so later scripts "
                 "were not checked",
                 minimum);
    }
    for (const auto& script : scripts.scripts) {
      check_script(script.name, script, cache, *record, minimum, report);
    }
  }
}

}  // namespace fo4::pex_analysis

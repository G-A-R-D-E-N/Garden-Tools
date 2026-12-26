#include "fo4/c_api_papyrus_quest.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/papyrus/code_generator.hpp"
#include "fo4/papyrus/parser.hpp"
#include "fo4/pex/pex.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr std::string_view k_misc_archive = "Fallout4 - Misc.ba2";
constexpr std::string_view k_decompile_failed = "[decompile failed:";
constexpr std::size_t k_source_limit = 4u * 1024u * 1024u;
constexpr std::size_t k_pex_limit = 64u * 1024u * 1024u;

struct ScriptSource {
  std::string text;
  std::string origin;
  std::string archive;
  bool archive_active = true;
};

struct VanillaPex {
  std::vector<std::byte> bytes;
  std::string archive;
  bool archive_active = true;
};

std::string utf8(const fs::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

bool identifier(std::string_view name) {
  if (name.empty() || name.size() > 64) return false;
  const auto first = static_cast<unsigned char>(name.front());
  if (std::isalpha(first) == 0 && first != '_') return false;
  return std::all_of(name.begin(), name.end(), [](char ch) {
    const auto c = static_cast<unsigned char>(ch);
    return std::isalnum(c) != 0 || c == '_';
  });
}

bool reserved_device(std::string_view part) {
  const auto stem = fo4::text::fold(part);
  if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return true;
  return stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9';
}

// Constraint: the parts become file names, so each one is a bare identifier; ':' '/' and '\' all separate namespaces.
std::optional<std::vector<std::string>> script_name_parts(std::string_view raw) {
  if (raw.empty() || raw.size() > 256) return std::nullopt;
  std::vector<std::string> parts;
  std::size_t start = 0;
  for (;;) {
    const auto at = raw.find_first_of(":/\\", start);
    const auto part = raw.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start);
    if (!identifier(part) || reserved_device(part) || parts.size() == 6) return std::nullopt;
    parts.emplace_back(part);
    if (at == std::string_view::npos) return parts;
    start = at + 1;
  }
}

std::string joined(const std::vector<std::string>& items, std::string_view separator) {
  std::string out;
  for (const auto& item : items) {
    if (!out.empty()) out += separator;
    out += item;
  }
  return out;
}

bool inside_directory(const fs::path& path, const fs::path& root) {
  std::error_code ec;
  const auto canonical = fs::weakly_canonical(path, ec);
  if (ec || canonical.empty()) return false;
  const auto base = fs::weakly_canonical(root, ec);
  if (ec || base.empty()) return false;
  return std::mismatch(base.begin(), base.end(), canonical.begin(), canonical.end()).first == base.end();
}

std::string read_bounded(const fs::path& path, std::size_t limit) {
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec || size > limit) throw std::runtime_error("file exceeds its read limit: " + utf8(path));
  std::ifstream in(path, std::ios::binary);
  std::string contents(static_cast<std::size_t>(size), '\0');
  if (!in || (size != 0 && !in.read(contents.data(), static_cast<std::streamsize>(size)))) {
    throw std::runtime_error("cannot read " + utf8(path));
  }
  return contents;
}

std::string decompile(const std::vector<std::uint8_t>& bytes, const std::string& name) {
  const auto pex = fo4::pex::PexFile::fromBytes(bytes);
  if (pex.objects.size() != 1) throw std::runtime_error("PEX must contain exactly one object");
  if (!fo4::text::equals_folded(pex.objects.front().name, name)) {
    throw std::runtime_error("PEX object " + pex.objects.front().name + " is not " + name);
  }
  auto source = fo4::papyrus::Decompiler::toSource(pex);
  const auto at = source.find(k_decompile_failed);
  if (at != std::string::npos) {
    const auto end = source.find('\n', at);
    throw std::runtime_error("decompilation failed: " +
                             source.substr(at, end == std::string::npos ? std::string::npos : end - at));
  }
  return source;
}

std::optional<ScriptSource> imports_source(const fs::path& imports, const std::vector<std::string>& parts,
                                           const std::string& name) {
  auto base = imports;
  for (const auto& part : parts) base /= part;
  for (const bool compiled : {false, true}) {
    auto file = base;
    file += compiled ? ".pex" : ".psc";
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) continue;
    if (!inside_directory(file, imports)) {
      throw std::runtime_error("import file resolves outside the imports directory: " + utf8(file));
    }
    if (!compiled) return ScriptSource{read_bounded(file, k_source_limit), "imports_psc", {}};
    const auto raw = read_bounded(file, k_pex_limit);
    return ScriptSource{decompile({raw.begin(), raw.end()}, name), "imports_pex", {}};
  }
  return std::nullopt;
}

std::vector<fs::path> inactive_archives(const fs::path& data_dir, const std::vector<fs::path>& active) {
  std::vector<fs::path> archives;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(data_dir, ec)) {
    const auto& path = entry.path();
    if (!entry.is_regular_file(ec) || !fo4::text::equals_folded(utf8(path.extension()), ".ba2") ||
        fo4::papyrus::holds_no_script_archive(utf8(path.filename()))) {
      continue;
    }
    const bool known = std::any_of(active.begin(), active.end(), [&](const fs::path& other) {
      return fo4::text::equals_folded(utf8(other.filename()), utf8(path.filename()));
    });
    if (!known) archives.push_back(path);
  }
  std::sort(archives.begin(), archives.end(), [](const fs::path& a, const fs::path& b) {
    return fo4::text::fold(utf8(a.filename())) < fo4::text::fold(utf8(b.filename()));
  });
  return archives;
}

// Constraint: an unreadable Misc archive fails the lookup, since it holds the base game scripts.
void keep_readable(const std::vector<fs::path>& paths, std::vector<fs::path>& readable, std::vector<std::string>& notes) {
  for (const auto& path : paths) {
    try {
      fo4::archive::Ba2Reader::open(path);
      readable.push_back(path);
    } catch (const std::exception& error) {
      if (fo4::text::equals_folded(utf8(path.filename()), k_misc_archive)) throw;
      notes.push_back("skipped unreadable archive " + utf8(path.filename()) + ": " + error.what());
    }
  }
}

// Constraint: a script held by several archives of inactive plugins has no defined winner and is refused.
void require_single_holder(const fo4::archive::AssetResolver& assets, std::size_t inactive_count,
                           const std::string& entry, const std::string& name) {
  std::vector<std::string> holders;
  for (std::size_t i = 0; i < inactive_count; ++i) {
    if (assets.archives()[i].find(entry)) holders.push_back(utf8(assets.archives()[i].path().filename()));
  }
  if (holders.size() > 1) {
    throw std::runtime_error("script " + name + " is in several archives whose plugins are not active (" +
                             joined(holders, ", ") + "); load the owning plugin or pass an import directory");
  }
}

std::optional<VanillaPex> vanilla_pex(const fs::path& data_dir, const std::vector<std::string>& plugin_names,
                                      const std::vector<std::string>& parts, const std::string& name,
                                      std::vector<std::string>& notes) {
  const auto wanted = "scripts/" + fo4::text::fold(joined(parts, "/")) + ".pex";
  const auto active = fo4::papyrus::loaded_script_archives(data_dir, plugin_names);
  std::vector<fs::path> readable;
  keep_readable(inactive_archives(data_dir, active), readable, notes);
  const auto inactive_count = readable.size();
  keep_readable(active, readable, notes);

  const auto assets = fo4::archive::AssetResolver::open(data_dir, readable);
  const auto location = assets.locate(wanted);
  if (!location) return std::nullopt;
  if (location->origin == fo4::archive::AssetOrigin::loose) {
    const auto raw = read_bounded(location->loose_path, k_pex_limit);
    const auto* begin = reinterpret_cast<const std::byte*>(raw.data());
    return VanillaPex{{begin, begin + raw.size()}, "loose"};
  }
  const bool inactive = location->archive < inactive_count;
  if (inactive) require_single_holder(assets, inactive_count, wanted, name);
  const auto& reader = assets.archives().at(location->archive);
  if (reader.entries().at(location->entry).unpacked_size() > k_pex_limit) {
    throw std::runtime_error("archive entry exceeds its read limit: " + wanted);
  }
  return VanillaPex{assets.read(*location), utf8(reader.path().filename()), !inactive};
}

radicle_status script_reply(const fs::path& data_dir, const std::vector<std::string>& plugin_names,
                            const std::vector<std::string>& parts, const fs::path& imports, uint8_t** out_text,
                            size_t* out_size) {
  const auto name = joined(parts, ":");
  std::vector<std::string> notes;
  std::optional<ScriptSource> source;
  if (!imports.empty()) source = imports_source(imports, parts, name);
  if (!source && !data_dir.empty()) {
    if (const auto found = vanilla_pex(data_dir, plugin_names, parts, name, notes)) {
      const auto* begin = reinterpret_cast<const std::uint8_t*>(found->bytes.data());
      source = ScriptSource{decompile({begin, begin + found->bytes.size()}, name), "vanilla_pex", found->archive,
                            found->archive_active};
    }
  }
  if (!source) {
    auto message = "no source for " + name + " in imports or a vanilla BA2 under Data";
    for (const auto& note : notes) message += "; " + note;
    return radicle_c_detail::fail(RADICLE_STATUS_NOT_FOUND, message.c_str());
  }
  const auto parsed = fo4::papyrus::Parser::parse(source->text, name + ".psc");
  const json reply = {{"script", name},
                      {"origin", source->origin},
                      {"archive", source->archive},
                      {"archiveActive", source->archive_active},
                      {"source", source->text},
                      {"extends", parsed.extends.value_or("")},
                      {"parses", !parsed.hasErrors()},
                      {"notes", notes}};
  return radicle_c_detail::copy_json(reply, out_text, out_size);
}

}  // namespace

radicle_status radicle_quest_script_source_json(const char* data_dir, const char* const* plugin_names,
                                                size_t plugin_count, const char* script_name,
                                                const char* imports_dir, uint8_t** out_text, size_t* out_size) {
  radicle_c_detail::clear_error();
  if (script_name == nullptr || out_text == nullptr || out_size == nullptr ||
      (plugin_names == nullptr && plugin_count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "script_name, plugin_names and outputs are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  return radicle_c_env_detail::guarded("unknown exception while loading a quest script", [&]() -> radicle_status {
    const auto parts = script_name_parts(script_name);
    if (!parts) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                    "script name must be a Papyrus identifier, optionally namespaced with ':'");
    }
    const auto path = [](const char* text) {
      return text == nullptr || *text == '\0' ? fs::path{} : radicle_c_detail::utf8_path(text);
    };
    return script_reply(path(data_dir), radicle_c_detail::string_list(plugin_names, plugin_count), *parts,
                        path(imports_dir), out_text, out_size);
  });
}

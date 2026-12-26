#include "debug_tools.hpp"

#include <fo4/archive/assets.hpp>
#include <fo4/audio/sound_container.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4/nif/nif.hpp>
#include <fo4/nif/nif_write.hpp>
#include <fo4/pex/pex.hpp>
#include <fo4/texture/dds.hpp>

#include <algorithm>
#include <bit>
#include <charconv>
#include <limits>
#include <optional>
#include <set>
#include <span>
#include <string_view>

namespace radicle_debug_tools {
namespace {

constexpr std::size_t k_default_corpus_limit = 200;
// NIFs read per call, so the host can report progress and cancel between calls. Each call reopens
// the archives, so a long run takes at most about a hundred steps.
constexpr std::size_t k_corpus_chunk = 100;

std::string lowered(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
  return text;
}

std::span<const std::uint8_t> as_u8(const std::vector<std::byte>& bytes) {
  return {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
}

template <class Bytes>
std::size_t first_difference(const Bytes& a, const Bytes& b) {
  return static_cast<std::size_t>(
      std::distance(a.begin(), std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first));
}

std::vector<std::filesystem::path> paths_of(const json& list) {
  std::vector<std::filesystem::path> paths;
  if (!list.is_array()) return paths;
  for (const auto& item : list) {
    if (item.is_string()) paths.push_back(radicle_c_detail::utf8_path(item.get<std::string>().c_str()));
  }
  return paths;
}

struct Asset {
  std::string key;
  std::vector<std::byte> bytes;
};

std::optional<Asset> read_asset(Row& row, const json& context) {
  try {
    const auto resolver = open_assets(row, context);
    Asset asset{fo4::archive::normalize_asset_path(text_field(context, "asset")), {}};
    const auto location = resolver.locate(asset.key);
    if (!location) {
      row.set("skip", "No asset root or archive provides " + asset.key + ".");
      return std::nullopt;
    }
    asset.bytes = resolver.read(*location);
    return asset;
  } catch (const fo4::archive::AssetPathError& error) {
    row.set("error", std::string("The path is not usable: ") + error.what());
    return std::nullopt;
  }
}

void nif_roundtrip(Row& row, const json& context) {
  const auto asset = read_asset(row, context);
  if (!asset) return;
  const auto rebuilt = fo4::nif::write_nif(fo4::nif::read_nif(asset->bytes));
  row.left = side("shipped", asset->key, std::to_string(asset->bytes.size()) + " bytes");
  row.right = side("rewritten in memory", "read_nif then write_nif", std::to_string(rebuilt.size()) + " bytes");
  if (rebuilt == asset->bytes) {
    return row.set("pass",
                   "Byte-identical after read_nif and write_nif. Nothing was written to disk, and this is not a game load.");
  }
  row.diff("first differing byte at offset " + std::to_string(first_difference(rebuilt, asset->bytes)));
  row.set("fail", "The rewritten NIF differs from the shipped bytes.");
}

void check_header(Row& row, const fo4::texture::DdsInfo& info, std::int64_t payload, std::int64_t available) {
  if (available < payload) {
    row.status = "fail";
    row.diff("truncated: " + std::to_string(payload - available) + " byte(s) missing from the last mip");
  } else if (available > payload) {
    row.diff("trailing: " + std::to_string(available - payload) + " byte(s) follow the last mip");
  }
  const auto largest = std::max({info.width, info.height, info.depth, 1});
  const auto chain = static_cast<int>(std::bit_width(static_cast<unsigned>(largest)));
  if (info.mip_count > chain) {
    row.status = "fail";
    row.diff("mip chain: " + std::to_string(info.mip_count) + " mips declared, a " + std::to_string(info.width) + "x" +
             std::to_string(info.height) + "x" + std::to_string(info.depth) + " texture has at most " +
             std::to_string(chain));
  }
}

void decode_first_mip(Row& row, const fo4::texture::DdsInfo& info, std::span<const std::uint8_t> bytes) {
  if (row.status == "fail" || !info.format.is_block_compressed()) return;
  if (!fo4::texture::can_decode_block_format(info.dxgi_format())) {
    return row.diff(std::string("this reader cannot decode ") + std::string(info.format.name) +
                    "; only the header and the sizes were checked");
  }
  try {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    const auto rgba = fo4::texture::decode_dds_rgba(bytes, 0U, false, width, height);
    row.diff("decoded mip 0 to " + std::to_string(width) + "x" + std::to_string(height) + " RGBA (" +
             std::to_string(rgba.size()) + " bytes)");
  } catch (const std::exception& error) {
    row.status = "fail";
    row.diff(std::string("decoding mip 0 failed: ") + error.what());
  }
}

void dds_inspect(Row& row, const json& context) {
  const auto asset = read_asset(row, context);
  if (!asset) return;
  const auto bytes = as_u8(asset->bytes);
  std::optional<fo4::texture::DdsInfo> parsed;
  std::int64_t payload = 0;
  try {
    parsed = fo4::texture::read_dds(bytes);
    payload = parsed->payload_size();
  } catch (const fo4::texture::dds_error& error) {
    return row.set(error.type() == "UnsupportedFormat" ? "unsupported" : "fail", error.type() + ": " + error.what());
  }
  const auto& info = *parsed;
  const auto available = static_cast<std::int64_t>(asset->bytes.size()) - info.data_offset;
  row.left = side("header says", asset->key,
                  std::string(info.format.name) + " " + std::to_string(info.width) + "x" + std::to_string(info.height) +
                      ", " + std::to_string(info.mip_count) + " mip(s), " + std::to_string(payload) + " payload bytes");
  row.right = side("file holds", asset->key, std::to_string(available) + " bytes after the header");
  row.diff(std::string("layout: ") + (info.is_cube_map ? "cube map" : "2D") + ", array size " +
           std::to_string(info.array_size) + ", depth " + std::to_string(info.depth));
  row.status = "pass";
  check_header(row, info, payload, available);
  decode_first_mip(row, info, bytes);
  row.detail = row.status == "fail"
                   ? "The header, the byte size or the first mip is inconsistent; see the rows."
                   : "The header, the byte size and the mip count agree. This does not prove the game loads the texture.";
}

std::string pex_objects(Row& row, const fo4::pex::PexFile& file) {
  std::size_t variables = 0;
  std::size_t properties = 0;
  std::size_t functions = 0;
  std::size_t instructions = 0;
  for (const auto& object : file.objects) {
    std::size_t object_functions = 0;
    for (const auto& state : object.states) {
      object_functions += state.functions.size();
      for (const auto& function : state.functions) instructions += function.instructions.size();
    }
    variables += object.variables.size();
    properties += object.properties.size();
    functions += object_functions;
    row.diff("object " + object.name +
             (object.parentClassName.empty() ? "" : " extends " + object.parentClassName) + ": " +
             std::to_string(object.variables.size()) + " variable(s), " + std::to_string(object.properties.size()) +
             " property(ies), " + std::to_string(object_functions) + " state function(s)");
  }
  return std::to_string(file.objects.size()) + " object(s), " + std::to_string(variables) + " variable(s), " +
         std::to_string(properties) + " property(ies), " + std::to_string(functions) + " state function(s), " +
         std::to_string(instructions) + " instruction(s)";
}

void pex_inspect(Row& row, const json& context) {
  const auto asset = read_asset(row, context);
  if (!asset) return;
  const auto view = as_u8(asset->bytes);
  const std::vector<std::uint8_t> shipped(view.begin(), view.end());
  fo4::pex::PexFile file;
  try {
    file = fo4::pex::PexFile::fromBytes(shipped);
  } catch (const std::exception& error) {
    return row.set("fail", std::string("The file does not parse as a PEX: ") + error.what());
  }
  std::vector<std::uint8_t> rebuilt;
  try {
    rebuilt = file.toBytes();
  } catch (const std::exception& error) {
    return row.set("fail", std::string("The parsed script could not be written back: ") + error.what());
  }
  if (rebuilt != shipped) {
    row.diff("first differing byte at position " + std::to_string(first_difference(rebuilt, shipped)));
  }
  row.diff("version " + std::to_string(file.majorVersion) + "." + std::to_string(file.minorVersion) + ", game id " +
           std::to_string(file.gameId) + ", source " + file.sourceFileName + ", " +
           std::to_string(file.stringTable.size()) + " string(s), debug info " +
           (file.hasDebugInfo ? "present" : "absent"));
  const auto counts = pex_objects(row, file);
  row.left = side("shipped", asset->key, std::to_string(shipped.size()) + " bytes");
  row.right = side("rewritten in memory", "PexFile::fromBytes then toBytes", std::to_string(rebuilt.size()) + " bytes");
  if (rebuilt != shipped) return row.set("fail", "The rewritten script differs from the shipped bytes: " + counts + ".");
  row.set("pass", "Parses and rewrites to the identical bytes: " + counts +
                      ". The code is not disassembled or checked, and this is not a game load.");
}

std::optional<fo4::localization::StringTableKind> table_kind(const std::string& key) {
  const auto dot = key.find_last_of('.');
  const auto extension = dot == std::string::npos ? std::string{} : lowered(key.substr(dot));
  if (extension == ".strings") return fo4::localization::StringTableKind::strings;
  if (extension == ".dlstrings") return fo4::localization::StringTableKind::dlstrings;
  if (extension == ".ilstrings") return fo4::localization::StringTableKind::ilstrings;
  return std::nullopt;
}

void strings_inspect(Row& row, const json& context) {
  const auto asset = read_asset(row, context);
  if (!asset) return;
  const auto kind = table_kind(asset->key);
  if (!kind) {
    return row.set("unsupported",
                   "Only .strings, .dlstrings and .ilstrings files are string tables; " + asset->key + " is not one.");
  }
  fo4::localization::LocalizedStringTable table;
  try {
    table = fo4::localization::read_string_table(asset->bytes, *kind);
  } catch (const fo4::localization::StringTableError& error) {
    return row.set("fail", std::string("The table is malformed: ") + error.what());
  }
  std::set<std::string> distinct;
  std::size_t empty = 0;
  for (const auto& entry : table.entries) {
    if (entry.text.empty()) ++empty;
    distinct.insert(std::string(reinterpret_cast<const char*>(entry.text.data()), entry.text.size()));
  }
  const auto rewritten = fo4::localization::write_string_table(table);
  const auto again = fo4::localization::read_string_table(rewritten, *kind);
  const bool same = std::equal(again.entries.begin(), again.entries.end(), table.entries.begin(), table.entries.end(),
                               [](const auto& a, const auto& b) { return a.id == b.id && a.text == b.text; });
  row.left = side("shipped", asset->key, std::to_string(asset->bytes.size()) + " bytes");
  row.right = side("rewritten in memory", "write_string_table", std::to_string(rewritten.size()) + " bytes");
  row.diff(std::to_string(table.entries.size()) + " entrie(s), " + std::to_string(distinct.size()) +
           " distinct text(s), " + std::to_string(empty) + " empty");
  if (!table.entries.empty()) {
    row.diff("ids " + std::to_string(table.entries.front().id) + " to " + std::to_string(table.entries.back().id));
  }
  row.diff(std::string("rewritten bytes are ") + (rewritten == asset->bytes ? "identical to" : "different from") +
           " the shipped bytes");
  if (!same) return row.set("fail", "A rewritten copy of the table reads back with different ids or texts.");
  row.set("pass",
          "The table parses strictly and a rewrite reads back with the same ids and texts. Byte identity is only "
          "shown as a row, because the writer keeps each distinct text once.");
}

std::string container_name(fo4::audio::SoundContainerKind kind) {
  switch (kind) {
  case fo4::audio::SoundContainerKind::wav:
    return "wav";
  case fo4::audio::SoundContainerKind::xwma:
    return "xwma";
  case fo4::audio::SoundContainerKind::fuz:
    return "fuz";
  }
  return "unknown";
}

void audio_inspect(Row& row, const json& context) {
  const auto resolver = open_assets(row, context);
  const auto name = text_field(context, "asset");
  std::optional<fo4::audio::SoundAsset> sound;
  try {
    sound = fo4::audio::read_sound(resolver, name);
  } catch (const fo4::archive::AssetPathError& error) {
    return row.set("error", std::string("The path is not usable: ") + error.what());
  } catch (const std::exception& error) {
    return row.set("fail", std::string("The decoder rejected the file (damage, or a format it does not support): ") +
                               error.what());
  }
  if (!sound) return row.set("skip", "No asset root or archive provides a sound for " + name + ".");
  const auto& pcm = sound->pcm;
  const std::size_t frame_bytes = static_cast<std::size_t>(pcm.channels) * (pcm.bits_per_sample / 8U);
  const std::size_t frames = frame_bytes == 0 ? 0 : pcm.pcm.size() / frame_bytes;
  const double seconds = pcm.sample_rate == 0 ? 0.0 : static_cast<double>(frames) / pcm.sample_rate;
  row.left = side("decoded", sound->path,
                  container_name(pcm.container) + ", " + std::to_string(pcm.sample_rate) + " Hz, " +
                      std::to_string(pcm.channels) + " channel(s), " + std::to_string(pcm.bits_per_sample) + " bit");
  row.right = side("length", sound->path, std::to_string(frames) + " frame(s), " + std::to_string(seconds) + " s");
  row.status = "pass";
  if (pcm.bad_packets > 0) {
    row.status = "fail";
    row.diff(std::to_string(pcm.bad_packets) + " packet(s) failed to decode");
  }
  if (pcm.pcm.empty()) {
    row.status = "fail";
    row.diff("the decoder produced no samples");
  } else if (frame_bytes == 0 || pcm.pcm.size() % frame_bytes != 0) {
    row.status = "fail";
    row.diff("the sample block is not a whole number of frames");
  }
  row.detail = row.status == "fail"
                   ? "The sound decoded with problems; see the rows."
                   : "The file decodes to whole PCM frames with no bad packets. The lip block of a FUZ is not checked, "
                     "and this is not a game load.";
}

bool parse_limit(const std::string& text, std::size_t& limit) {
  limit = k_default_corpus_limit;
  const auto word = lowered(text);
  if (word.empty()) return true;
  if (word == "all") {
    limit = std::numeric_limits<std::size_t>::max();
    return true;
  }
  std::size_t value = 0;
  const auto* end = word.data() + word.size();
  const auto parsed = std::from_chars(word.data(), end, value);
  if (parsed.ec != std::errc{} || parsed.ptr != end || value == 0) return false;
  limit = value;
  return true;
}

struct Tally {
  std::size_t checked{0};
  std::size_t identical{0};
  std::size_t failed{0};
};

void corpus_verdict(Row& row, const Tally& t, std::size_t wanted, std::size_t total, const std::string& prefix,
                    bool cancelled) {
  row.left = side("checked", prefix, std::to_string(t.checked) + " of " + std::to_string(total));
  row.right = side("identical", "read_nif then write_nif", std::to_string(t.identical));
  if (t.failed > 0) {
    return row.set("fail", std::to_string(t.failed) + " of " + std::to_string(t.checked) +
                               " NIF(s) did not survive the round trip." +
                               (cancelled ? " The run was cancelled, so the rest was not checked." : ""));
  }
  if (cancelled) {
    return row.set("skip", "Cancelled after " + std::to_string(t.checked) + " of " + std::to_string(wanted) +
                               " NIF(s) with no mismatch; the report is partial.");
  }
  if (t.checked < total) {
    return row.set("unverified", std::to_string(t.checked) + " of " + std::to_string(total) +
                                     " NIF(s), spread evenly over the listing, are byte-identical; the other " +
                                     std::to_string(total - t.checked) +
                                     " were not read. Run again with limit all to check every one.");
  }
  row.set("pass", "All " + std::to_string(total) + " winning NIF(s) under " + prefix +
                      " are byte-identical after read_nif and write_nif. Nothing was written, and this is not a game load.");
}

// Returns {"row"} when finished, else {"tally","done","total","text"} to be passed back.
json nif_corpus(Row& row, const json& context) {
  std::size_t limit = 0;
  if (!parse_limit(text_field(context, "limit"), limit)) {
    row.set("error", "The limit must be a whole number above zero, or the word all.");
    return {{"row", row.to_json()}};
  }
  auto prefix = text_field(context, "prefix");
  if (prefix.empty()) prefix = "meshes/";
  const auto resolver = open_assets(row, context);
  const auto listing = resolver.list(prefix, ".nif", false);
  if (listing.empty()) {
    row.set("skip", "No asset root or archive provides a NIF under " + prefix + ".");
    return {{"row", row.to_json()}};
  }
  const std::size_t total = listing.size();
  const std::size_t wanted = std::min(limit, total);
  const auto previous = field_or(context, "tally", json::object());
  Tally t{static_cast<std::size_t>(count_field(previous, "checked")),
          static_cast<std::size_t>(count_field(previous, "identical")),
          static_cast<std::size_t>(count_field(previous, "failed"))};
  row.diffs = field_or(previous, "diffs", json::array()).get<std::vector<std::string>>();
  const bool cancelled = truthy(field_or(context, "cancelled", false));
  const std::size_t chunk = std::max(k_corpus_chunk, wanted / 100);
  const std::size_t stop = cancelled ? t.checked : std::min(wanted, t.checked + chunk);
  std::string last;
  while (t.checked < stop) {
    const auto& entry =
        listing[static_cast<std::size_t>(static_cast<unsigned long long>(t.checked) * total / wanted)];
    last = entry.path;
    ++t.checked;
    try {
      const auto shipped = resolver.read(entry.location);
      const auto rebuilt = fo4::nif::write_nif(fo4::nif::read_nif(shipped));
      if (rebuilt == shipped) {
        ++t.identical;
        continue;
      }
      row.diff(entry.path + ": first differing byte at position " + std::to_string(first_difference(rebuilt, shipped)) +
               " (" + std::to_string(shipped.size()) + " shipped, " + std::to_string(rebuilt.size()) + " rewritten)");
    } catch (const std::exception& error) {
      row.diff(entry.path + ": " + error.what());
    }
    ++t.failed;
  }
  if (!cancelled && t.checked < wanted) {
    return {{"tally", {{"checked", t.checked}, {"identical", t.identical}, {"failed", t.failed}, {"diffs", row.diffs}}},
            {"done", t.checked},
            {"total", wanted},
            {"text", last}};
  }
  corpus_verdict(row, t, wanted, total, prefix, cancelled);
  return {{"row", row.to_json()}};
}

struct Check {
  std::string_view tool;
  void (*run)(Row&, const json&);
};

constexpr Check k_checks[] = {
    {"nif.roundtrip", nif_roundtrip},     {"dds.inspect", dds_inspect},     {"pex.inspect", pex_inspect},
    {"strings.inspect", strings_inspect}, {"audio.inspect", audio_inspect},
};

}  // namespace

fo4::archive::AssetResolver open_assets(Row& row, const json& context) {
  const auto roots = paths_of(field_or(context, "roots", json::array()));
  const auto archives = paths_of(field_or(context, "archives", json::array()));
  auto opened = fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);
  for (const auto& failure : opened.failures) {
    row.unreadable.push_back(fo4::io::utf8(failure.path.filename()) + ": " + failure.message);
  }
  return std::move(opened.resolver);
}

radicle_editor_reports::Reply debug_tool_asset(const radicle_editor_reports::Call& call) {
  const auto tool = call.text(0);
  const auto& context = call.arg(1);
  Row row = begin_row(tool, context);
  if (tool == "nif.corpusRoundtrip") return nif_corpus(row, context);
  for (const auto& check : k_checks) {
    if (check.tool != tool) continue;
    check.run(row, context);
    return json{{"row", row.to_json()}};
  }
  return radicle_editor_reports::refuse("UnknownTool", "no debug asset check is named " + tool);
}

}  // namespace radicle_debug_tools

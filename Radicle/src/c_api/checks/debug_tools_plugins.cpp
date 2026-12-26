#include "debug_tools_plugins.hpp"

#include <fo4/io/atomic_write.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace radicle_debug_tools {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t kHedrCountOffset = 34;

std::vector<std::byte> readFileBytes(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("cannot open " + fo4::io::utf8(path));
    file.seekg(0, std::ios::end);
    const auto size = static_cast<std::size_t>(file.tellg());
    file.seekg(0);
    std::vector<std::byte> bytes(size);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (static_cast<std::size_t>(file.gcount()) != size) throw std::runtime_error("short read of " + fo4::io::utf8(path));
    return bytes;
}

void stripByteRanges(fo4::Plugin& plugin) {
    plugin.original_range.clear();
    plugin.original_data.reset();
    plugin.original_structure_fingerprint = 0;
    fo4::visit_records(plugin, [](fo4::Record& record) { record.original_range.clear(); });
}

template <class Bytes>
std::size_t firstDifference(const Bytes& a, const Bytes& b) {
    return static_cast<std::size_t>(std::distance(a.begin(), std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first));
}

}  // namespace

void plugin_roundtrip(Ctx& c, Row& d) {
    const auto source = c.path("source");
    if (source.empty()) {
        d.set("skip", "The plugin file was not found in the load order or the Data folder.");
        return;
    }
    std::error_code ec;
    if (c.scratch.empty() || !fs::create_directory(c.scratch, ec) || ec) {
        d.set("error", ec ? "The fresh scratch folder could not be created: " + ec.message()
                                 : "The fresh scratch folder could not be created (it may already exist), so nothing was written.");
        return;
    }
    [[maybe_unused]] const EmptyScratchCleanup cleanup{c.scratch};
    const auto original = readFileBytes(source);
    auto plugin = fo4::read_plugin_file(source);
    const auto records = fo4::collect_records(plugin).size();
    const auto groups = fo4::collect_groups(plugin).size();
    const auto masters = plugin.header.masters.size();
    plugin.original_range.clear();
    fo4::repair_hedr_record_count(plugin);
    const auto written = fo4::write_plugin(plugin, source);
    const auto target = c.scratch / source.filename();
    auto staged = fo4::io::StagedFile::create(target);
    staged.write(written);
    staged.finish();
    if (!std::move(staged).commit_if_absent()) {
        d.set("error", "The scratch file already existed and was not replaced.");
        return;
    }
    d.outputs.push_back(fo4::io::utf8(target));

    d.left = Side{"original", fo4::io::utf8(source), std::to_string(original.size()) + " bytes"};
    d.right = Side{"rebuilt", fo4::io::utf8(target), std::to_string(written.size()) + " bytes"};
    const std::string caveat =
        " This proves the header, master list, group and record structure rebuild; it does not prove the game accepts the file, and records keep their own original bytes.";
    if (written == original) {
        d.set("pass", "Byte-identical after a rebuild from the parsed structure." + caveat);
        return;
    }
    const auto mismatch = std::mismatch(written.begin(), written.end(), original.begin(), original.end());
    const auto firstDiff = static_cast<std::size_t>(std::distance(written.begin(), mismatch.first));
    bool hedrOnly = written.size() == original.size() && written.size() >= kHedrCountOffset + 4;
    if (hedrOnly) {
        for (std::size_t i = 0; i < written.size(); ++i) {
            if (written[i] != original[i] && (i < kHedrCountOffset || i >= kHedrCountOffset + 4)) {
                hedrOnly = false;
                break;
            }
        }
    }
    if (hedrOnly) {
        std::uint32_t stored = 0;
        std::memcpy(&stored, written.data() + kHedrCountOffset, sizeof(stored));
        if (stored == fo4::expected_hedr_record_count(plugin)) {
            std::uint32_t before = 0;
            std::memcpy(&before, original.data() + kHedrCountOffset, sizeof(before));
            d.diff("HEDR record count at offset 34: shipped " + std::to_string(before) + ", rebuilt " +
                           std::to_string(stored));
            d.set("pass", "Identical except the HEDR record count, which is rebuilt from the structure." + caveat);
            return;
        }
    }
    d.diff("first differing byte at offset " + std::to_string(firstDiff));
    try {
        const auto again = fo4::read_plugin(written, source);
        d.diff("masters: " + std::to_string(masters) + " -> " + std::to_string(again.header.masters.size()));
        d.diff("records: " + std::to_string(records) + " -> " + std::to_string(fo4::collect_records(again).size()));
        d.diff("groups: " + std::to_string(groups) + " -> " + std::to_string(fo4::collect_groups(again).size()));
    } catch (const std::exception& error) {
        d.diff(std::string("the rebuilt file does not parse: ") + error.what());
    }
    d.set("fail", "The rebuilt plugin differs from the original beyond the HEDR count.");
}

void plugin_text_roundtrip(Ctx& c, Row& d) {
    const auto source = c.path("source");
    if (source.empty()) {
        d.set("skip", "The plugin file was not found in the load order or the Data folder.");
        return;
    }
    std::error_code ec;
    if (c.scratch.empty() || !fs::create_directory(c.scratch, ec) || ec) {
        d.set("error", "The fresh scratch folder could not be created (it may already exist), so nothing was written.");
        return;
    }
    [[maybe_unused]] const EmptyScratchCleanup cleanup{c.scratch};
    const auto plugin = fo4::read_plugin_file(source);
    auto canonical = plugin;
    stripByteRanges(canonical);
    const auto expected = fo4::write_plugin(canonical);
    d.left = Side{"expected", fo4::io::utf8(source), std::to_string(expected.size()) + " bytes"};
    bool identical = true;
    for (const bool labels : {false, true}) {
        const std::string name = labels ? "with schema labels" : "plain";
        const auto folder = c.scratch / (labels ? "labels" : "plain");
        if (!fs::create_directory(folder, ec) || ec) {
            d.set("error", "An export folder could not be created inside the scratch folder.");
            return;
        }
        fs::path exported;
        std::vector<std::byte> rebuilt;
        try {
            exported = fo4::export_plugin_text(plugin, folder, fo4::TextExportOptions{labels});
            rebuilt = fo4::write_plugin(fo4::import_plugin_text(exported));
        } catch (const std::exception& error) {
            d.outputs.push_back(fo4::io::utf8(folder));
            d.set("error", "The text export or import threw during the " + name + " pass (a very large plugin may exceed a Radicle limit); the folder is kept in the scratch folder: " + error.what());
            return;
        }
        if (!labels) d.right = Side{"rebuilt from text", fo4::io::utf8(exported), std::to_string(rebuilt.size()) + " bytes"};
        if (rebuilt == expected) {
            d.diff(name + ": identical");
            fs::remove_all(folder, ec);
        } else {
            identical = false;
            d.diff(name + ": differs, first differing byte at position " + std::to_string(firstDifference(rebuilt, expected)) +
                           " (" + std::to_string(expected.size()) + " expected, " + std::to_string(rebuilt.size()) + " rebuilt)");
            d.outputs.push_back(fo4::io::utf8(folder));
        }
    }
    if (identical) {
        d.set("pass",
                  "Export to text and import back rebuilds the expected bytes, with and without schema labels. The exported text folders were removed from the scratch folder. This does not prove the game accepts the plugin.");
    } else {
        d.set("fail", "A text round trip differs from the expected bytes; the failing export folders are kept in the scratch folder.");
    }
}

namespace {

struct PluginTool {
  std::string_view tool;
  void (*run)(Ctx&, Row&);
};

constexpr PluginTool k_plugin_tools[] = {
    {"plugin.roundtrip", plugin_roundtrip},
    {"plugin.textRoundtrip", plugin_text_roundtrip},
    {"plugin.rowRoundtrip", plugin_row_roundtrip},
    {"previs.vanillaBaseline", previs_vanilla_baseline},
};

}  // namespace

radicle_editor_reports::Reply debug_tool_plugin(const radicle_editor_reports::Call& call) {
  const auto tool = call.text(0);
  for (const auto& entry : k_plugin_tools) {
    if (entry.tool != tool) continue;
    const auto& context = call.arg(1);
    Ctx ctx{context, {}};
    ctx.scratch = ctx.path("scratch");
    Row row = begin_row(tool, context);
    entry.run(ctx, row);
    return json{{"row", row.to_json()}};
  }
  return radicle_editor_reports::refuse("UnknownTool", "no debug plugin check is named " + tool);
}

}  // namespace radicle_debug_tools

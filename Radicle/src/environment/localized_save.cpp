#include "fo4/environment/localized_save.hpp"

#include "fo4/environment/strings.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/plugin/journal.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

using localization::StringTableKind;

constexpr std::array<StringTableKind, 3> k_kinds{StringTableKind::strings, StringTableKind::dlstrings,
                                                 StringTableKind::ilstrings};
constexpr std::array<const char*, 3> k_kind_names{"strings", "dlstrings", "ilstrings"};

StringTableKind table_kind(env::StringSource source) {
  return source == env::StringSource::dl ? StringTableKind::dlstrings
       : source == env::StringSource::il ? StringTableKind::ilstrings
                                         : StringTableKind::strings;
}

std::filesystem::path journal_root_or_default(std::filesystem::path root) {
  if (root.empty()) root = journal::defaultJournalRoot();
  if (root.empty()) throw std::invalid_argument("no journal folder is configured for a localized save");
  return root;
}

std::vector<std::byte> read_bytes(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) throw std::filesystem::filesystem_error("could not open the plugin", path, std::make_error_code(std::errc::io_error));
  std::vector<char> raw{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
  const auto bytes = std::as_bytes(std::span(raw));
  return {bytes.begin(), bytes.end()};
}

}

LocalizedSave LocalizedSave::open(const Plugin& plugin, const std::filesystem::path& plugin_path,
                                  LocalizedSaveOptions options) {
  LocalizedSave save;
  save.plugin_path_ = std::filesystem::absolute(plugin_path).lexically_normal();
  save.language_ = std::move(options.language);
  save.journal_root_ = journal_root_or_default(std::move(options.journal_root));
  const auto plugin_bytes = read_bytes(save.plugin_path_);
  save.plugin_baseline_ = {true, io::sha256_hex(plugin_bytes), plugin_bytes.size()};
  const std::filesystem::path strings_dir = save.plugin_path_.parent_path() / "Strings";
  const std::array strings_dirs{strings_dir};
  const auto file_name = io::utf8(save.plugin_path_.filename());
  for (auto& snapshot : env::load_plugin_string_table_snapshots(strings_dirs, plugin, save.language_, options.archives)) {
    const auto kind = table_kind(snapshot.resolved.source);
    const auto index = static_cast<std::size_t>(kind);
    if (snapshot.resolved.archive.empty()) {
      if (io::utf8(snapshot.resolved.path.filename()) !=
          io::utf8(localization::string_table_path(file_name, kind, save.language_).filename()))
        throw std::invalid_argument("a string table name differs from the plugin name only by case");
      save.table_baselines_[index] = {true, io::sha256_hex(snapshot.bytes), snapshot.bytes.size()};
    }
    localization::table_for(save.tables_, kind) = std::move(snapshot.resolved.table);
  }
  return save;
}

LocalizedValueStatus LocalizedSave::set_text(Plugin& plugin, const FormKey& record, Signature subrecord,
                                             std::size_t index, std::string_view utf8, std::uint32_t& out_id) {
  out_id = 0;
  const auto encoded = localization::encode_string_text(language_, utf8);
  if (!encoded) throw std::invalid_argument("text has a NUL byte or is not valid UTF-8");
  const auto* found = find_record(plugin, record);
  if (found == nullptr) return LocalizedValueStatus::record_missing;
  const auto kind = localization::string_table_kind(found->header.signature, subrecord);
  auto& table = localization::table_for(tables_, kind);
  const auto status = set_record_localized_text(plugin, record, subrecord, index, *encoded, table, out_id);
  if (status == LocalizedValueStatus::updated) dirty_[static_cast<std::size_t>(kind)] = true;
  return status;
}

void LocalizedSave::publish(const Plugin& plugin) {
  const auto directory = plugin_path_.parent_path();
  const auto identity = journal::JournalDestination::captureRoot(directory);
  journal::JournalRoots roots;
  roots.plugin = plugin_path_;
  roots.pluginDirectoryIdentity = identity;
  roots.approvedRoots.push_back({directory, identity});
  auto plugin_bytes = write_plugin(plugin, plugin_path_);
  std::vector<journal::JournalInput> inputs{{"plugin", "", plugin_baseline_.exists, plugin_baseline_.hash,
                                             plugin_baseline_.size, plugin_bytes}};
  std::array<Baseline, 3> next = table_baselines_;
  for (std::size_t index = 0; index < k_kinds.size(); ++index) {
    if (!dirty_[index]) continue;
    auto bytes = localization::write_string_table(localization::table_for(tables_, k_kinds[index]));
    next[index] = {true, io::sha256_hex(bytes), bytes.size()};
    journal::JournalInput input{k_kind_names[index], language_, table_baselines_[index].exists,
                                table_baselines_[index].hash, table_baselines_[index].size, std::move(bytes)};
    input.rootSelector = directory;
    input.directories = {"Strings"};
    inputs.push_back(std::move(input));
  }
  journal::prepareJournalParent(journal_root_);
  journal::Session session(journal_root_);
  session.publish(roots, inputs);
  plugin_baseline_ = {true, io::sha256_hex(plugin_bytes), plugin_bytes.size()};
  table_baselines_ = next;
  dirty_ = {};
}

bool recover_localized_saves(const std::filesystem::path& journal_root,
                             std::span<const std::filesystem::path> plugins) {
  const auto root = journal::journalRecoveryRoot(journal_root_or_default(journal_root));
  if (!journal::journalHasRecoveryFiles(root)) return false;
  std::vector<journal::JournalApprovedRoot> directories;
  std::vector<journal::JournalRoots> approved;
  for (const auto& plugin : plugins) {
    journal::JournalRoots item;
    item.plugin = std::filesystem::absolute(plugin).lexically_normal();
    item.pluginDirectoryIdentity = journal::JournalDestination::captureRoot(item.plugin.parent_path());
    const auto known = std::find_if(directories.begin(), directories.end(),
                                    [&](const auto& entry) { return entry.path == item.plugin.parent_path(); });
    if (known == directories.end()) directories.push_back({item.plugin.parent_path(), *item.pluginDirectoryIdentity});
    approved.push_back(std::move(item));
  }
  journal::Session session(root);
  bool recovered = false;
  for (auto& item : approved) {
    item.approvedRoots = directories;
    if (session.recover({item})) recovered = true;
  }
  return recovered;
}

}

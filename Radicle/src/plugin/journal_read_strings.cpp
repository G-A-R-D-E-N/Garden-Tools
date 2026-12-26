#include <fo4/plugin/journal.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/archive/ba2_reader.hpp>
#include <fo4/text/encoding.hpp>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <set>
#include <stdexcept>
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"
#include <cstdint>
#include <functional>
#include <limits>
#include <mutex>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace fo4::journal {
namespace {
constexpr std::size_t kMaxInventories = 16;
constexpr std::size_t kMaxFiles = 128;
constexpr std::uint64_t kMaxBytes = 512ull * 1024 * 1024;

bool safePart(std::string_view value) {
    return !value.empty() && value.size() <= 255 && value != "." && value != ".." &&
        value.find_first_of("/\\:\0", 0, 4) == value.npos && fo4::text::is_valid_utf8(value);
}

std::pair<std::string, std::vector<std::string>> key(const std::filesystem::path& root,
                                                     const std::vector<std::string>& directories) {
    auto foldedDirectories = directories;
    for (auto& part : foldedDirectories) part = fo4::text::fold(part);
    return {fo4::text::fold(fo4::io::utf8(root)), std::move(foldedDirectories)};
}

void validateInventory(const JournalReadStringInventory& row, const std::filesystem::path& plugin,
                       std::size_t& files, std::uint64_t& bytes) {
    const auto root = fo4::io::utf8(row.rootSelector);
    if (root.empty() || root.size() > 32768 || root.find('\0') != root.npos || !fo4::text::is_valid_utf8(root) ||
        !row.rootSelector.is_absolute() || row.rootSelector != row.rootSelector.lexically_normal() ||
        row.directories.size() > 128 || (!row.exists && !row.files.empty()))
        throw std::runtime_error("invalid loose string inventory");
    for (const auto& part : row.directories) if (!safePart(part)) throw std::runtime_error("invalid loose string directory");
    files += row.files.size();
    if (files > kMaxFiles) throw std::runtime_error("too many loose string files");
    std::set<std::string> folded;
    std::string previous;
    for (const auto& file : row.files) {
        if (!safePart(file.filename) || !isJournalStringName(file.filename, plugin) || file.sha256.size() != 64 ||
            !std::all_of(file.sha256.begin(), file.sha256.end(), [](unsigned char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) ||
            (!previous.empty() && file.filename <= previous) || !folded.insert(fo4::text::fold(file.filename)).second ||
            file.size > kMaxBytes - bytes)
            throw std::runtime_error("invalid or ambiguous loose string file");
        previous = file.filename;
        bytes += file.size;
    }
}

const JournalApprovedReadRoot& leaseFor(const std::filesystem::path& selector,
                                        const std::vector<JournalApprovedReadRoot>& approved) {
    const JournalApprovedReadRoot* found = nullptr;
    for (const auto& row : approved) {
        if (!sameJournalIdentity(selector, row.path)) continue;
        if (!row.lease || !sameJournalIdentity(row.path, row.lease->path()) || found)
            throw std::runtime_error("ambiguous or mismatched loose string read root");
        found = &row;
    }
    if (!found) throw std::runtime_error("loose string read root is not authorized");
    return *found;
}

std::string encodeRows(const std::vector<JournalReadStringInventory>& rows) {
    nlohmann::json document = nlohmann::json::array();
    for (const auto& row : rows) {
        nlohmann::json files = nlohmann::json::array();
        for (const auto& file : row.files) files.push_back({{"filename", file.filename}, {"size", file.size}, {"sha256", file.sha256}});
        document.push_back({{"root", fo4::io::utf8(row.rootSelector)}, {"directories", row.directories},
                            {"exists", row.exists}, {"files", std::move(files)}});
    }
    return document.dump();
}
}

std::string encodeJournalReadStringInventories(const std::vector<JournalReadStringInventory>& inventories,
                                              const std::filesystem::path& plugin) {
    if (inventories.size() > kMaxInventories) throw std::runtime_error("too many loose string inventories");
    std::size_t files = 0; std::uint64_t bytes = 0;
    std::set<std::pair<std::string, std::vector<std::string>>> unique;
    for (const auto& row : inventories) {
        validateInventory(row, plugin, files, bytes);
        if (!unique.insert(key(row.rootSelector, row.directories)).second)
            throw std::runtime_error("duplicate loose string inventory");
    }
    return encodeRows(inventories);
}

std::vector<JournalReadStringInventory> decodeJournalReadStringInventories(std::string_view text,
                                                                            const std::filesystem::path& plugin) {
    if (text.size() > 1024 * 1024) throw std::runtime_error("loose string inventory JSON too large");
    const auto depthLimit = [](int depth, nlohmann::json::parse_event_t, nlohmann::json&) {
        if (depth > 8) throw std::runtime_error("loose string inventory nesting is too deep");
        return true;
    };
    const auto document = nlohmann::json::parse(text, depthLimit);
    if (!document.is_array() || document.size() > kMaxInventories) throw std::runtime_error("invalid loose string inventories");
    std::vector<JournalReadStringInventory> result;
    std::set<std::pair<std::string, std::vector<std::string>>> unique;
    std::size_t files = 0; std::uint64_t bytes = 0;
    for (const auto& row : document) {
        if (!row.is_object() || row.size() != 4 || !row.contains("root") || !row["root"].is_string() ||
            !row.contains("directories") || !row["directories"].is_array() || !row.contains("exists") ||
            !row["exists"].is_boolean() || !row.contains("files") || !row["files"].is_array())
            throw std::runtime_error("invalid loose string inventory row");
        const auto root = row["root"].get<std::string>();
        if (root.find('\0') != root.npos || !fo4::text::is_valid_utf8(root)) throw std::runtime_error("invalid loose string root");
        JournalReadStringInventory inventory; inventory.rootSelector = fo4::io::from_utf8(root); inventory.exists = row["exists"].get<bool>();
        for (const auto& part : row["directories"]) { if (!part.is_string()) throw std::runtime_error("invalid loose string directory"); inventory.directories.push_back(part.get<std::string>()); }
        for (const auto& item : row["files"]) {
            if (!item.is_object() || item.size() != 3 || !item.contains("filename") || !item["filename"].is_string() ||
                !item.contains("size") || !item["size"].is_number_unsigned() || !item.contains("sha256") || !item["sha256"].is_string())
                throw std::runtime_error("invalid loose string file row");
            inventory.files.push_back({item["filename"].get<std::string>(), item["size"].get<std::uint64_t>(), item["sha256"].get<std::string>()});
        }
        validateInventory(inventory, plugin, files, bytes);
        if (!unique.insert(key(inventory.rootSelector, inventory.directories)).second) throw std::runtime_error("duplicate loose string inventory");
        result.push_back(std::move(inventory));
    }
    return result;
}

std::vector<JournalReadStringInventory> captureJournalReadStringInventories(
    const std::vector<JournalArchiveReference>& directories, const std::vector<JournalApprovedReadRoot>& approved,
    const std::filesystem::path& plugin) {
    if (directories.size() > kMaxInventories) throw std::runtime_error("too many loose string inventories");
    std::vector<JournalReadStringInventory> result;
    std::size_t fileCount = 0; std::uint64_t total = 0;
    for (const auto& ref : directories) {
        if (std::any_of(result.begin(), result.end(), [&](const auto& existing) {
            return sameJournalIdentity(existing.rootSelector, ref.rootSelector) && existing.directories == ref.directories;
        })) throw std::runtime_error("duplicate loose string inventory");
        if (!ref.rootSelector.is_absolute() || ref.rootSelector != ref.rootSelector.lexically_normal() || ref.directories.size() > 128)
            throw std::runtime_error("invalid loose string directory reference");
        const auto& approvedRoot = leaseFor(ref.rootSelector, approved);
        JournalReadStringInventory row{ref.rootSelector, ref.directories, false, {}};
        std::filesystem::path directory;
        for (const auto& part : ref.directories) { if (!safePart(part)) throw std::runtime_error("invalid loose string directory"); directory /= fo4::io::from_utf8(part); }
        const auto entries = approvedRoot.lease->listOptional(directory, 4096);
        row.exists = entries.has_value();
        if (entries) for (const auto& name : *entries) {
            if (!fo4::text::is_valid_utf8(name) || !isJournalStringName(name, plugin)) continue;
            if (!safePart(name)) throw std::runtime_error("invalid loose string filename");
            if (++fileCount > kMaxFiles) throw std::runtime_error("too many loose string files");
            auto source = approvedRoot.lease->open(directory / fo4::io::from_utf8(name), kMaxBytes - total);
            const auto size = source->size();
            if (size > kMaxBytes - total) throw std::runtime_error("loose string inventory too large");
            total += size;
            row.files.push_back({name, size, fo4::archive::hash_byte_source(source)});
        }
        std::sort(row.files.begin(), row.files.end(), [](const auto& a, const auto& b) { return a.filename < b.filename; });
        std::set<std::string> folded;
        for (const auto& file : row.files) if (!folded.insert(fo4::text::fold(file.filename)).second)
            throw std::runtime_error("ambiguous loose string filename");
        result.push_back(std::move(row));
    }
    return result;
}

JournalReadStringInventory journalReadStringInventoryFromFiles(
    const std::filesystem::path& rootSelector, std::vector<std::string> directories, bool exists,
    std::vector<JournalReadStringFile> files, const std::filesystem::path& plugin) {
    JournalReadStringInventory result{rootSelector, std::move(directories), exists, std::move(files)};
    if (result.files.size() > kMaxFiles) throw std::runtime_error("too many held loose string files");
    std::uint64_t total = 0;
    for (const auto& file : result.files) {
        if (file.size > kMaxBytes - total) throw std::runtime_error("held loose string inventory too large");
        total += file.size;
    }
    std::sort(result.files.begin(), result.files.end(), [](const auto& a, const auto& b) { return a.filename < b.filename; });
    std::size_t count = 0; total = 0;
    validateInventory(result, plugin, count, total);
    return result;
}

void verifyJournalReadStringInventories(const std::vector<JournalReadStringInventory>& inventories,
                                       const std::vector<JournalApprovedReadRoot>& approved,
                                       const std::filesystem::path& plugin) {
    for (std::size_t i = 0; i < inventories.size(); ++i) for (std::size_t j = i + 1; j < inventories.size(); ++j)
        if (sameJournalIdentity(inventories[i].rootSelector, inventories[j].rootSelector) &&
            inventories[i].directories == inventories[j].directories) throw std::runtime_error("duplicate loose string inventory");
    const auto current = captureJournalReadStringInventories([&] {
        std::vector<JournalArchiveReference> refs; refs.reserve(inventories.size());
        for (const auto& row : inventories) refs.push_back({row.rootSelector, row.directories, {}});
        return refs;
    }(), approved, plugin);
    if (encodeJournalReadStringInventories(current, plugin) != encodeJournalReadStringInventories(inventories, plugin))
        throw std::runtime_error("loose string inventory changed");
}
}

namespace fo4 {
namespace {

const std::vector<RecordVersion> k_empty_versions;

bool has_identity(const FormKey& key) {
  return !key.owner().empty();
}

std::uint32_t checked_u32(std::size_t value) {
  if (value > std::numeric_limits<std::uint32_t>::max()) {
    throw std::length_error("reference index exceeds 32-bit limits");
  }
  return static_cast<std::uint32_t>(value);
}

// Invariant: stable, so entries of one key keep link position order.
template <class Links, class KeyOf>
void group_by_key(const Links& links, std::size_t key_count, KeyOf key_of,
                  std::vector<std::uint32_t>& offsets, std::vector<std::uint32_t>& order) {
  offsets.assign(key_count + 1, 0);
  for (const auto& link : links) ++offsets[static_cast<std::size_t>(key_of(link)) + 1];
  std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
  order.resize(links.size());
  std::vector<std::uint32_t> cursor(offsets.begin(), offsets.end() - 1);
  for (std::size_t i = 0; i < links.size(); ++i) {
    order[cursor[key_of(links[i])]++] = static_cast<std::uint32_t>(i);
  }
}

// Requires plugin_begin to end with links.size(), so every link position has a plugin slot.
template <class Index>
std::size_t plugin_of(const Index& index, std::uint32_t position) {
  const auto it = std::upper_bound(index.plugin_begin.begin(), index.plugin_begin.end(), position);
  return static_cast<std::size_t>(it - index.plugin_begin.begin()) - 1;
}

template <class Hit, class Index, class MakeHit>
std::vector<Hit> hits_for(const Index& index, const FormKey& key,
                          const std::vector<std::uint32_t>& offsets,
                          const std::vector<std::uint32_t>& order, MakeHit make_hit) {
  std::vector<Hit> hits;
  const auto found = std::lower_bound(index.keys.begin(), index.keys.end(), key);
  if (found == index.keys.end() || !(*found == key)) return hits;
  const auto id = static_cast<std::size_t>(found - index.keys.begin());
  hits.reserve(offsets[id + 1] - offsets[id]);
  for (std::size_t i = offsets[id]; i < offsets[id + 1]; ++i) {
    const auto position = order[i];
    hits.push_back(make_hit(index.links[position], plugin_of(index, position)));
  }
  return hits;
}

}  // namespace

ConflictGraph ConflictGraph::build(std::span<const Plugin* const> load_order) {
  ConflictGraph graph;
  graph.plugins_.assign(load_order.begin(), load_order.end());

  for (std::size_t index = 0; index < load_order.size(); ++index) {
    const auto* plugin = load_order[index];
    if (plugin == nullptr) {
      continue;
    }

    for (const auto* record : collect_first_records(*plugin)) {
      if (!has_identity(record->form_key)) {
        continue;
      }
      graph.records_[record->form_key].push_back({
          record->form_key,
          plugin->key,
          record->header.signature,
          index,
          is_partial_form(*record),
      });
    }
  }

  return graph;
}

ConflictGraph::ReferenceIndex ConflictGraph::build_reference_index(
    std::span<const Plugin* const> plugins) {
  ReferenceIndex index;
  std::vector<FormKey> interned;
  index.plugin_begin.reserve(plugins.size() + 1);
  {
    std::unordered_map<FormKey, std::uint32_t> ids;
    const auto intern = [&](const FormKey& key) {
      const auto [it, inserted] = ids.try_emplace(key, 0u);
      if (inserted) {
        it->second = checked_u32(interned.size());
        interned.push_back(key);
      }
      return it->second;
    };
    for (const auto* plugin : plugins) {
      index.plugin_begin.push_back(checked_u32(index.links.size()));
      if (plugin == nullptr) {
        continue;
      }
      for (const auto& hit : collect_form_links(*plugin)) {
        if (!has_identity(hit.key) || !has_identity(hit.record)) {
          continue;
        }
        const auto source = intern(hit.record);
        const auto target = intern(hit.key);
        index.links.push_back({source, target, hit.subrecord.packed(), checked_u32(hit.offset)});
      }
    }
  }
  index.plugin_begin.push_back(checked_u32(index.links.size()));
  index.links.shrink_to_fit();

  std::vector<std::uint32_t> rank(interned.size());
  {
    std::vector<std::uint32_t> order(interned.size());
    std::iota(order.begin(), order.end(), 0u);
    std::sort(order.begin(), order.end(),
              [&](std::uint32_t a, std::uint32_t b) { return interned[a] < interned[b]; });
    index.keys.reserve(interned.size());
    for (std::size_t sorted = 0; sorted < order.size(); ++sorted) {
      rank[order[sorted]] = static_cast<std::uint32_t>(sorted);
      index.keys.push_back(interned[order[sorted]]);
    }
  }
  std::vector<FormKey>().swap(interned);
  for (auto& link : index.links) {
    link.source = rank[link.source];
    link.target = rank[link.target];
  }
  std::vector<std::uint32_t>().swap(rank);

  group_by_key(index.links, index.keys.size(), [](const Link& link) { return link.target; },
               index.inbound_offsets, index.inbound_links);
  group_by_key(index.links, index.keys.size(), [](const Link& link) { return link.source; },
               index.outbound_offsets, index.outbound_links);
  return index;
}

void ConflictGraph::ensure_references() const {
  if (referencesBuilt_) return;
  references_ = build_reference_index(plugins_);
  referencesBuilt_ = true;
}

void ConflictGraph::release_references() const {
  std::scoped_lock lock(*referencesMutex_);
  references_ = ReferenceIndex{};
  referencesBuilt_ = false;
}

bool ConflictGraph::references_built() const {
  std::scoped_lock lock(*referencesMutex_);
  return referencesBuilt_;
}

const std::vector<RecordVersion>& ConflictGraph::versions(const FormKey& key) const noexcept {
  const auto it = records_.find(key);
  return it == records_.end() ? k_empty_versions : it->second;
}

const RecordVersion* ConflictGraph::winner(const FormKey& key) const noexcept {
  const auto& entries = versions(key);
  if (entries.empty()) return nullptr;
  for (auto it = entries.rbegin(); it + 1 != entries.rend(); ++it) {
    if (!it->partial_form) return &*it;
  }
  return &entries.front();
}

std::vector<ReferencedByHit> ConflictGraph::referenced_by(const FormKey& key) const {
  std::scoped_lock lock(*referencesMutex_);
  ensure_references();
  return hits_for<ReferencedByHit>(
      references_, key, references_.inbound_offsets, references_.inbound_links,
      [&](const Link& link, std::size_t plugin_index) {
        return ReferencedByHit{references_.keys[link.source], plugins_[plugin_index]->key,
                               Signature::from_bytes(link.subrecord), link.offset, plugin_index};
      });
}

bool ConflictGraph::has_references(const FormKey& key) const {
  std::scoped_lock lock(*referencesMutex_);
  ensure_references();
  const auto found = std::lower_bound(references_.keys.begin(), references_.keys.end(), key);
  if (found == references_.keys.end() || !(*found == key)) return false;
  const auto id = static_cast<std::size_t>(found - references_.keys.begin());
  return references_.inbound_offsets[id + 1] != references_.inbound_offsets[id];
}

std::vector<OutgoingReferenceHit> ConflictGraph::references_from(const FormKey& key) const {
  std::scoped_lock lock(*referencesMutex_);
  ensure_references();
  return hits_for<OutgoingReferenceHit>(
      references_, key, references_.outbound_offsets, references_.outbound_links,
      [&](const Link& link, std::size_t plugin_index) {
        return OutgoingReferenceHit{references_.keys[link.target], plugins_[plugin_index]->key,
                                    Signature::from_bytes(link.subrecord), link.offset,
                                    plugin_index};
      });
}

std::vector<FormKey> ConflictGraph::conflicts() const {
  std::vector<FormKey> out;
  for (const auto& [key, versions] : records_) {
    if (versions.size() > 1) {
      out.push_back(key);
    }
  }
  return out;
}

std::vector<FormKey> ConflictGraph::all_keys() const {
  std::vector<FormKey> out;
  for (const auto& entry : records_) {
    out.push_back(entry.first);
  }
  return out;
}

}  // namespace fo4

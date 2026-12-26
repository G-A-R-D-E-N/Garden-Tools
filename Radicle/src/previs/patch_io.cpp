#include "fo4/previs/patch_io.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/previs/uvd.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <stdexcept>
#include <system_error>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <cerrno>
  #include <fcntl.h>
  #include <sys/file.h>
  #include <unistd.h>
#endif

namespace fo4::previs {
namespace {

std::string ascii_lower(std::string text) {
  for (char& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}

std::string legacy_ledger_key(const std::filesystem::path& tome) {
  auto text = fo4::io::utf8(tome);
  std::ranges::replace(text, '\\', '/');
  return ascii_lower(std::move(text));
}

std::string ledger_key(const std::filesystem::path& tome) {
  std::error_code ec;
  const auto canonical = std::filesystem::weakly_canonical(tome, ec);
  return legacy_ledger_key(ec ? tome : canonical);
}

nlohmann::json::const_iterator find_tome(const nlohmann::json& tomes, const std::filesystem::path& tome) {
  const auto found = tomes.find(ledger_key(tome));
  return found != tomes.end() ? found : tomes.find(legacy_ledger_key(tome));
}

std::optional<std::string> guard_tome_write(const std::filesystem::path& path, std::span<const std::byte> new_bytes,
                                            GeneratedTomeLedger& ledger, TomeOrigin origin,
                                            std::vector<std::byte>& seen) {
  const auto existing = read_patch_file(path);
  seen = existing;
  std::optional<TomeOrigin> recorded;
  if (!existing.empty() && validate_uvd(existing).empty()) {
    if (const auto other = ledger.other_cell(path)) {
      return "refusing to replace the tome at " + fo4::io::utf8(path) + "; it was generated for cell " + *other +
             ", which shares its file name";
    }
    recorded = ledger.origin_of(path, existing);
    if (recorded != TomeOrigin::generated) {
      if (std::ranges::equal(existing, new_bytes)) return std::nullopt;
      return std::string(new_bytes.empty() ? "refusing to remove" : "refusing to replace") + " validated tome at " +
             fo4::io::utf8(path) +
             (recorded == TomeOrigin::copied
                  ? "; it is a copied cluster tome that may hold data for other cells"
                  : "; this tool did not generate it or it changed since, so it may hold cluster data") +
             "; move or delete it to let this tool generate its own";
    }
  }
  if (!new_bytes.empty()) {
    ledger.record(path, new_bytes, origin,
                  recorded == TomeOrigin::generated ? std::span<const std::byte>(existing) : std::span<const std::byte>{});
  }
  return std::nullopt;
}

std::string lock_name(const std::filesystem::path& path) {
  std::error_code ec;
  auto key = fo4::io::generic_utf8(std::filesystem::weakly_canonical(path, ec));
  if (ec) key = fo4::io::generic_utf8(path);
  key = ascii_lower(std::move(key));
  return fo4::io::sha256_hex(std::as_bytes(std::span<const char>(key.data(), key.size())));
}

#if defined(_WIN32)
using LockHandle = HANDLE;

LockHandle acquire_lock(const std::string& name) {
  const std::wstring wide = L"Global\\radicle-previs-" + std::wstring(name.begin(), name.end());
  const HANDLE handle = ::CreateMutexW(nullptr, FALSE, wide.c_str());
  if (handle == nullptr) {
    throw std::system_error(static_cast<int>(::GetLastError()), std::system_category(), "open previs lock");
  }
  const auto waited = ::WaitForSingleObject(handle, INFINITE);
  if (waited != WAIT_OBJECT_0 && waited != WAIT_ABANDONED) {
    const auto error = static_cast<int>(::GetLastError());
    ::CloseHandle(handle);
    throw std::system_error(error, std::system_category(), "take previs lock");
  }
  return handle;
}

void release_lock(LockHandle handle) {
  ::ReleaseMutex(handle);
  ::CloseHandle(handle);
}
#else
using LockHandle = int;

LockHandle acquire_lock(const std::string& name) {
  const auto file = "/tmp/radicle-previs-" + name + ".lock";
  const int fd = ::open(file.c_str(), O_CREAT | O_RDONLY | O_CLOEXEC | O_NOFOLLOW, 0666);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "open previs lock");
  if (::flock(fd, LOCK_EX) != 0) {
    const int error = errno;
    ::close(fd);
    throw std::system_error(error, std::generic_category(), "take previs lock");
  }
  return fd;
}

void release_lock(LockHandle handle) { ::close(handle); }
#endif

struct LockSet {
  std::vector<LockHandle> held;
  ~LockSet() {
    for (auto it = held.rbegin(); it != held.rend(); ++it) release_lock(*it);
  }
};

}  // namespace

std::vector<std::byte> read_patch_file(const std::filesystem::path& path) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(path, error)) return {};
  return fo4::io::try_read_binary_file(path).value_or(std::vector<std::byte>{});
}

void FileTransaction::write(std::filesystem::path path, std::vector<std::byte> bytes) {
  entries_.push_back(Entry{std::move(path), std::move(bytes), false, false, false, false, {}, std::nullopt});
}

void FileTransaction::write_record(std::filesystem::path path, std::vector<std::byte> bytes) {
  write(std::move(path), std::move(bytes));
  entries_.back().record = true;
}

void FileTransaction::remove(std::filesystem::path path) {
  entries_.push_back(Entry{std::move(path), {}, true, false, false, false, {}, std::nullopt});
}

void FileTransaction::expect_before(const std::filesystem::path& path, std::vector<std::byte> bytes) {
  for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
    if (it->path == path) {
      it->expected_before = std::move(bytes);
      return;
    }
  }
}

std::optional<std::string> FileTransaction::snapshot_targets() {
  std::error_code ec;
  for (auto& entry : entries_) {
    entry.existed = std::filesystem::is_regular_file(entry.path, ec);
    if (entry.expected_before) {
      const auto current = entry.existed ? read_patch_file(entry.path) : std::vector<std::byte>{};
      if (current != *entry.expected_before) {
        return fo4::io::utf8(entry.path) + " changed after it was checked, so it was not replaced";
      }
    }
    if (!entry.existed) continue;
    entry.before = read_patch_file(entry.path);
    if (entry.before.empty() && std::filesystem::file_size(entry.path, ec) > 0) {
      return "could not read " + fo4::io::utf8(entry.path) + " to keep a copy for rollback";
    }
  }
  return std::nullopt;
}

std::optional<std::string> FileTransaction::create_parent_folders() {
  std::error_code ec;
  for (const auto& entry : entries_) {
    if (entry.removal || !entry.path.has_parent_path()) continue;
    std::vector<std::filesystem::path> missing;
    for (auto folder = entry.path.parent_path(); !folder.empty() && folder != folder.parent_path();
         folder = folder.parent_path()) {
      if (std::filesystem::exists(folder, ec)) break;
      missing.push_back(folder);
    }
    created_folders_.reserve(created_folders_.size() + missing.size());
    for (auto folder = missing.rbegin(); folder != missing.rend(); ++folder) {
      if (std::filesystem::create_directory(*folder, ec)) created_folders_.push_back(*folder);
      if (ec) {
        remove_created_folders();
        return "could not create " + fo4::io::utf8(*folder) + ": " + ec.message();
      }
    }
  }
  return std::nullopt;
}

std::optional<std::string> FileTransaction::commit() {
  if (auto failed = snapshot_targets()) return failed;
  if (auto failed = create_parent_folders()) return failed;
  std::error_code ec;
  std::vector<fo4::io::StagedFile> staged;
  staged.reserve(entries_.size());
  try {
    for (const auto& entry : entries_) {
      if (entry.removal) continue;
      auto file = fo4::io::StagedFile::create(entry.path);
      file.write(entry.bytes);
      file.finish();
      staged.push_back(std::move(file));
    }
  } catch (const std::exception& error) {
    staged.clear();
    remove_created_folders();
    return std::string(error.what());
  }
  std::size_t next = 0;
  for (auto& entry : entries_) {
    try {
      if (entry.removal) {
        if (entry.existed && !std::filesystem::remove(entry.path, ec)) {
          throw std::runtime_error("could not remove " + fo4::io::utf8(entry.path));
        }
      } else if (entry.expected_before && !entry.existed) {
        if (!std::move(staged[next++]).commit_if_absent()) {
          throw std::runtime_error(fo4::io::utf8(entry.path) + " appeared after it was checked, so it was not replaced");
        }
      } else {
        std::move(staged[next++]).commit();
      }
      entry.applied = true;
    } catch (const std::exception& error) {
      staged.clear();
      std::string text = error.what();
      if (const auto unrestored = rollback(); !unrestored.empty()) text += "; could not restore: " + unrestored;
      return text;
    }
  }
  return std::nullopt;
}

// Constraint: the paths that could not be put back are returned, so the caller reports them.
std::string FileTransaction::rollback() {
  std::string unrestored;
  for (auto it = entries_.rbegin(); it != entries_.rend(); ++it) {
    if (!it->applied) continue;
    if (it->record && !unrestored.empty()) continue;
    std::error_code ec;
    bool restored = true;
    try {
      if (it->removal ? std::filesystem::exists(it->path) : read_patch_file(it->path) != it->bytes) {
        restored = false;
      } else if (it->existed) {
        fo4::io::write_file_atomic(it->path, it->before);
      } else if (!it->removal) {
        std::filesystem::remove(it->path, ec);
        restored = !ec;
      }
    } catch (const std::exception&) {
      restored = false;
    }
    if (!restored) unrestored += (unrestored.empty() ? "" : ", ") + fo4::io::utf8(it->path);
    it->applied = false;
  }
  remove_created_folders();
  return unrestored;
}

void FileTransaction::remove_created_folders() {
  std::error_code ec;
  for (auto it = created_folders_.rbegin(); it != created_folders_.rend(); ++it) std::filesystem::remove(*it, ec);
  created_folders_.clear();
}

std::shared_ptr<void> lock_patch_paths(std::vector<std::filesystem::path> paths) {
  std::vector<std::string> names;
  names.reserve(paths.size());
  for (const auto& path : paths) names.push_back(lock_name(path));
  std::ranges::sort(names);
  const auto repeated = std::ranges::unique(names);
  names.erase(repeated.begin(), repeated.end());
  auto locks = std::make_shared<LockSet>();
  locks->held.reserve(names.size());
  for (const auto& name : names) locks->held.push_back(acquire_lock(name));
  return locks;
}

std::optional<CdxFile> read_patch_cdx(const std::filesystem::path& path) {
  const auto bytes = read_patch_file(path);
  if (bytes.empty()) return std::nullopt;
  try {
    auto file = parse_cdx(bytes);
    const auto unsorted = std::ranges::adjacent_find(file.rows, [](const CdxRow& a, const CdxRow& b) {
      return b.form < a.form || (b.form == a.form && b.key < a.key);
    });
    if (unsorted != file.rows.end()) return std::nullopt;
    return file;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

CdxRowLookup find_cdx_rows_in_indexes(const std::filesystem::path& data_dir, std::span<const Plugin* const> order,
                                      const Plugin& patch, const FormKey& row_key, std::uint32_t grid) {
  CdxRowLookup out;
  for (const auto* index_plugin : order) {
    const auto stem = fo4::io::utf8(fo4::io::from_utf8(index_plugin->key.filename()).stem());
    const auto file = read_patch_cdx(data_dir / fo4::io::from_utf8(stem + ".cdx"));
    if (!file) continue;
    std::uint32_t form_value = 0;
    try {
      form_value = encode_plugin_form_id(row_key, plugin_form_id_context(*index_plugin)).value();
    } catch (const std::exception&) {
      continue;
    }
    if (!out.searched.empty()) out.searched += ", ";
    out.searched += stem + ".cdx";
    const auto found = find_cdx_rows(*file, CdxCellKey{.form = form_value, .grid = grid});
    if (found.empty()) continue;
    const auto source_context = plugin_form_id_context(*index_plugin);
    const auto patch_context = plugin_form_id_context(patch);
    const auto patch_form = encode_plugin_form_id(row_key, patch_context).value();
    for (const auto& row : found) {
      auto extra = row.extra;
      if (cdx_kind(row.key) == k_cdx_kind_exterior_oc) {
        try {
          const auto cell = resolve_plugin_form_id(RawFormId{extra}, source_context);
          extra = encode_plugin_form_id(cell, patch_context).value();
        } catch (const std::exception&) {
          continue;
        }
      }
      out.rows.push_back(CdxRow{row.key, patch_form, row.value, extra});
    }
    if (out.rows.empty())
      continue;
    out.source = stem + ".cdx";
    break;
  }
  return out;
}

GeneratedTomeLedger::GeneratedTomeLedger(std::filesystem::path ledger_path) : path_(std::move(ledger_path)) {
  read_ = read_patch_file(path_);
  if (read_.empty()) {
    std::error_code size_error;
    if (std::filesystem::file_size(path_, size_error) > 0 && !size_error) {
      problem_ = "the tome ledger " + fo4::io::utf8(path_) + " could not be read, so it was not replaced";
    }
    return;
  }
  const auto* first = reinterpret_cast<const char*>(read_.data());
  auto parsed = nlohmann::json::parse(first, first + read_.size(), nullptr, false);
  if (parsed.is_object() && parsed.contains("tomes") && parsed["tomes"].is_object()) {
    document_ = std::move(parsed);
  } else {
    problem_ = "the tome ledger " + fo4::io::utf8(path_) + " is not a readable ledger, so it was not replaced; move or delete it";
  }
}

void GeneratedTomeLedger::claim(std::string_view plugin, std::string_view cell) {
  cell_ = cell;
  if (problem_) return;
  const auto owner = document_.find("plugin");
  if (owner == document_.end()) {
    document_["plugin"] = std::string(plugin);
    dirty_ = true;
  } else if (!owner->is_string() || ascii_lower(owner->get<std::string>()) != ascii_lower(std::string(plugin))) {
    problem_ = "the tome ledger " + fo4::io::utf8(path_) + " and the CDX beside it belong to another plugin, so " +
               std::string(plugin) + " cannot share them; rename the patch plugin";
  }
}

std::optional<std::string> GeneratedTomeLedger::other_cell(const std::filesystem::path& tome) const {
  const auto& tomes = document_["tomes"];
  const auto found = find_tome(tomes, tome);
  if (cell_.empty() || found == tomes.end() || !found->is_object()) return std::nullopt;
  const auto cell = found->find("cell");
  if (cell == found->end() || !cell->is_string() || ascii_lower(cell->get<std::string>()) == ascii_lower(cell_)) {
    return std::nullopt;
  }
  return cell->get<std::string>();
}

std::optional<TomeOrigin> GeneratedTomeLedger::origin_of(const std::filesystem::path& tome,
                                                         std::span<const std::byte> bytes) const {
  const auto& tomes = document_["tomes"];
  const auto found = find_tome(tomes, tome);
  if (found == tomes.end()) return std::nullopt;
  const auto hash = fo4::io::sha256_hex(bytes);
  if (found->is_string()) {
    if (found->get<std::string>() == hash) return TomeOrigin::generated;
    return std::nullopt;
  }
  if (!found->is_object()) return std::nullopt;
  const auto holds = [&](const char* field, const std::string& wanted) {
    const auto value = found->find(field);
    return value != found->end() && value->is_string() && value->get<std::string>() == wanted;
  };
  if (holds("previous", hash)) return TomeOrigin::generated;
  if (!holds("hash", hash)) return std::nullopt;
  return holds("origin", "copied") ? TomeOrigin::copied : TomeOrigin::generated;
}

void GeneratedTomeLedger::record(const std::filesystem::path& tome, std::span<const std::byte> bytes,
                                 TomeOrigin origin, std::span<const std::byte> replaced) {
  nlohmann::json value = {{"hash", fo4::io::sha256_hex(bytes)}};
  if (origin == TomeOrigin::copied) value["origin"] = "copied";
  if (!cell_.empty()) value["cell"] = cell_;
  if (!replaced.empty() && !std::ranges::equal(replaced, bytes)) value["previous"] = fo4::io::sha256_hex(replaced);
  auto& entry = document_["tomes"][ledger_key(tome)];
  if (entry == value) return;
  entry = std::move(value);
  dirty_ = true;
}

std::optional<std::vector<std::string>> GeneratedTomeLedger::cdx_masters(std::span<const std::byte> cdx) const {
  const auto found = document_.find("cdx");
  if (cdx.empty() || found == document_.end() || !found->is_object()) return std::nullopt;
  const auto hash = fo4::io::sha256_hex(cdx);
  const auto masters_of = [&](const nlohmann::json& version) -> std::optional<std::vector<std::string>> {
    if (!version.is_object()) return std::nullopt;
    const auto recorded = version.find("hash");
    const auto masters = version.find("masters");
    if (recorded == version.end() || *recorded != hash || masters == version.end() || !masters->is_array() ||
        !std::ranges::all_of(*masters, [](const nlohmann::json& name) { return name.is_string(); })) {
      return std::nullopt;
    }
    return masters->get<std::vector<std::string>>();
  };
  if (auto current = masters_of(*found)) return current;
  const auto previous = found->find("previous");
  return previous == found->end() ? std::nullopt : masters_of(*previous);
}

void GeneratedTomeLedger::record_cdx(std::span<const std::byte> cdx, const std::vector<std::string>& masters,
                                     std::span<const std::byte> replaced,
                                     const std::vector<std::string>& replaced_masters) {
  nlohmann::json value = {{"hash", fo4::io::sha256_hex(cdx)}, {"masters", masters}};
  if (!replaced.empty() && !std::ranges::equal(replaced, cdx)) {
    value["previous"] = {{"hash", fo4::io::sha256_hex(replaced)}, {"masters", replaced_masters}};
  }
  auto& entry = document_["cdx"];
  if (entry == value) return;
  entry = std::move(value);
  dirty_ = true;
}

std::vector<std::byte> GeneratedTomeLedger::pending_bytes() const {
  if (!dirty_) return {};
  const auto text = document_.dump(2, ' ', false, nlohmann::json::error_handler_t::replace);
  const auto* first = reinterpret_cast<const std::byte*>(text.data());
  return {first, first + text.size()};
}

std::optional<std::string> stage_generated_tomes(FileTransaction& files, GeneratedTomeLedger& ledger,
                                                 const std::filesystem::path& tome_path,
                                                 const std::optional<std::filesystem::path>& data_target,
                                                 const std::vector<std::byte>& bytes, TomeOrigin origin) {
  if (ledger.problem()) return ledger.problem();
  std::vector<std::byte> tome_seen;
  std::vector<std::byte> target_seen;
  if (const auto refused = guard_tome_write(tome_path, bytes, ledger, origin, tome_seen)) return refused;
  if (data_target && !bytes.empty()) {
    if (const auto refused = guard_tome_write(*data_target, bytes, ledger, origin, target_seen)) return refused;
  }
  if (auto pending = ledger.pending_bytes(); !pending.empty()) {
    files.write_record(ledger.path(), std::move(pending));
    files.expect_before(ledger.path(), ledger.read_bytes());
  }
  if (bytes.empty()) {
    files.remove(tome_path);
    files.expect_before(tome_path, std::move(tome_seen));
    return std::nullopt;
  }
  files.write(tome_path, bytes);
  files.expect_before(tome_path, std::move(tome_seen));
  if (data_target) {
    files.write(*data_target, bytes);
    files.expect_before(*data_target, std::move(target_seen));
  }
  return std::nullopt;
}

}  // namespace fo4::previs

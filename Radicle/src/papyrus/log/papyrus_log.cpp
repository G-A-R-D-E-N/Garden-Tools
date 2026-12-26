#include "fo4/papyrus/papyrus_log.hpp"

#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <utility>
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include <chrono>
#include <exception>

// --- Merged from log/papyrus_log.cpp ---
namespace fo4::papyrus::log {

namespace {

constexpr std::size_t k_max_line = 8192;
constexpr std::size_t k_max_message = 1024;
constexpr std::size_t k_max_text = 256;
constexpr std::size_t k_max_group_scripts = 32;

constexpr std::array<CategoryInfo, 7> k_categories{{
    {Category::none_call, "none_call", "Function called on a None object",
     "A script called a function on a variable or property that holds nothing. Usually a property that was never filled in "
     "the Creation Kit, an empty alias, or a reference that was deleted or is not loaded yet."},
    {Category::missing_script, "missing_script", "Script could not be opened",
     "A form refers to a script the game cannot open. The compiled .pex is not in Data/Scripts or in any loaded BA2, or "
     "the mod that owns it is not installed."},
    {Category::missing_property, "missing_property", "Saved property no longer exists",
     "A script instance holds a property that the current compiled script no longer declares. The script was changed or "
     "replaced after the property was saved, and the stale value is dropped."},
    {Category::bind_failed, "bind_failed", "Script could not be attached",
     "A script could not be attached to its form, often because the script extends a different type than the form it is "
     "attached to."},
    {Category::vm_suspended, "vm_suspended", "Papyrus VM suspended or freezing",
     "The Papyrus VM suspended or froze script work. Look at the stack dumps and the scripts that appear most often."},
    {Category::stack_dump, "stack_dump", "Stack dump",
     "The VM wrote out its running stacks. The scripts that appear in many frames are the ones keeping it busy."},
    {Category::other, "other", "Other",
     "This line is not one of the recognised kinds, so it is shown as written."},
}};

constexpr bool table_in_enum_order() {
  for (std::size_t i = 0; i < k_categories.size(); ++i) {
    if (static_cast<std::size_t>(k_categories[i].id) != i) return false;
  }
  return true;
}
static_assert(table_in_enum_order());

bool is_digit(char ch) { return ch >= '0' && ch <= '9'; }

bool is_hex(char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; }

std::uint32_t hex_value(char ch) {
  if (is_digit(ch)) return static_cast<std::uint32_t>(ch - '0');
  return static_cast<std::uint32_t>(std::tolower(static_cast<unsigned char>(ch)) - 'a' + 10);
}

char lower(char ch) { return static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); }

std::string lower_text(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), lower);
  return out;
}

bool starts_with_ci(std::string_view text, std::string_view prefix) {
  if (text.size() < prefix.size()) return false;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (lower(text[i]) != lower(prefix[i])) return false;
  }
  return true;
}

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

std::string clip(std::string_view text, std::size_t limit) {
  if (text.size() <= limit) return std::string(text);
  auto end = limit;
  while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0u) == 0x80u) --end;
  return std::string(text.substr(0, end));
}

struct Stamp {
  std::size_t length{0};
  std::string_view text;
};

Stamp match_timestamp(std::string_view line) {
  std::size_t at = 0;
  const auto digits = [&](std::size_t least, std::size_t most) {
    std::size_t seen = 0;
    while (at < line.size() && is_digit(line[at]) && seen < most) {
      ++at;
      ++seen;
    }
    return seen >= least;
  };
  const auto literal = [&](char ch) {
    if (at < line.size() && line[at] == ch) {
      ++at;
      return true;
    }
    return false;
  };
  if (!literal('[')) return {};
  const auto begin = at;
  if (!digits(1, 2) || !literal('/') || !digits(1, 2) || !literal('/') || !digits(4, 4)) return {};
  if (!literal(' ') || !literal('-') || !literal(' ')) return {};
  if (!digits(1, 2) || !literal(':') || !digits(2, 2) || !literal(':') || !digits(2, 2)) return {};
  if (at + 1 < line.size() && (lower(line[at]) == 'a' || lower(line[at]) == 'p') && lower(line[at + 1]) == 'm') at += 2;
  const auto end = at;
  if (!literal(']')) return {};
  const auto text = line.substr(begin, end - begin);
  if (at < line.size() && line[at] == ' ') ++at;
  return {at, text};
}

template <class Fn>
void for_each_form_id(std::string_view text, Fn&& fn) {
  for (std::size_t i = 0; i + 10 <= text.size(); ++i) {
    if (text[i] != '(' || text[i + 9] != ')') continue;
    std::uint32_t value = 0;
    bool ok = true;
    for (std::size_t j = 1; j <= 8; ++j) {
      if (!is_hex(text[i + j])) {
        ok = false;
        break;
      }
      value = (value << 4u) | hex_value(text[i + j]);
    }
    if (!ok) continue;
    fn(i, value);
    i += 9;
  }
}

std::string mask_form_ids(std::string_view text) {
  std::string out(text);
  for_each_form_id(text, [&](std::size_t at, std::uint32_t) { out.replace(at + 1, 8, "########"); });
  return out;
}

bool script_char(char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_' || ch == ':'; }

std::string_view script_token(std::string_view text, std::size_t at) {
  while (at < text.size() && text[at] == ' ') ++at;
  auto end = at;
  while (end < text.size() && script_char(text[end])) ++end;
  return text.substr(at, end - at);
}

void collect_bracket_scripts(std::string_view text, std::vector<std::string>& scripts) {
  for (auto open = text.find('['); open != std::string_view::npos; open = text.find('[', open + 1)) {
    const auto token = script_token(text, open + 1);
    if (token.empty() || token.size() > k_max_text) continue;
    const auto after = open + 1 + token.size();
    if (after + 1 < text.size() && text[after] == ' ' && text[after + 1] == '<') scripts.emplace_back(token);
  }
}

template <class T>
void add_unique(std::vector<T>& list, const T& value, std::size_t limit) {
  if (list.size() >= limit) return;
  if (std::ranges::find(list, value) == list.end()) list.push_back(value);
}

std::string descriptor_script(std::string_view descriptor) {
  std::vector<std::string> found;
  const std::string wrapped = "[" + std::string(descriptor) + "]";
  collect_bracket_scripts(wrapped, found);
  return found.empty() ? std::string() : found.front();
}

std::optional<Frame> parse_frame(std::string_view raw) {
  const auto line = trim(raw);
  if (line.empty()) return std::nullopt;
  Frame frame;
  std::string_view rest = line;
  if (line.front() == '[') {
    const auto close = line.find("].");
    if (close == std::string_view::npos) return std::nullopt;
    const auto descriptor = trim(line.substr(1, close - 1));
    frame.descriptor = clip(descriptor, k_max_text);
    for_each_form_id(descriptor, [&](std::size_t, std::uint32_t value) { frame.form_id = value; });
    rest = line.substr(close + 2);
  }
  const auto dash = rest.find(" - ");
  if (dash == std::string_view::npos) return std::nullopt;
  auto call = trim(rest.substr(0, dash));
  const auto paren = call.find('(');
  if (paren == std::string_view::npos) return std::nullopt;
  call = trim(call.substr(0, paren));
  const auto dot = call.rfind('.');
  if (dot == std::string_view::npos) {
    frame.script = descriptor_script(frame.descriptor);
    frame.function = std::string(call);
  } else {
    frame.script = std::string(call.substr(0, dot));
    frame.function = std::string(call.substr(dot + 1));
  }
  if (frame.script.empty() || frame.function.empty() || frame.script.size() > k_max_text ||
      frame.function.size() > k_max_text) {
    return std::nullopt;
  }
  const auto tail = rest.substr(dash + 3);
  const auto open = tail.find('"');
  if (open == std::string_view::npos) return std::nullopt;
  const auto close = tail.find('"', open + 1);
  if (close == std::string_view::npos) return std::nullopt;
  frame.source_file = clip(tail.substr(open + 1, close - open - 1), k_max_text);
  const auto marker = tail.find("Line ", close);
  if (marker != std::string_view::npos) {
    std::uint32_t value = 0;
    for (auto at = marker + 5; at < tail.size() && is_digit(tail[at]) && value < 100000000u; ++at) {
      value = value * 10u + static_cast<std::uint32_t>(tail[at] - '0');
    }
    frame.line = value;
  }
  return frame;
}

Category classify(std::string_view lowered) {
  const auto has = [&](std::string_view needle) { return lowered.find(needle) != std::string_view::npos; };
  if (has("on a none object")) return Category::none_call;
  if (has("cannot open store for class")) return Category::missing_script;
  if (has("no longer contains that property")) return Category::missing_property;
  if (has("unable to bind script")) return Category::bind_failed;
  if (has("suspended stack count") || has("vm is freezing") || has("vm is frozen")) return Category::vm_suspended;
  if (starts_with_ci(lowered, "dumping stack")) return Category::stack_dump;
  return Category::other;
}

void collect_message_scripts(std::string_view message, std::string_view lowered, Category category,
                             std::vector<std::string>& scripts) {
  collect_bracket_scripts(message, scripts);
  const auto after = [&](std::string_view phrase) {
    const auto at = lowered.find(phrase);
    return at == std::string_view::npos ? std::string_view() : script_token(message, at + phrase.size());
  };
  std::string_view token;
  if (category == Category::missing_property) token = after("on script ");
  if (category == Category::bind_failed) token = after("bind script ");
  if (category == Category::missing_script) {
    const auto open = message.find('"');
    const auto close = open == std::string_view::npos ? open : message.find('"', open + 1);
    if (close != std::string_view::npos) token = script_token(message.substr(open + 1, close - open - 1), 0);
  }
  if (!token.empty() && token.size() <= k_max_text) scripts.emplace_back(token);
}

struct Pending {
  bool active{false};
  Level level{Level::info};
  Category category{Category::other};
  std::string message;
  std::size_t line{0};
  std::string time;
  std::vector<Frame> frames;
  std::vector<std::string> scripts;
  std::vector<std::uint32_t> form_ids;
};

struct Builder {
  ParsedLog out;
  std::unordered_map<std::string, std::size_t> index;
  Pending pending;

  void flush() {
    if (!pending.active) return;
    auto& p = pending;
    p.active = false;
    if (p.level == Level::error) ++out.errors;
    if (p.level == Level::warning) ++out.warnings;
    if (p.level == Level::info) ++out.info;
    if (p.level == Level::info && p.category == Category::other) return;

    for (const auto& frame : p.frames) {
      if (frame.form_id) add_unique(p.form_ids, *frame.form_id, k_max_group_refs);
      add_unique(p.scripts, frame.script, k_max_group_scripts);
    }
    std::string key;
    key.push_back(static_cast<char>('0' + static_cast<int>(p.level)));
    key.push_back(static_cast<char>('0' + static_cast<int>(p.category)));
    key.push_back('|');
    if (p.category != Category::stack_dump) key += mask_form_ids(p.message);
    key.push_back('|');
    if (!p.frames.empty()) {
      key += p.frames.front().script + "." + p.frames.front().function + ":" + std::to_string(p.frames.front().line);
    }

    auto found = index.find(key);
    if (found == index.end()) {
      if (out.groups.size() >= k_max_groups) {
        ++out.dropped_events;
        return;
      }
      found = index.emplace(std::move(key), out.groups.size()).first;
      Group group;
      group.level = p.level;
      group.category = p.category;
      group.message = std::move(p.message);
      group.first_line = p.line;
      group.first_time = p.time;
      group.stack = std::move(p.frames);
      out.groups.push_back(std::move(group));
    }
    auto& group = out.groups[found->second];
    ++group.count;
    group.last_line = p.line;
    group.last_time = std::move(p.time);
    for (auto& script : p.scripts) add_unique(group.scripts, script, k_max_group_scripts);
    for (const auto value : p.form_ids) add_unique(group.form_ids, value, k_max_group_refs);
  }

  void begin(std::string_view body, std::string_view time, std::size_t line) {
    flush();
    pending = Pending{};
    pending.active = true;
    pending.line = line;
    pending.time = std::string(time);
    auto message = trim(body);
    if (starts_with_ci(message, "error:")) {
      pending.level = Level::error;
      message = trim(message.substr(6));
    } else if (starts_with_ci(message, "warning:")) {
      pending.level = Level::warning;
      message = trim(message.substr(8));
    }
    const auto lowered = lower_text(message);
    pending.category = classify(lowered);
    pending.message = clip(message, k_max_message);
    collect_message_scripts(message, lowered, pending.category, pending.scripts);
    for_each_form_id(message, [&](std::size_t, std::uint32_t value) {
      add_unique(pending.form_ids, value, k_max_group_refs);
    });
  }

  void continuation(std::string_view line) {
    if (!pending.active) return;
    if (auto frame = parse_frame(line)) {
      if (pending.frames.size() < k_max_frames) pending.frames.push_back(std::move(*frame));
      return;
    }
    collect_bracket_scripts(line, pending.scripts);
    for_each_form_id(line, [&](std::size_t, std::uint32_t value) {
      add_unique(pending.form_ids, value, k_max_group_refs);
    });
  }
};

}  // namespace

std::span<const CategoryInfo> categories() { return k_categories; }

const CategoryInfo& category_info(Category id) {
  const auto at = static_cast<std::size_t>(id);
  return k_categories[at < k_categories.size() ? at : k_categories.size() - 1];
}

ParsedLog parse_papyrus_log(std::string_view raw) {
  const auto utf8 = text::bytes_to_utf8(raw);
  Builder builder;
  std::size_t line_number = 0;
  for (std::size_t start = 0; start < utf8.size();) {
    auto end = utf8.find('\n', start);
    if (end == std::string::npos) end = utf8.size();
    std::string_view line(utf8.data() + start, end - start);
    start = end + 1;
    ++line_number;
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    if (line.size() > k_max_line) line = line.substr(0, k_max_line);

    const auto stamp = match_timestamp(line);
    if (stamp.length > 0) {
      builder.begin(line.substr(stamp.length), stamp.text, line_number);
    } else if (starts_with_ci(line, "error:") || starts_with_ci(line, "warning:")) {
      builder.begin(line, {}, line_number);
    } else {
      builder.continuation(line);
    }
  }
  builder.flush();
  builder.out.lines = line_number;

  std::ranges::stable_sort(builder.out.groups, [](const Group& a, const Group& b) {
    if (a.level != b.level) return a.level > b.level;
    if (a.count != b.count) return a.count > b.count;
    return a.first_line < b.first_line;
  });
  return std::move(builder.out);
}

LogText read_papyrus_log_text(const std::filesystem::path& path, std::uint64_t max_bytes) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) throw std::runtime_error("cannot read the Papyrus log: " + ec.message());
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open the Papyrus log");
  LogText result;
  auto skip = std::uint64_t{0};
  auto length = static_cast<std::uint64_t>(size);
  if (length > max_bytes) {
    skip = length - max_bytes;
    length = max_bytes;
    result.truncated = true;
  }
  in.seekg(static_cast<std::streamoff>(skip));
  result.text.resize(static_cast<std::size_t>(length));
  if (length > 0 && !in.read(result.text.data(), static_cast<std::streamsize>(length))) {
    throw std::runtime_error("cannot read the Papyrus log");
  }
  if (result.truncated) {
    const auto newline = result.text.find('\n');
    result.text.erase(0, newline == std::string::npos ? result.text.size() : newline + 1);
  }
  return result;
}

}  // namespace fo4::papyrus::log

// --- Merged from log/script_shadowing.cpp ---
namespace fo4::papyrus {

namespace {

namespace fs = std::filesystem;

std::string utf8(const fs::path& path) {
  const auto text = path.generic_u8string();
  return std::string(text.begin(), text.end());
}

std::int64_t modified_unix(const fs::path& path) {
  std::error_code ec;
  const auto stamp = fs::last_write_time(path, ec);
  if (ec) return 0;
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::clock_cast<std::chrono::system_clock>(stamp).time_since_epoch())
      .count();
}

std::optional<fs::path> find_scripts_directory(const fs::path& data_dir, std::string& error) {
  std::error_code ec;
  fs::directory_iterator it(data_dir, ec);
  for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
    std::error_code kind;
    if (it->is_directory(kind) && text::equals_folded(utf8(it->path().filename()), "scripts")) return it->path();
  }
  if (ec) error = "Cannot read the Data folder: " + ec.message();
  return std::nullopt;
}

}  // namespace

bool holds_no_script_archive(std::string_view archive_name) {
  constexpr std::array<std::string_view, 8> k_non_script_kinds{" - textures",  " - meshes",    " - sounds",
                                                               " - voices",    " - materials", " - shaders",
                                                               " - interface", " - animations"};
  const auto folded = text::fold(archive_name);
  return std::ranges::any_of(k_non_script_kinds,
                             [&](std::string_view kind) { return folded.find(kind) != std::string::npos; });
}

std::vector<fs::path> loaded_script_archives(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  std::vector<std::string> names{"Fallout4.esm"};
  for (const auto& plugin : plugin_names) {
    if (!text::equals_folded(plugin, "Fallout4.esm")) names.push_back(plugin);
  }
  std::vector<fs::path> archives;
  for (auto& path : archive::archive_load_order(data_dir, {}, names)) {
    if (!holds_no_script_archive(utf8(path.filename()))) archives.push_back(std::move(path));
  }
  return archives;
}

archive::AssetOpenResult open_script_assets(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  std::vector<fs::path> roots;
  if (!data_dir.empty()) roots.push_back(data_dir);
  const auto archives = loaded_script_archives(data_dir, plugin_names);
  return archive::AssetResolver::open_roots(roots, archives, archive::ArchiveFailurePolicy::skip);
}

ScriptShadowReport find_loose_script_shadows(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  ScriptShadowReport report;
  const auto scripts_dir = find_scripts_directory(data_dir, report.scan_error);
  if (!scripts_dir) return report;
  report.scripts_folder_found = true;

  const auto opened = open_script_assets(data_dir, plugin_names);
  const auto& assets = opened.resolver;
  report.archives_checked = assets.archives().size();
  for (const auto& failure : opened.failures) report.unreadable_archives.push_back(utf8(failure.path.filename()));

  std::error_code walk_error;
  for (fs::recursive_directory_iterator it(*scripts_dir, fs::directory_options::none, walk_error), end;
       !walk_error && it != end; it.increment(walk_error)) {
    std::error_code file_error;
    const bool regular = it->is_regular_file(file_error);
    if (file_error && report.scan_error.empty()) report.scan_error = "Cannot read a file in Data/Scripts: " + file_error.message();
    if (!regular || !text::equals_folded(utf8(it->path().extension()), ".pex")) continue;
    ++report.loose_scripts;

    std::string key;
    try {
      key = archive::normalize_asset_path(utf8(it->path().lexically_relative(data_dir)));
    } catch (const std::exception&) {
      continue;
    }

    ScriptShadow shadow;
    std::vector<archive::AssetLocation> locations;
    for (std::size_t i = assets.archives().size(); i-- > 0;) {
      const auto& reader = assets.archives()[i];
      const auto entry = reader.find(key);
      if (!entry) continue;
      shadow.archive_copies.push_back(
          {utf8(reader.path().filename()), reader.entries()[*entry].unpacked_size(), modified_unix(reader.path())});
      locations.push_back({archive::AssetOrigin::archive, {}, i, *entry});
    }
    if (shadow.archive_copies.empty()) continue;

    auto name = utf8(it->path().lexically_relative(*scripts_dir).replace_extension());
    std::ranges::replace(name, '/', ':');
    shadow.script = std::move(name);
    shadow.loose_file = utf8(it->path().lexically_relative(data_dir));
    std::error_code size_error;
    shadow.loose_size = static_cast<std::uint64_t>(fs::file_size(it->path(), size_error));
    shadow.loose_modified_unix = modified_unix(it->path());

    if (shadow.loose_size != shadow.archive_copies.front().size) {
      shadow.identical = false;
    } else if (shadow.loose_size <= k_shadow_compare_limit) {
      try {
        const auto loose = assets.read({archive::AssetOrigin::loose, it->path(), 0, 0});
        shadow.identical = loose == assets.read(locations.front());
      } catch (const std::exception&) {
        shadow.identical.reset();
      }
    }
    report.shadows.push_back(std::move(shadow));
  }

  if (walk_error && report.scan_error.empty()) report.scan_error = "Stopped reading Data/Scripts: " + walk_error.message();

  std::ranges::sort(report.shadows, [](const ScriptShadow& a, const ScriptShadow& b) {
    return text::compare_folded(a.script, b.script) < 0;
  });
  return report;
}

}  // namespace fo4::papyrus

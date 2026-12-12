#include "fo4/checks/modgroups.hpp"

#include "fo4/core/hash.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <utility>

namespace fo4 {
namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string_view trim(std::string_view value) {
  while (!value.empty() && is_space(value.front())) value.remove_prefix(1);
  while (!value.empty() && is_space(value.back())) value.remove_suffix(1);
  return value;
}

char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same_name(std::string_view left, std::string_view right) {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin(),
                    [](char a, char b) { return fold(a) == fold(b); });
}

std::optional<std::uint32_t> parse_crc(std::string_view token) {
  token = trim(token);
  if (!token.empty() && token.front() == '$') token.remove_prefix(1);
  if (token.empty() || token.size() > 8) return std::nullopt;
  std::uint32_t value = 0;
  for (const char c : token) {
    std::uint32_t digit = 0;
    if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
    else return std::nullopt;
    value = (value << 4) | digit;
  }
  return value;
}

std::optional<ModGroupItem> parse_item(std::string_view line) {
  line = trim(line);
  if (line.empty() || line.front() == ';') return std::nullopt;
  ModGroupItem item;
  std::size_t at = 0;
  for (; at < line.size(); ++at) {
    const char c = line[at];
    if (c == ' ') continue;
    bool known = true;
    switch (c) {
      case '+': item.optional = true; break;
      case '-': item.target = false; item.source = false; break;
      case '!': item.forbidden = true; item.target = false; item.source = false; break;
      case '@': item.source = false; break;
      case '#': item.target = false; break;
      case '}': item.ignore_order = true; break;
      case '{': item.ignore_order_in_block = true; break;
      default: known = false; break;
    }
    if (!known) break;
  }
  line = trim(line.substr(at));
  if (line.empty()) return std::nullopt;

  const auto colon = line.find(':');
  const auto name = trim(line.substr(0, colon));
  if (name.empty()) return std::nullopt;
  item.filename = std::string(name);
  if (colon == std::string_view::npos) return item;

  auto rest = line.substr(colon + 1);
  if (rest.find(':') != std::string_view::npos) return std::nullopt;
  while (!rest.empty()) {
    const auto comma = rest.find(',');
    const auto token = trim(rest.substr(0, comma));
    if (!token.empty()) {
      if (const auto crc = parse_crc(token)) item.crc32s.push_back(*crc);
    }
    if (comma == std::string_view::npos) break;
    rest.remove_prefix(comma + 1);
  }
  if (item.crc32s.empty()) item.crc32s.push_back(0xFFFFFFFFu);
  return item;
}

std::string format_item(const ModGroupItem& item) {
  std::string out;
  if (item.ignore_order) out += '}';
  else if (item.ignore_order_in_block) out += '{';
  if (item.forbidden) out += '!';
  else if (item.optional) out += '+';
  if (!item.forbidden && item.target && !item.source) out += '@';
  if (!item.forbidden && !item.target) out += item.source ? '#' : '-';
  out += item.filename;
  if (!item.crc32s.empty()) {
    out += ':';
    for (std::size_t index = 0; index < item.crc32s.size(); ++index) {
      if (index != 0) out += ',';
      std::array<char, 9> digits{};
      std::snprintf(digits.data(), digits.size(), "%08X", static_cast<unsigned>(item.crc32s[index]));
      out += digits.data();
    }
  }
  return out;
}

const ModGroupModule* find_module(std::span<const ModGroupModule> modules, std::string_view name) {
  for (const auto& module : modules) {
    if (same_name(module.key.filename(), name)) return &module;
  }
  return nullptr;
}

bool lists_crc(const std::vector<std::uint32_t>& crcs, std::uint32_t crc) {
  return std::find(crcs.begin(), crcs.end(), crc) != crcs.end();
}

struct ItemState {
  const ModGroupModule* module{nullptr};
  bool has_file{false};
  bool valid{false};
};

ItemState evaluate_item(const ModGroupItem& item,
                        std::span<const ModGroupModule> modules,
                        std::vector<ModGroupMessage>* messages) {
  ItemState state;
  const auto* module = find_module(modules, item.filename);
  const char* kind = item.forbidden ? "Forbidden" : item.optional ? "Optional" : "Required";
  if (module != nullptr) {
    if (item.crc32s.empty() || lists_crc(item.crc32s, module->crc32)) {
      state.module = module;
      state.has_file = true;
    } else if (messages != nullptr) {
      const auto level = item.forbidden ? ModGroupMessageLevel::hint
                         : item.optional ? ModGroupMessageLevel::warning
                                         : ModGroupMessageLevel::error;
      messages->push_back({level, std::string(kind) + " module \"" + item.filename +
                                      "\" is present, but will be ignored as it doesn't match any of the specified CRC32s"});
    }
  }
  if (state.has_file && item.forbidden) {
    if (messages != nullptr) {
      messages->push_back({ModGroupMessageLevel::error,
                           "Forbidden module \"" + item.filename + "\" is present"});
    }
    return state;
  }
  state.valid = state.has_file || item.optional || item.forbidden;
  if (!state.valid && module == nullptr && messages != nullptr) {
    messages->push_back({ModGroupMessageLevel::error,
                         "Required module \"" + item.filename + "\" is not loaded"});
  }
  return state;
}

}  // namespace

std::string_view mod_group_level_name(ModGroupMessageLevel level) noexcept {
  switch (level) {
    case ModGroupMessageLevel::hint: return "hint";
    case ModGroupMessageLevel::warning: return "warning";
    case ModGroupMessageLevel::error: return "error";
  }
  return "hint";
}

std::vector<ModGroup> parse_mod_groups(std::string_view text) {
  std::vector<ModGroup> out;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto end = text.find('\n', position);
    auto line = text.substr(position, end == std::string_view::npos ? std::string_view::npos : end - position);
    position = end == std::string_view::npos ? text.size() + 1 : end + 1;
    line = trim(line);
    if (line.empty()) continue;
    if (line.front() == '[') {
      const auto close = line.rfind(']');
      if (close != std::string_view::npos && close > 0) {
        ModGroup group;
        group.name = std::string(trim(line.substr(1, close - 1)));
        out.push_back(std::move(group));
        continue;
      }
    }
    if (out.empty()) continue;
    if (auto item = parse_item(line)) out.back().items.push_back(std::move(*item));
  }
  return out;
}

std::string format_mod_group(const ModGroup& group) {
  std::string out = "[" + group.name + "]\n";
  for (const auto& item : group.items) {
    out += format_item(item);
    out += '\n';
  }
  return out;
}

std::string format_mod_groups(std::span<const ModGroup> groups) {
  std::string out;
  for (std::size_t index = 0; index < groups.size(); ++index) {
    if (index != 0) out += '\n';
    out += format_mod_group(groups[index]);
  }
  return out;
}

ModGroupStatus check_mod_group(const ModGroup& group, std::span<const ModGroupModule> modules) {
  ModGroupStatus out;
  bool any_invalid = false;
  std::size_t source_count = 0;
  std::size_t target_count = 0;
  long long last_order = -1;
  std::size_t last_index = 0;
  long long block_order = -1;
  std::size_t block_index = 0;
  for (std::size_t index = 0; index < group.items.size(); ++index) {
    const auto& item = group.items[index];
    const auto state = evaluate_item(item, modules, &out.messages);
    if (!state.valid) {
      any_invalid = true;
      continue;
    }
    if (!state.has_file) continue;
    ++out.present;
    if (item.source) {
      if (target_count > 0) {
        ++source_count;
      } else if (index > 0) {
        out.messages.push_back({ModGroupMessageLevel::hint,
                                "\"" + item.filename + "\" is ignored as a source as it has no valid targets above it"});
      }
    }
    if (item.target) ++target_count;
    if (item.ignore_order) continue;

    const auto order = static_cast<long long>(state.module->load_order);
    if (item.ignore_order_in_block) {
      if (order > block_order) {
        block_order = order;
        block_index = index;
      }
    } else if (block_order >= 0) {
      if (block_order > last_order) {
        last_order = block_order;
        last_index = block_index;
      }
      block_order = -1;
    }
    if (last_order >= 0 && order < last_order) {
      any_invalid = true;
      out.messages.push_back({ModGroupMessageLevel::error,
                              "\"" + item.filename + "\" has a lower load order than \"" +
                                  group.items[last_index].filename + "\""});
    }
    if (!item.ignore_order_in_block) {
      last_order = order;
      last_index = index;
    }
  }
  if (source_count < 1) {
    out.messages.push_back({ModGroupMessageLevel::error, "No active sources"});
  }
  out.valid = !any_invalid && source_count > 0;
  return out;
}

std::vector<ModGroupHide> active_mod_group_hides(std::span<const ModGroup> groups,
                                                 std::span<const ModGroupModule> modules) {
  std::vector<ModGroupHide> out;
  for (const auto& group : groups) {
    if (!group.enabled || !check_mod_group(group, modules).valid) continue;
    std::vector<ItemState> states;
    states.reserve(group.items.size());
    for (const auto& item : group.items) states.push_back(evaluate_item(item, modules, nullptr));
    for (std::size_t index = 0; index < group.items.size(); ++index) {
      if (!group.items[index].source || !states[index].has_file) continue;
      const auto* source = states[index].module;
      for (std::size_t above = 0; above < index; ++above) {
        if (!group.items[above].target || !states[above].has_file) continue;
        const auto* target = states[above].module;
        if (target->load_order >= source->load_order) continue;
        const bool known = std::any_of(out.begin(), out.end(), [&](const ModGroupHide& hide) {
          return hide.source == source->key && hide.target == target->key;
        });
        if (!known) out.push_back(ModGroupHide{source->key, target->key});
      }
    }
  }
  return out;
}

bool update_mod_group_crcs(ModGroup& group,
                           std::span<const ModGroupModule> modules,
                           bool add,
                           bool update) {
  bool changed = false;
  for (auto& item : group.items) {
    if (item.forbidden) continue;
    const auto* module = find_module(modules, item.filename);
    if (module == nullptr) continue;
    const bool wanted = item.crc32s.empty() ? add : (update && !lists_crc(item.crc32s, module->crc32));
    if (!wanted) continue;
    item.crc32s.push_back(module->crc32);
    changed = true;
  }
  return changed;
}

std::uint32_t crc32_of(std::span<const std::byte> bytes) noexcept {
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const std::byte byte : bytes) crc = crc32_raw_step(crc, std::to_integer<std::uint8_t>(byte));
  return crc ^ 0xFFFFFFFFu;
}

std::vector<ModGroup> load_mod_groups_beside(std::span<const std::filesystem::path> plugin_paths) {
  std::vector<ModGroup> out;
  std::vector<std::filesystem::path> seen;
  for (auto path : plugin_paths) {
    path.replace_extension(".modgroups");
    if (std::find(seen.begin(), seen.end(), path) != seen.end()) continue;
    seen.push_back(path);
    std::ifstream stream(path, std::ios::binary);
    if (!stream) continue;
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    for (auto& group : parse_mod_groups(text)) {
      const bool known = std::any_of(out.begin(), out.end(), [&](const ModGroup& existing) {
        return same_name(existing.name, group.name);
      });
      if (!known) out.push_back(std::move(group));
    }
  }
  return out;
}

std::optional<std::uint32_t> file_crc32(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::nullopt;
  std::array<char, 1 << 16> buffer{};
  std::uint32_t crc = 0xFFFFFFFFu;
  while (stream) {
    stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = static_cast<std::size_t>(stream.gcount());
    for (std::size_t index = 0; index < count; ++index) {
      crc = crc32_raw_step(crc, static_cast<std::uint8_t>(buffer[index]));
    }
  }
  if (stream.bad()) return std::nullopt;
  return crc ^ 0xFFFFFFFFu;
}

}  // namespace fo4

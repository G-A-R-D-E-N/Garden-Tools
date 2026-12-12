#include "fo4/diagnostics/crash_log.hpp"

#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <exception>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace fo4::diagnostics {

namespace {

constexpr std::size_t k_max_line = 64u * 1024u;
constexpr std::size_t k_max_objects = 5000;
constexpr std::size_t k_max_modules = 4096;
constexpr std::size_t k_max_specs = 64;

enum class Section { header, system, call_stack, registers, stack, modules, f4se, plugins, other };

std::string_view trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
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

bool ends_with_ci(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && starts_with_ci(text.substr(text.size() - suffix.size()), suffix);
}

bool is_hex(char ch) { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; }

bool all_hex(std::string_view text) {
  return !text.empty() && std::ranges::all_of(text, is_hex);
}

std::optional<std::uint32_t> parse_form_id(std::string_view text) {
  text = trim(text);
  if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) text.remove_prefix(2);
  if (text.empty() || text.size() > 8 || !all_hex(text)) return std::nullopt;
  std::uint32_t value = 0;
  for (const char ch : text) {
    const auto digit = static_cast<std::uint32_t>(std::isdigit(static_cast<unsigned char>(ch)) ? ch - '0' : lower(ch) - 'a' + 10);
    value = (value << 4u) | digit;
  }
  return value;
}

std::string upper_text(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  return out;
}

std::string_view strip_quotes(std::string_view text) {
  text = trim(text);
  if (text.size() >= 2 && text.front() == '"' && text.back() == '"') text = text.substr(1, text.size() - 2);
  return text;
}

std::vector<std::string_view> split_words(std::string_view text) {
  std::vector<std::string_view> words;
  std::size_t start = 0;
  while (start < text.size()) {
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t')) ++start;
    std::size_t end = start;
    while (end < text.size() && text[end] != ' ' && text[end] != '\t') ++end;
    if (end > start) words.push_back(text.substr(start, end - start));
    start = end;
  }
  return words;
}

void split_module_offset(std::string_view token, std::string& module, std::string& offset) {
  const auto plus = token.rfind('+');
  if (plus != std::string_view::npos && plus > 0 && all_hex(token.substr(plus + 1))) {
    module = std::string(token.substr(0, plus));
    offset = std::string(token.substr(plus + 1));
    return;
  }
  module = std::string(token);
  offset.clear();
}

std::optional<Section> section_title(std::string_view line) {
  if (line.empty() || line.front() == ' ' || line.front() == '\t') return std::nullopt;
  const auto colon = line.find(':');
  if (colon == std::string_view::npos || colon == 0) return std::nullopt;
  const auto head = trim(line.substr(0, colon));
  if (head.size() < 3 || !trim(line.substr(colon + 1)).empty()) return std::nullopt;
  for (const char ch : head) {
    const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == ' ' || ch == '_' || ch == '-';
    if (!ok) return std::nullopt;
  }
  if (head == "PROBABLE CALL STACK") return Section::call_stack;
  if (head == "REGISTERS") return Section::registers;
  if (head == "STACK") return Section::stack;
  if (head == "MODULES") return Section::modules;
  if (head == "F4SE PLUGINS") return Section::f4se;
  if (head == "PLUGINS") return Section::plugins;
  if (head == "SYSTEM SPECS") return Section::system;
  return Section::other;
}

constexpr std::array<std::pair<std::string_view, std::string_view>, 4> k_loggers{{
    {"buffout 4 ng", "Buffout 4 NG"}, {"buffout 4", "Buffout 4"}, {"crash logger", "Crash Logger"}, {"crashlogger", "Crash Logger"}}};

struct Label {
  std::string key;
  std::string_view value;
};

std::optional<Label> label_row(std::string_view trimmed) {
  const auto colon = trimmed.find(':');
  if (colon == std::string_view::npos || colon == 0 || colon > 32) return std::nullopt;
  const auto key = trim(trimmed.substr(0, colon));
  if (key.empty()) return std::nullopt;
  for (const char ch : key) {
    const bool ok = std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == ' ' || ch == '_' || ch == '-' || ch == '#' ||
                    ch == '(' || ch == ')' || ch == '.';
    if (!ok) return std::nullopt;
  }
  return Label{lower_text(key), trim(trimmed.substr(colon + 1))};
}

std::size_t indent_width(std::string_view line) {
  std::size_t width = 0;
  for (const char ch : line) {
    if (ch == '\t') {
      width += 4;
    } else if (ch == ' ') {
      ++width;
    } else {
      break;
    }
  }
  return width;
}

bool is_register_name(std::string_view word) {
  if (word.size() < 2 || word.size() > 6 || std::isalpha(static_cast<unsigned char>(word.front())) == 0) return false;
  return std::ranges::all_of(word, [](char ch) { return std::isalnum(static_cast<unsigned char>(ch)) != 0; });
}

bool is_object_start(std::string_view trimmed) {
  const auto words = split_words(trimmed);
  if (words.size() < 2) return false;
  if (words[0].front() == '[') {
    for (std::size_t i = 0; i < words.size(); ++i) {
      if (words[i].back() == ']') return i + 1 < words.size() && starts_with_ci(words[i + 1], "0x");
    }
    return false;
  }
  return is_register_name(words[0]) && starts_with_ci(words[1], "0x");
}

constexpr std::array<std::string_view, 14> k_path_extensions{".nif",  ".dds", ".bgsm", ".bgem", ".hkx", ".pex", ".swf",
                                                             ".wav",  ".xwm", ".fuz",  ".lip",  ".btr", ".bto", ".kf"};

bool has_path_extension(std::string_view text) {
  return std::ranges::any_of(k_path_extensions, [&](std::string_view ext) { return ends_with_ci(text, ext); });
}

void add_unique(std::vector<std::string>& list, std::string_view value) {
  if (value.empty()) return;
  if (std::ranges::find(list, value) == list.end()) list.emplace_back(value);
}

std::string_view strip_trailing_punctuation(std::string_view token) {
  while (!token.empty() && std::string_view(")]},;:'\"").find(token.back()) != std::string_view::npos) token.remove_suffix(1);
  return token;
}

std::vector<std::string> find_paths(std::string_view line) {
  std::vector<std::string> found;
  std::string rest(line);
  std::size_t open = rest.find('"');
  while (open != std::string::npos) {
    const auto close = rest.find('"', open + 1);
    if (close == std::string::npos) break;
    const auto inside = trim(std::string_view(rest).substr(open + 1, close - open - 1));
    if (has_path_extension(inside)) add_unique(found, inside);
    for (auto i = open; i <= close; ++i) rest[i] = ' ';
    open = rest.find('"', close + 1);
  }
  for (const auto word : split_words(rest)) {
    const auto token = strip_trailing_punctuation(word);
    if (has_path_extension(token) && token.find("0x") != 0) add_unique(found, token);
  }
  return found;
}

std::optional<std::uint32_t> first_bare_form_id(std::string_view line) {
  for (std::size_t pos = line.find("0x"); pos != std::string_view::npos; pos = line.find("0x", pos + 2)) {
    if (pos > 0 && (std::isalnum(static_cast<unsigned char>(line[pos - 1])) != 0)) continue;
    std::size_t end = pos + 2;
    while (end < line.size() && is_hex(line[end])) ++end;
    if (end - (pos + 2) == 8) return parse_form_id(line.substr(pos, end - pos));
  }
  return std::nullopt;
}

std::string version_after(std::string_view text) {
  text = trim(text);
  if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) text.remove_prefix(1);
  const auto end = text.find_first_of(" \t");
  return std::string(text.substr(0, end));
}

bool interesting(const CrashLogObject& object) {
  return object.form_id || !object.name.empty() || !object.file.empty() || !object.flags.empty() || !object.paths.empty() ||
         !object.scripts.empty() || !object.modified_by.empty();
}

std::vector<std::string> split_plugin_list(std::string_view value) {
  std::vector<std::string> out;
  std::string rest(strip_quotes(value));
  for (std::size_t at = rest.find("->"); at != std::string::npos; at = rest.find("->", at)) rest.replace(at, 2, ",");
  std::size_t start = 0;
  while (start <= rest.size()) {
    auto end = rest.find_first_of(",;", start);
    if (end == std::string::npos) end = rest.size();
    add_unique(out, strip_quotes(trim(std::string_view(rest).substr(start, end - start))));
    start = end + 1;
  }
  return out;
}

void apply_detail(CrashLogObject& object, const std::optional<Label>& label, std::string_view trimmed) {
  if (label) {
    const auto value = strip_quotes(label->value);
    if (label->key == "name") {
      if (object.name.empty()) object.name = std::string(value);
    } else if (label->key == "file") {
      if (object.file.empty()) object.file = std::string(value);
    } else if (label->key == "flags") {
      if (object.flags.empty()) object.flags = std::string(value);
    } else if (label->key == "script" || label->key == "scriptname") {
      add_unique(object.scripts, value);
    } else if (label->key == "formid" || label->key == "form id" || label->key == "id") {
      if (!object.form_id_labelled) {
        if (const auto id = parse_form_id(value)) {
          object.form_id = id;
          object.form_id_labelled = true;
        }
      }
    } else if (label->key == "modified by") {
      for (auto& plugin : split_plugin_list(label->value)) add_unique(object.modified_by, plugin);
    }
  }
  for (auto& path : find_paths(trimmed)) {
    if (ends_with_ci(path, ".pex")) {
      auto stem = path.substr(0, path.size() - 4);
      if (const auto slash = stem.find_last_of("/\\"); slash != std::string::npos) stem.erase(0, slash + 1);
      add_unique(object.scripts, stem);
    } else {
      add_unique(object.paths, path);
    }
  }
}

void start_object(CrashLogObject& object, std::string_view trimmed) {
  const auto words = split_words(trimmed);
  if (!words.empty()) object.location = std::string(words[0]);
  if (words.size() > 1 && words[0].front() == '[' && words[0].back() != ']') object.location += " " + std::string(words[1]);
  const auto open = trimmed.rfind('(');
  const auto close = trimmed.rfind(')');
  if (open != std::string_view::npos && close != std::string_view::npos && close > open) {
    object.type_name = std::string(trim(trimmed.substr(open + 1, close - open - 1)));
  }
  if (const auto id = first_bare_form_id(trimmed)) object.form_id = id;
}

void parse_system_row(std::string_view trimmed, CrashLog& log) {
  const auto colon = trimmed.find(':');
  if (colon == std::string_view::npos || colon == 0) return;
  const auto label = trim(trimmed.substr(0, colon));
  const auto value = std::string(trim(trimmed.substr(colon + 1)));
  if (label.empty() || log.system.entries.size() >= k_max_specs) return;
  log.system.entries.push_back({std::string(label), value});
  const auto key = upper_text(label);
  if (key == "OS") {
    if (log.system.os.empty()) log.system.os = value;
  } else if (key == "CPU") {
    if (log.system.cpu.empty()) log.system.cpu = value;
  } else if (key.starts_with("GPU") && key.find("MEMORY") == std::string::npos) {
    log.system.gpus.push_back(value);
  } else if (key.find("MEMORY") != std::string::npos && !key.starts_with("GPU")) {
    if (log.system.memory.empty() || key.find("PHYSICAL") != std::string::npos) log.system.memory = value;
  }
}

bool has_separator(std::string_view text) { return text.find_first_of("/\\") != std::string_view::npos; }

std::string join_words(const std::vector<std::string_view>& words, std::size_t from, std::size_t to) {
  std::string out;
  for (std::size_t i = from; i < to && i < words.size(); ++i) {
    if (!out.empty()) out.push_back(' ');
    out.append(words[i]);
  }
  return out;
}

void parse_module_row(std::string_view trimmed, CrashLog& log) {
  if (log.modules.size() >= k_max_modules) return;
  const auto words = split_words(trimmed);
  std::size_t base_at = words.size();
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (starts_with_ci(words[i], "0x") && all_hex(words[i].substr(2))) {
      base_at = i;
      break;
    }
  }
  CrashLogModule module;
  const auto head = join_words(words, 0, base_at);
  if (head.empty()) return;
  if (base_at < words.size()) module.base = std::string(words[base_at]);
  if (has_separator(head)) {
    module.path = head;
  } else {
    module.name = head;
    for (std::size_t i = base_at + 1; i < words.size(); ++i) {
      if (has_separator(words[i])) {
        module.path = join_words(words, i, words.size());
        break;
      }
    }
  }
  if (module.name.empty()) {
    const auto slash = module.path.find_last_of("/\\");
    module.name = slash == std::string::npos ? module.path : module.path.substr(slash + 1);
  }
  if (!module.name.empty()) log.modules.push_back(std::move(module));
}

void parse_exception(std::string_view line, CrashLog& log) {
  const auto open = line.find('"');
  const auto close = open == std::string_view::npos ? std::string_view::npos : line.find('"', open + 1);
  if (open != std::string_view::npos && close != std::string_view::npos) {
    log.exception = std::string(line.substr(open + 1, close - open - 1));
  }
  const auto at = line.find(" at ", close == std::string_view::npos ? 0 : close);
  if (at == std::string_view::npos) return;
  const auto words = split_words(line.substr(at + 4));
  if (!words.empty()) log.crash_address = std::string(words[0]);
  if (words.size() > 1) split_module_offset(words[1], log.crash_module, log.crash_offset);
}

void parse_frame(std::string_view trimmed, CrashLog& log) {
  const auto close = trimmed.find(']');
  if (close == std::string_view::npos) return;
  const auto number = trim(trimmed.substr(1, close - 1));
  CrashLogFrame frame;
  if (number.empty() || !std::ranges::all_of(number, [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; }) ||
      number.size() > 9) {
    return;
  }
  frame.index = static_cast<std::size_t>(std::stoul(std::string(number)));
  frame.text = std::string(trim(trimmed.substr(close + 1)));
  const auto words = split_words(frame.text);
  std::size_t next = 0;
  if (!words.empty() && starts_with_ci(words[0], "0x")) {
    frame.address = std::string(words[0]);
    next = 1;
  }
  if (next < words.size() && words[next] != "->" && words[next].front() != '(') {
    const auto token = words[next];
    if (token.find('+') != std::string_view::npos || ends_with_ci(token, ".dll") || ends_with_ci(token, ".exe")) {
      split_module_offset(token, frame.module, frame.offset);
    }
  }
  log.call_stack.push_back(std::move(frame));
}

void parse_plugin_row(std::string_view trimmed, CrashLog& log) {
  if (trimmed.empty() || trimmed.front() != '[') return;
  const auto close = trimmed.find(']');
  if (close == std::string_view::npos) return;
  const auto inside = trim(trimmed.substr(1, close - 1));
  const auto name = trim(trimmed.substr(close + 1));
  if (name.empty()) return;
  CrashLogPlugin plugin;
  plugin.name = std::string(name);
  const auto colon = inside.find(':');
  if (colon != std::string_view::npos) {
    if (upper_text(trim(inside.substr(0, colon))) != "FE") return;
    const auto slot = trim(inside.substr(colon + 1));
    const auto value = parse_form_id(slot);
    if (!value || *value > 0xFFFu) return;
    plugin.light = true;
    plugin.index = *value;
    const auto hex = upper_text(slot);
    plugin.slot = "FE:" + std::string(hex.size() < 3 ? 3 - hex.size() : 0, '0') + hex;
  } else {
    const auto value = parse_form_id(inside);
    if (!value || *value > 0xFFu) return;
    plugin.index = *value;
    plugin.slot = upper_text(inside);
    if (plugin.slot.size() < 2) plugin.slot.insert(0, "0");
  }
  log.plugins.push_back(std::move(plugin));
}

void parse_f4se_row(std::string_view trimmed, CrashLog& log) {
  const auto words = split_words(trimmed);
  if (words.empty() || !ends_with_ci(words[0], ".dll")) return;
  CrashLogDll dll;
  dll.name = std::string(words[0]);
  if (words.size() > 1) dll.version = std::string(trim(trimmed.substr(static_cast<std::size_t>(words[1].data() - trimmed.data()))));
  log.f4se_plugins.push_back(std::move(dll));
}

}  // namespace

namespace {

struct ObjectBuilder {
  explicit ObjectBuilder(CrashLog& target) : log(target) {}

  CrashLog& log;
  std::optional<CrashLogObject> top;
  std::vector<CrashLogObject> children;
  std::size_t detail_indent{std::string::npos};
  std::string child_label;
  bool child_pending{false};
  bool cap_warned{false};

  void keep(CrashLogObject&& object) {
    if (!interesting(object)) return;
    if (log.objects.size() < k_max_objects) {
      log.objects.push_back(std::move(object));
    } else if (!cap_warned) {
      cap_warned = true;
      log.warnings.emplace_back("more than 5000 objects in the register and stack dump; the rest were ignored");
    }
  }

  void flush() {
    if (top) keep(std::move(*top));
    for (auto& child : children) keep(std::move(child));
    top.reset();
    children.clear();
    detail_indent = std::string::npos;
    child_label.clear();
    child_pending = false;
  }

  void begin(std::string_view section, std::size_t line_number) {
    flush();
    top.emplace();
    top->section = std::string(section);
    top->line = line_number;
  }

  void detail(std::string_view section, std::size_t line_number, std::size_t indent, std::string_view trimmed) {
    if (!top) begin(section, line_number);
    const auto label = label_row(trimmed);
    if (detail_indent == std::string::npos) detail_indent = indent;
    if (indent <= detail_indent) {
      child_pending = true;
      child_label = label && label->value.empty() ? std::string(trim(trimmed.substr(0, trimmed.find(':')))) : std::string();
      apply_detail(*top, label, trimmed);
      return;
    }
    if (children.empty() || child_pending) {
      CrashLogObject child;
      child.section = top->section;
      child.location = child_label.empty() ? top->location : top->location + " > " + child_label;
      child.line = line_number;
      children.push_back(std::move(child));
      child_pending = false;
    }
    apply_detail(children.back(), label, trimmed);
  }
};

CrashLog parse_crash_log_lines(std::string_view text) {
  CrashLog log;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);

  Section section = Section::header;
  ObjectBuilder objects(log);
  bool long_line_warned = false;

  std::size_t line_number = 0;
  std::size_t pos = 0;
  while (pos <= text.size()) {
    auto end = text.find('\n', pos);
    if (end == std::string_view::npos) end = text.size();
    auto raw = text.substr(pos, end - pos);
    pos = end + 1;
    ++line_number;
    if (raw.size() > k_max_line) {
      raw = raw.substr(0, k_max_line);
      if (!long_line_warned) {
        long_line_warned = true;
        log.warnings.emplace_back("a line longer than 64 KiB was cut short");
      }
    }
    const std::string decoded = text::bytes_to_utf8(raw);
    const std::string_view line = decoded;
    const auto trimmed = trim(line);
    if (trimmed.empty()) continue;

    if (const auto title = section_title(line)) {
      objects.flush();
      section = *title;
      continue;
    }

    if (log.exception.empty() && starts_with_ci(trimmed, "Unhandled exception")) {
      parse_exception(trimmed, log);
      continue;
    }
    if (!log.exception.empty() && log.access_detail.empty() && starts_with_ci(trimmed, "Tried to")) {
      log.access_detail = std::string(trimmed);
      continue;
    }

    switch (section) {
      case Section::header:
        if (log.game_version.empty() && (starts_with_ci(trimmed, "Fallout 4") || starts_with_ci(trimmed, "Fallout4"))) {
          const auto v = trimmed.find(" v");
          if (v != std::string_view::npos) log.game_version = version_after(trimmed.substr(v + 1));
        } else if (log.logger.empty()) {
          for (const auto& [prefix, display] : k_loggers) {
            if (!starts_with_ci(trimmed, prefix)) continue;
            log.logger = std::string(display);
            log.logger_version = version_after(trimmed.substr(prefix.size()));
            break;
          }
        }
        break;
      case Section::call_stack:
        if (trimmed.front() == '[') parse_frame(trimmed, log);
        break;
      case Section::plugins:
        parse_plugin_row(trimmed, log);
        break;
      case Section::f4se:
        parse_f4se_row(trimmed, log);
        break;
      case Section::system:
        parse_system_row(trimmed, log);
        break;
      case Section::modules:
        parse_module_row(trimmed, log);
        break;
      case Section::registers:
      case Section::stack: {
        const std::string_view name = section == Section::registers ? "REGISTERS" : "STACK";
        if (is_object_start(trimmed)) {
          objects.begin(name, line_number);
          start_object(*objects.top, trimmed);
          apply_detail(*objects.top, std::nullopt, trimmed);
        } else {
          objects.detail(name, line_number, indent_width(line), trimmed);
        }
        break;
      }
      case Section::other:
        break;
    }
  }
  objects.flush();

  log.recognized = !log.exception.empty() || !log.call_stack.empty() || !log.plugins.empty();
  if (!log.recognized) {
    log.warnings.emplace_back("no exception line, call stack or plugin list was found; this does not look like a Buffout 4 or Crash Logger log");
  } else {
    if (log.exception.empty()) log.warnings.emplace_back("no exception line was found");
    if (log.plugins.empty()) log.warnings.emplace_back("no PLUGINS list was found, so FormIDs cannot be mapped to plugins");
  }
  return log;
}

}  // namespace

CrashLog parse_crash_log(std::string_view text) {
  try {
    return parse_crash_log_lines(text);
  } catch (const std::exception& error) {
    CrashLog log;
    log.warnings.emplace_back(std::string("the log could not be read: ") + error.what());
    return log;
  }
}

std::string read_crash_log_text(const std::filesystem::path& path, std::size_t max_bytes) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) throw std::runtime_error("cannot read the crash log: " + ec.message());
  if (size > max_bytes) throw std::runtime_error("the crash log is larger than " + std::to_string(max_bytes) + " bytes");
  std::ifstream in(path, std::ios::binary);
  if (!in) throw std::runtime_error("cannot open the crash log");
  return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::optional<LogFormId> resolve_log_form_id(const CrashLog& log, std::uint32_t raw) {
  const auto top = static_cast<std::uint32_t>(raw >> 24u);
  if (raw == 0 || top == 0xFFu) return std::nullopt;
  const bool light = top == 0xFEu;
  const auto slot = light ? ((raw >> 12u) & 0xFFFu) : top;
  const auto it = std::ranges::find_if(log.plugins, [&](const CrashLogPlugin& plugin) {
    return plugin.light == light && plugin.index == slot;
  });
  if (it == log.plugins.end()) return std::nullopt;
  return LogFormId{it->name, light ? (raw & 0xFFFu) : (raw & 0xFFFFFFu), light};
}

}  // namespace fo4::diagnostics

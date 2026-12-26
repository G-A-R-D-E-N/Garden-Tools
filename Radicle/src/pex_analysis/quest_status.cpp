#include "fo4/pex_analysis/quest_status.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/pex/pex.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/quest/runtime.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/seq/seq.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

namespace fo4::quest {
namespace {

constexpr auto k_qust = Signature::from_string("QUST");
constexpr auto k_smqn = Signature::from_string("SMQN");
constexpr auto k_enam = Signature::from_string("ENAM");
constexpr auto k_vmad = Signature::from_string("VMAD");
constexpr unsigned k_minimum_fragment_version = 2;

struct Script {
  std::string name;
  std::string status;
  std::optional<pex::PexFile> pex;
};

bool same_text(const std::string& left, const std::string& right) {
  return pex::AsciiCaseEqual{}(left, right);
}

bool returns_nothing(const pex::PexInstruction& instruction) {
  if (instruction.mnemonic == "nop") return true;
  if (instruction.mnemonic != "return") return false;
  if (instruction.args.empty()) return true;
  const auto& value = instruction.args.front();
  return value.isNone() || (value.type == pex::PexValueType::Identifier && same_text(value.str, "::nonevar"));
}

bool empty_body(const pex::PexFunction& function) {
  return !function.isNative &&
         std::all_of(function.instructions.begin(), function.instructions.end(), returns_nothing);
}

const pex::PexFunction* find_function(const pex::PexFile& file, const std::string& name) {
  for (const auto& object : file.objects) {
    for (const auto& state : object.states) {
      for (const auto& function : state.functions) {
        if (same_text(function.name, name)) return &function;
      }
    }
  }
  return nullptr;
}

struct Inspection {
  const env::Environment& env;
  const archive::AssetResolver& assets;
  std::size_t plugin;
  std::set<FormKey> story_quests{};
  std::map<std::string, Script> scripts{};
  std::optional<std::set<std::uint32_t>> seq_entries{};
  nlohmann::json warnings = nlohmann::json::array();

  const Script& script(const std::string& raw) {
    auto relative = text::windows1252_to_utf8(raw);
    const auto name = relative;
    std::replace(relative.begin(), relative.end(), ':', '/');
    const auto [found, inserted] = scripts.try_emplace(relative, Script{name, "invalid", std::nullopt});
    Script& entry = found->second;
    if (!inserted) return entry;
    try {
      const auto location = assets.locate(archive::normalize_asset_path("Scripts/" + relative + ".pex"));
      if (!location) {
        entry.status = "missing";
        return entry;
      }
      entry.status = location->origin == archive::AssetOrigin::loose ? "loose" : "archive";
      const auto bytes = assets.read(*location);
      std::vector<std::uint8_t> copy(bytes.size());
      if (!bytes.empty()) std::memcpy(copy.data(), bytes.data(), bytes.size());
      entry.pex = pex::PexFile::fromBytes(copy);
    } catch (const std::exception& error) {
      entry.status = "unreadable";
      warnings.push_back("Script " + name + ": " + error.what());
    }
    return entry;
  }

  void collect_story_quests() {
    for (const auto* ref : env.winners_of(k_smqn)) {
      std::optional<Record> scratch;
      const Record& record = transient_view(*ref->record, scratch);
      if (record.header.flags.is_deleted()) continue;
      const auto& source = env.plugin(ref->plugin);
      const auto links =
          collect_record_form_links(record, plugin_form_id_context(source), plugin_type_lookup(source));
      for (const auto& link : links.links) story_quests.insert(link.key);
    }
  }

  const std::set<std::uint32_t>& listed_in_seq() {
    if (seq_entries) return *seq_entries;
    seq_entries.emplace();
    std::string stem(env.plugins()[plugin].key.filename());
    stem = stem.substr(0, stem.rfind('.'));
    try {
      const auto location = assets.locate(archive::normalize_asset_path("Seq/" + stem + ".seq"));
      if (!location) return *seq_entries;
      const auto bytes = assets.read(*location);
      std::vector<std::uint8_t> copy(bytes.size());
      if (!bytes.empty()) std::memcpy(copy.data(), bytes.data(), bytes.size());
      for (const auto entry : seq::SeqFile::fromBytes(copy).entries) seq_entries->insert(entry.value());
    } catch (const std::exception& error) {
      warnings.push_back("SEQ file for " + stem + " could not be read: " + error.what());
    }
    return *seq_entries;
  }

  // A quest an earlier plugin already starts with the game needs no SEQ entry here.
  bool started_earlier(const FormKey& key) const {
    const env::RecordRef* previous = nullptr;
    for (const auto& version : env.versions(key)) {
      if (version.plugin < plugin) previous = &version;
    }
    if (previous == nullptr) return false;
    std::optional<Record> scratch;
    return read_start_game_flag(transient_view(*previous->record, scratch)).enabled;
  }
};

struct QuestReport {
  nlohmann::json issues = nlohmann::json::array();
  nlohmann::json details = nlohmann::json::array();

  void add(const char* code, std::string message) {
    issues.push_back(code);
    details.push_back(std::move(message));
  }
};

void check_scripts(Inspection& inspection, const Record& record, QuestReport& report, nlohmann::json& row) {
  const auto* vmad = find_subrecord(record, k_vmad);
  if (vmad == nullptr) return;
  std::vector<std::string> names;
  std::set<std::string> listed;
  const auto use = [&](const std::string& name) {
    if (!name.empty() && listed.insert(name).second) names.push_back(name);
  };
  QuestVmadExtras extras;
  try {
    const auto attached = read_vmad_scripts(vmad->data);
    for (const auto& script : attached.scripts) use(script.name);
    if (attached.unsupported) {
      report.add("VMAD_UNREADABLE", "A script property could not be read, so later scripts were not checked");
    } else if (attached.trailing_bytes > 0 && attached.trailing_bytes <= vmad->data.size()) {
      const auto block = std::span<const std::byte>(vmad->data).subspan(vmad->data.size() - attached.trailing_bytes);
      const auto version = std::to_integer<unsigned>(block.front());
      if (version < k_minimum_fragment_version) {
        report.add("SCRIPT_FRAGMENTS_UNREAD",
                   "Fragment block version " + std::to_string(version) + " is below the 2 the game requires");
      }
      extras = read_quest_vmad_extras(block, attached.object_format);
      if (extras.unsupported) report.add("VMAD_UNREADABLE", extras.unsupported_reason);
    }
  } catch (const std::exception& error) {
    report.add("VMAD_UNREADABLE", error.what());
  }
  use(extras.script_name);
  for (const auto& fragment : extras.fragments) use(fragment.script);
  for (const auto& alias : extras.aliases) {
    for (const auto& script : alias.scripts) use(script.name);
  }

  for (const auto& name : names) {
    const auto& script = inspection.script(name);
    row["scripts"].push_back({{"name", script.name}, {"status", script.status}});
    if (script.status == "missing") {
      report.add("SCRIPT_MISSING", "No compiled script for " + script.name);
    } else if (!script.pex) {
      report.add("SCRIPT_UNREADABLE", "Compiled script could not be read: " + script.name);
    } else {
      for (const auto& object : script.pex->objects) {
        for (const auto& state : object.states) {
          for (const auto& function : state.functions) {
            if (!empty_body(function)) continue;
            const auto prefix = state.name.empty() ? script.name : script.name + "." + state.name;
            row["emptyFunctions"].push_back(prefix + "." + text::bytes_to_utf8(function.name));
          }
        }
      }
    }
  }

  for (const auto& fragment : extras.fragments) {
    const auto& name = fragment.script.empty() ? extras.script_name : fragment.script;
    const auto& script = inspection.script(name);
    const auto function_name = text::bytes_to_utf8(fragment.function);
    std::string status = "scriptUnavailable";
    if (script.pex) {
      const auto* function = find_function(*script.pex, fragment.function);
      status = function == nullptr ? "missingFunction" : empty_body(*function) ? "empty" : "ok";
    }
    const auto label = "Stage " + std::to_string(fragment.stage) + " fragment " + script.name + "." + function_name;
    if (status == "missingFunction") report.add("FRAGMENT_FUNCTION_MISSING", label + " is not in the compiled script");
    if (status == "empty") report.add("FRAGMENT_FUNCTION_EMPTY", label + " has an empty body");
    row["fragments"].push_back(
        {{"stage", fragment.stage}, {"script", script.name}, {"function", function_name}, {"status", status}});
  }
}

nlohmann::json inspect_quest(Inspection& inspection, const Record& record) {
  QuestReport report;
  const auto editor_id = text::bytes_to_utf8(editor_id_of(record).value_or(std::string{}));
  nlohmann::json row{{"formKey", record.form_key.to_string()}, {"editorId", editor_id},
                     {"scripts", nlohmann::json::array()},     {"fragments", nlohmann::json::array()},
                     {"emptyFunctions", nlohmann::json::array()}};

  const auto flag = read_start_game_flag(record);
  const bool known = flag.present && flag.size >= sizeof(std::uint16_t);
  const bool enabled = known && flag.enabled;
  row["startGameEnabled"] = known ? nlohmann::json(enabled) : nlohmann::json(nullptr);
  if (!known) report.add("QUEST_START_UNKNOWN", "DNAM is missing or too short to hold the start flags");

  std::string event;
  if (const auto* sub = find_subrecord(record, k_enam); sub != nullptr && sub->data.size() >= 4) {
    event.assign(reinterpret_cast<const char*>(sub->data.data()), 4);
  }
  row["event"] = text::bytes_to_utf8(event);
  const bool story_known = !inspection.story_quests.empty();
  const bool in_story = inspection.story_quests.contains(record.form_key);
  row["inStoryManager"] = story_known ? nlohmann::json(in_story) : nlohmann::json(nullptr);

  std::string start = "external";
  if (enabled) {
    start = "startGameEnabled";
  } else if (in_story) {
    start = event.empty() ? "storyManager" : "storyEvent";
  } else if (!event.empty()) {
    start = story_known ? "unwired" : "unknown";
    if (story_known) {
      report.add("EVENT_QUEST_NOT_IN_STORY_MANAGER",
                 "The quest names a story event but no story manager node holds it");
    }
  } else if (!known) {
    start = "unknown";
  }
  row["start"] = start;

  row["seq"] = "notNeeded";
  if (enabled && !inspection.started_earlier(record.form_key)) {
    const auto& source = inspection.env.plugin(inspection.plugin);
    try {
      const auto raw = encode_plugin_form_id(record.form_key, plugin_form_id_context(source)).value();
      const bool listed = inspection.listed_in_seq().contains(raw);
      row["seq"] = listed ? "listed" : "missing";
      if (!listed) report.add("SEQ_MISSING", "The plugin's SEQ file does not list this start-game-enabled quest");
    } catch (const FormIdError& error) {
      row["seq"] = "unknown";
      inspection.warnings.push_back(record.form_key.to_string() + ": " + error.what());
    }
  }

  check_scripts(inspection, record, report, row);
  row["issueCount"] = report.issues.size();
  row["issues"] = std::move(report.issues);
  row["details"] = std::move(report.details);
  return row;
}

}  // namespace

std::expected<nlohmann::json, QuestStatusFailure> quest_status(const env::Environment& env,
                                                               const archive::AssetResolver& assets,
                                                               const QuestStatusRequest& request) {
  Inspection inspection{env, assets, request.plugin};
  inspection.collect_story_quests();

  std::optional<FormKey> wanted;
  if (request.quest.find(':') != std::string::npos) {
    try {
      wanted = FormKey::parse(request.quest);
    } catch (const std::exception&) {
      return std::unexpected(QuestStatusFailure{"QuestNotFound", "Not a FormKey: " + request.quest});
    }
  }

  nlohmann::json rows = nlohmann::json::array();
  bool matched = request.quest.empty();
  for (const auto* original : collect_records(env.plugin(request.plugin))) {
    if (original->header.signature != k_qust || original->header.flags.is_deleted()) continue;
    if (wanted && original->form_key != *wanted) continue;
    std::optional<Record> scratch;
    const Record& record = transient_view(*original, scratch);
    if (!wanted && !request.quest.empty() &&
        !same_text(editor_id_of(record).value_or(std::string{}), request.quest)) {
      continue;
    }
    matched = true;
    if (record.undecodable || is_partial_form(record)) {
      inspection.warnings.push_back(record.form_key.to_string() +
                                    ": partial or undecodable record, so its start data was not checked");
      continue;
    }
    rows.push_back(inspect_quest(inspection, record));
  }
  const std::string name(env.plugins()[request.plugin].key.filename());
  if (!matched) {
    return std::unexpected(QuestStatusFailure{"QuestNotFound", name + " has no quest " + request.quest});
  }
  return nlohmann::json{{"plugin", name}, {"rows", std::move(rows)}, {"warnings", std::move(inspection.warnings)}};
}

}  // namespace fo4::quest

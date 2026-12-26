#include "fo4/c_api_vmad.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/papyrus/papyrus_log.hpp"
#include "fo4/papyrus/parser.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/schema/vmad.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <limits>
#include <sstream>

// --- c_api_papyrus_fragment.cpp ---
namespace {

using fo4::papyrus::Parser;
using fo4::papyrus::QuestFragmentAction;
using fo4::papyrus::QuestFragmentActionKind;
using fo4::papyrus::RecordFragmentKind;
using nlohmann::json;
using Source = std::optional<std::string>;

constexpr std::size_t kMaxSourceBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxReadBytes = 64u * 1024u * 1024u;
constexpr std::int64_t kMaxInt32 = std::numeric_limits<std::int32_t>::max();

[[noreturn]] void refuse(const std::string& message) { throw std::invalid_argument(message); }

bool sameName(std::string_view left, std::string_view right) {
  return std::ranges::equal(left, right, [](unsigned char a, unsigned char b) {
    return std::tolower(a) == std::tolower(b);
  });
}

struct Target {
  const fo4::FormKey& key;
  std::string script;
  Source source;
  std::string function{};
};

struct Bound {
  bool header{false};
  bool slot{false};
};

std::string textField(const json& request, const char* name) {
  const auto found = request.find(name);
  if (found == request.end() || !found->is_string()) refuse("invalid fragment arguments");
  return found->get<std::string>();
}

std::int64_t intField(const json& request, const char* name, std::int64_t low, std::int64_t high,
                      const std::string& outOfRange) {
  const auto found = request.find(name);
  if (found == request.end() || !found->is_number_integer()) refuse("invalid fragment arguments");
  const auto value = found->get<std::int64_t>();
  if (value < low || value > high) refuse(outOfRange);
  return value;
}

QuestFragmentAction parseCodeAction(const json& item) {
  for (const auto& entry : item.items()) {
    if (entry.key() != "kind" && entry.key() != "code" && entry.key() != "kmyQuest") {
      refuse("action field " + entry.key() + " is not allowed for code");
    }
  }
  if (!item.contains("code") || !item["code"].is_string()) refuse("code must be a string");
  QuestFragmentAction action;
  action.kind = QuestFragmentActionKind::Code;
  action.code = item["code"].get<std::string>();
  if (action.code.size() > fo4::papyrus::kMaxQuestFragmentCode) refuse("fragment code is too long");
  if (item.contains("kmyQuest")) {
    if (!item["kmyQuest"].is_string()) refuse("kmyQuest must be a string");
    auto type = item["kmyQuest"].get<std::string>();
    if (!type.empty()) action.kmyQuest = std::move(type);
  }
  return action;
}

void readFlag(const json& item, const char* name, std::optional<bool>& target) {
  if (!item.contains(name)) return;
  if (!item[name].is_boolean()) refuse(std::string(name) + " must be a boolean");
  target = item[name].get<bool>();
}

QuestFragmentAction parseAction(const json& item) {
  if (!item.is_object() || !item.contains("kind") || !item["kind"].is_string()) refuse("invalid action");
  const auto kind = item["kind"].get<std::string>();
  if (kind == "code") return parseCodeAction(item);
  QuestFragmentAction action;
  action.value = static_cast<std::uint16_t>(intField(item, "value", 0, 65535, "action value out of range"));
  std::vector<std::string_view> allowed{"kind", "value"};
  if (kind == "display") {
    action.kind = QuestFragmentActionKind::Display;
    allowed.insert(allowed.end(), {"visible", "force"});
  } else if (kind == "complete") {
    action.kind = QuestFragmentActionKind::Complete;
    allowed.push_back("completed");
  } else if (kind == "stage") {
    action.kind = QuestFragmentActionKind::SetStage;
  } else {
    refuse("unknown action kind");
  }
  for (const auto& entry : item.items()) {
    if (std::ranges::find(allowed, std::string_view(entry.key())) == allowed.end()) {
      refuse("action field " + entry.key() + " is not allowed for " + kind);
    }
  }
  if (action.kind == QuestFragmentActionKind::Display) {
    readFlag(item, "visible", action.visible);
    readFlag(item, "force", action.force);
  } else if (action.kind == QuestFragmentActionKind::Complete) {
    readFlag(item, "completed", action.completed);
  }
  return action;
}

std::vector<QuestFragmentAction> parseActions(const json& request) {
  const auto found = request.find("actions");
  if (found == request.end()) refuse("invalid fragment arguments");
  const auto list = found->is_string() ? json::parse(found->get<std::string>()) : *found;
  if (!list.is_array() || list.empty()) refuse("actions must be a nonempty array");
  std::vector<QuestFragmentAction> actions;
  for (const auto& item : list) actions.push_back(parseAction(item));
  return actions;
}

bool sourceHasFunction(const fo4::papyrus::Script& script, std::string_view name) {
  return std::ranges::count_if(script.functions, [&](const auto& fn) { return sameName(fn.name, name); }) == 1;
}

const fo4::Record& requireRecord(const fo4::Plugin& plugin, const fo4::FormKey& key, fo4::Signature signature,
                                 const char* noun) {
  const auto* record = fo4::find_record(plugin, key);
  if (!record || record->header.signature != signature) refuse(std::string(noun) + " not found");
  return *record;
}

const fo4::Subrecord* singleVmad(const fo4::Record& record, const char* noun) {
  const fo4::Subrecord* vmad = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != fo4::sig_vmad) continue;
    if (vmad) refuse(std::string("duplicate ") + noun + " VMAD");
    vmad = &sub;
  }
  return vmad;
}

fo4::VmadScripts readScripts(const fo4::Subrecord& vmad, const char* noun) {
  auto scripts = fo4::read_vmad_scripts(vmad.data);
  if (scripts.unsupported || scripts.stopped) refuse(std::string(noun) + " VMAD cannot be read");
  return scripts;
}

Bound inspectQuest(const fo4::Record& record, const Target& target, std::uint16_t stage, std::int32_t index) {
  Bound bound;
  const auto* vmad = singleVmad(record, "quest");
  if (!vmad) return bound;
  const auto scripts = readScripts(*vmad, "quest");
  if (!scripts.trailing_bytes) return bound;
  const auto extras = fo4::read_quest_vmad_extras(
      std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes), scripts.object_format);
  if (extras.unsupported || !extras.fully_consumed) refuse("unsupported quest extras");
  bound.header = !extras.script_name.empty();
  if (bound.header && !sameName(extras.script_name, target.script)) {
    refuse("quest fragment script differs from the requested script");
  }
  if (bound.header && !target.source) refuse("existing fragment source is unavailable");
  const auto parsed = Parser::parse(target.source.value_or(std::string()));
  for (const auto& binding : extras.fragments) {
    if (!sameName(binding.script, target.script) || !sourceHasFunction(parsed, binding.function)) {
      refuse("existing fragment source cannot be preserved");
    }
    if (binding.stage != stage || binding.stage_index != index) continue;
    if (bound.slot || !sameName(binding.function, target.function)) refuse("existing fragment binding is ambiguous");
    bound.slot = true;
  }
  return bound;
}

std::string questFunction(std::uint16_t stage, std::int32_t index) {
  std::ostringstream name;
  name << "Fragment_Stage_" << std::setfill('0') << std::setw(4) << stage << "_Item_" << std::setw(2) << index;
  return name.str();
}

std::string authorQuest(fo4::Plugin& plugin, Target& target, const json& request) {
  const auto stage = static_cast<std::uint16_t>(intField(request, "stage", 0, 65535, "stage or index out of range"));
  const auto index = static_cast<std::int32_t>(intField(request, "index", 0, kMaxInt32, "stage or index out of range"));
  const auto actions = parseActions(request);
  target.function = questFunction(stage, index);
  const auto& record = requireRecord(plugin, target.key, fo4::sig_qust, "quest");
  const auto bound = inspectQuest(record, target, stage, index);
  if (!bound.header && target.source) refuse("existing fragment files are not bound to this quest");
  const auto stages = fo4::forms::decode_quest_stages(plugin, target.key);
  if (std::ranges::none_of(stages.stages, [&](const auto& value) { return value.index == stage; })) {
    refuse("quest stage not found");
  }
  auto updated = fo4::papyrus::updateQuestFragmentSource(target.source.value_or(std::string()), target.script, stage,
                                                         static_cast<std::uint32_t>(index), actions);
  if (!updated) refuse(updated.error());
  const auto bind = [&] {
    if (!bound.header) {
      return fo4::bootstrap_quest_vmad_fragment(plugin, target.key, stage, index, target.script, target.function);
    }
    if (bound.slot) return fo4::set_quest_vmad_fragment(plugin, target.key, stage, index, target.script, target.function);
    return fo4::add_quest_vmad_fragment(plugin, target.key, stage, index, target.script, target.function);
  };
  const auto status = bind();
  if (status != fo4::VmadStructureMutationStatus::updated && status != fo4::VmadStructureMutationStatus::unchanged) {
    refuse("quest fragment binding could not be updated");
  }
  return std::move(*updated);
}

struct Noun {
  RecordFragmentKind kind;
  fo4::Signature signature;
  const char* record;
  const char* owner;
  const char* prefix;
  std::int64_t slots;
};

Noun nounFor(std::string_view kind) {
  using enum RecordFragmentKind;
  if (kind == "info") return {TopicInfo, fo4::sig_info, "topic info", "reply", "Info", 2};
  if (kind == "scene") return {Scene, fo4::sig_scen, "scene", "scene", "Scene", 2};
  if (kind == "package") return {Package, fo4::sig_pack, "package", "package", "Package", 3};
  if (kind == "terminal") return {Terminal, fo4::sig_term, "terminal", "terminal", "Terminal", 65536};
  if (kind == "perk") return {Perk, fo4::sig_perk, "perk", "perk", "Perk", 65536};
  refuse("unknown fragment kind");
}

struct Slot {
  std::uint32_t flag{0};
  std::optional<std::uint32_t> phase{};
};

struct Entry {
  std::string script;
  std::string function;
  bool atSlot{false};
};

struct Bindings {
  std::string script;
  std::vector<Entry> entries;
};

template <typename Extras>
void requireReadable(const Extras& read, const Noun& noun) {
  if (read.unsupported || !read.fully_consumed) refuse(std::string("unsupported ") + noun.record + " fragment data");
}

Bindings sceneBindings(std::span<const std::byte> extras, std::int16_t format, const Noun& noun, const Slot& slot) {
  const auto read = fo4::read_scene_vmad_extras(extras, format);
  requireReadable(read, noun);
  Bindings out{read.script.name, {}};
  if (read.on_begin) out.entries.push_back({read.on_begin->script, read.on_begin->function, !slot.phase && slot.flag == 0});
  if (read.on_end) out.entries.push_back({read.on_end->script, read.on_end->function, !slot.phase && slot.flag == 1});
  for (const auto& entry : read.phases) {
    out.entries.push_back({entry.script, entry.function,
                           slot.phase && entry.index == *slot.phase && std::uint32_t{entry.flag} == slot.flag + 1});
  }
  return out;
}

Bindings infoBindings(std::span<const std::byte> extras, std::int16_t format, const Noun& noun, const Slot& slot) {
  const auto read = fo4::read_info_vmad_extras(extras, format);
  requireReadable(read, noun);
  Bindings out{read.script.name, {}};
  std::size_t next = 0;
  for (std::uint32_t bit = 0; bit < 8 && next < read.fragments.size(); ++bit) {
    if ((read.flags & (1u << bit)) == 0) continue;
    const auto& entry = read.fragments[next++];
    out.entries.push_back({entry.script, entry.function, bit == slot.flag});
  }
  if (next != read.fragments.size()) refuse(std::string("unsupported ") + noun.record + " fragment data");
  return out;
}

Bindings packageBindings(std::span<const std::byte> extras, std::int16_t format, const Noun& noun, const Slot& slot) {
  const auto read = fo4::read_pack_vmad_extras(extras, format);
  requireReadable(read, noun);
  Bindings out{read.script_name, {}};
  for (const auto& entry : read.fragments) {
    out.entries.push_back({entry.script, entry.function, std::uint32_t{entry.flag} == (1u << slot.flag)});
  }
  return out;
}

Bindings indexedBindings(std::span<const std::byte> extras, std::int16_t format, const Noun& noun, const Slot& slot) {
  const auto read = noun.kind == RecordFragmentKind::Terminal ? fo4::read_term_vmad_extras(extras, format)
                                                              : fo4::read_perk_vmad_extras(extras, format);
  requireReadable(read, noun);
  Bindings out{read.script_name, {}};
  for (const auto& entry : read.fragments) {
    out.entries.push_back({entry.script, entry.function, entry.index == slot.flag});
  }
  return out;
}

Bindings recordBindings(std::span<const std::byte> extras, std::int16_t format, const Noun& noun, const Slot& slot) {
  switch (noun.kind) {
    case RecordFragmentKind::Scene: return sceneBindings(extras, format, noun, slot);
    case RecordFragmentKind::Package: return packageBindings(extras, format, noun, slot);
    case RecordFragmentKind::TopicInfo: return infoBindings(extras, format, noun, slot);
    default: return indexedBindings(extras, format, noun, slot);
  }
}

Bound inspectRecord(const fo4::Record& record, const Target& target, const Noun& noun, const Slot& slot) {
  Bound bound;
  const auto* vmad = singleVmad(record, noun.record);
  if (!vmad) return bound;
  const auto scripts = readScripts(*vmad, noun.record);
  if (!scripts.trailing_bytes) return bound;
  const auto bindings = recordBindings(std::span<const std::byte>(vmad->data).last(scripts.trailing_bytes),
                                       scripts.object_format, noun, slot);
  bound.header = !bindings.script.empty();
  if (bound.header && !sameName(bindings.script, target.script)) {
    refuse(std::string("this ") + noun.owner + "'s fragments already use script " + bindings.script);
  }
  if (bound.header && !target.source) refuse("existing fragment source is unavailable");
  const auto parsed = Parser::parse(target.source.value_or(std::string()));
  for (const auto& entry : bindings.entries) {
    if (!sameName(entry.script, target.script) || !sourceHasFunction(parsed, entry.function)) {
      refuse("existing fragment source cannot be preserved");
    }
    if (!entry.atSlot) continue;
    if (!sameName(entry.function, target.function)) {
      refuse("this fragment is bound to " + entry.function + "; rebind or remove it first");
    }
    bound.slot = true;
  }
  return bound;
}

Slot readSlot(const json& request, const Noun& noun) {
  Slot slot;
  if (noun.kind == RecordFragmentKind::Scene) {
    const auto phase = intField(request, "phase", -1, kMaxInt32, "scene phase is out of range");
    if (phase >= 0) slot.phase = static_cast<std::uint32_t>(phase);
  }
  const std::string rule = noun.slots == 65536 ? std::string(noun.record) + " fragment index must be 0 to 65535"
                           : noun.slots == 3   ? "package fragments are 0 (begin), 1 (end) or 2 (change)"
                                               : "fragments are 0 (begin) or 1 (end)";
  slot.flag = static_cast<std::uint32_t>(intField(request, "slot", 0, noun.slots - 1, rule));
  return slot;
}

std::string recordFunction(const Noun& noun, const Slot& slot) {
  switch (noun.kind) {
    case RecordFragmentKind::TopicInfo: return fo4::papyrus::topicInfoFragmentFunction(slot.flag == 1);
    case RecordFragmentKind::Scene: return fo4::papyrus::sceneFragmentFunction(slot.phase, slot.flag == 1);
    case RecordFragmentKind::Terminal: return fo4::papyrus::terminalFragmentFunction(slot.flag);
    case RecordFragmentKind::Perk: return fo4::papyrus::perkFragmentFunction(slot.flag);
    default: return fo4::papyrus::packageFragmentFunction(slot.flag);
  }
}

bool hasMenuItem(const fo4::Record& record, std::uint32_t item) {
  return std::ranges::any_of(record.subrecords, [&](const fo4::Subrecord& sub) {
    return sub.signature == fo4::sig_itid && sub.data.size() == 2 &&
           (std::to_integer<std::uint32_t>(sub.data[0]) | (std::to_integer<std::uint32_t>(sub.data[1]) << 8)) == item;
  });
}

void requireSlotExists(const fo4::Record& record, const Noun& noun, const Slot& slot) {
  if (slot.phase) {
    const auto scene = fo4::forms::read_scene(record);
    if (!scene || *slot.phase >= scene->phases.size()) {
      refuse("scene phase " + std::to_string(*slot.phase) + " does not exist");
    }
  }
  if (noun.kind == RecordFragmentKind::Terminal && !hasMenuItem(record, slot.flag)) {
    refuse("terminal menu item " + std::to_string(slot.flag) + " does not exist");
  }
}

void bindRecord(fo4::Plugin& plugin, const Target& target, const Noun& noun, const Slot& slot, const Bound& bound) {
  using Status = fo4::VmadStructureMutationStatus;
  const auto bind = [&](bool exists) {
    if (slot.phase) {
      const auto flag = static_cast<std::uint8_t>(slot.flag + 1);
      return exists ? fo4::set_scene_vmad_phase_fragment(plugin, target.key, *slot.phase, flag, target.script,
                                                         target.function)
                    : fo4::add_scene_vmad_phase_fragment(plugin, target.key, *slot.phase, flag, target.script,
                                                         target.function);
    }
    return exists ? fo4::set_vmad_fragment(plugin, target.key, slot.flag, target.script, target.function)
                  : fo4::add_vmad_fragment(plugin, target.key, slot.flag, target.script, target.function);
  };
  auto status = bound.header ? bind(bound.slot) : Status::binding_missing;
  if (status == Status::binding_missing || status == Status::subrecord_missing) {
    const auto section = fo4::bootstrap_vmad_fragment_section(plugin, target.key, target.script);
    if (section != Status::updated && section != Status::already_present) {
      refuse(std::string(noun.record) + " fragment section could not be created");
    }
    status = bind(false);
  }
  if (status == Status::already_present) status = bind(true);
  if (status != Status::updated && status != Status::unchanged) {
    refuse(std::string(noun.record) + " fragment binding could not be updated");
  }
}

std::string authorRecord(fo4::Plugin& plugin, Target& target, const json& request) {
  const auto noun = nounFor(textField(request, "kind"));
  const auto slot = readSlot(request, noun);
  const auto code = textField(request, "code");
  if (code.size() > fo4::papyrus::kMaxQuestFragmentCode) refuse("fragment code is too long");
  std::optional<std::string> kmyQuest;
  if (request.contains("kmyQuest") && !request["kmyQuest"].is_null()) {
    if (!request["kmyQuest"].is_string()) refuse("kmyQuest must be a string");
    if (!request["kmyQuest"].get<std::string>().empty()) kmyQuest = request["kmyQuest"].get<std::string>();
  }
  target.function = recordFunction(noun, slot);
  const auto& record = requireRecord(plugin, target.key, noun.signature, noun.record);
  requireSlotExists(record, noun, slot);
  const auto bound = inspectRecord(record, target, noun, slot);
  if (!bound.header && target.source) {
    refuse(std::string("existing fragment files are not bound to this ") + noun.owner);
  }
  if (target.source && !fo4::papyrus::isManagedRecordFragmentSource(noun.kind, *target.source)) {
    refuse(std::string("Unmanaged") + noun.prefix + "FragmentSource: fragment script " + target.script +
           " was not written by GardenTools; edit it as a script instead");
  }
  auto updated = fo4::papyrus::updateRecordFragmentSource(noun.kind, target.source.value_or(std::string()),
                                                          target.script, target.function, code, kmyQuest);
  if (!updated) refuse(updated.error());
  bindRecord(plugin, target, noun, slot, bound);
  return std::move(*updated);
}

std::vector<std::uint8_t> compileFragment(const std::string& source, const json& request) {
  const auto parsed = Parser::parse(source);
  fo4::papyrus::ScriptIndex index;
  index.setReadLimits(kMaxSourceBytes, kMaxReadBytes);
  const auto imports = request.find("imports");
  if (imports == request.end() || !imports->is_array()) refuse("invalid fragment arguments");
  for (const auto& root : *imports) {
    index.addRoot(radicle_c_detail::utf8_path(root.get<std::string>()), 10000);
  }
  index.addExternal(&parsed);
  auto compiled = fo4::papyrus::compileScript(index, &parsed, textField(request, "sourceName"), {});
  if (!compiled.success()) {
    std::string message = "Papyrus compilation failed";
    for (const auto& diagnostic : compiled.diagnostics) {
      if (diagnostic.severity == fo4::papyrus::Severity::Error) message += "\n" + diagnostic.toString();
    }
    refuse(message);
  }
  return compiled.pex->toBytes();
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_author_fragment(radicle_plugin* plugin, radicle_form_key key, const char* request_json,
                                              const uint8_t* source, size_t source_size, uint8_t** out_source,
                                              size_t* out_source_size, uint8_t** out_pex, size_t* out_pex_size,
                                              uint8_t** out_function, size_t* out_function_size) {
  radicle_c_detail::clear_error();
  radicle_c_detail::zero_outs(out_source, out_source_size, out_pex, out_pex_size, out_function, out_function_size);
  const auto record_key = radicle_c_env_detail::to_form_key(key);
  if (!radicle_c_detail::all_present(plugin, request_json, out_source, out_source_size, out_pex, out_pex_size,
                                     out_function, out_function_size) ||
      !record_key || (source == nullptr && source_size != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                  "plugin, a valid record key, request_json and every out pointer are required");
  }
  return radicle_c_detail::guard_exceptions("unknown exception while authoring a fragment", [&]() -> radicle_status {
    const auto request = json::parse(request_json);
    Target target{*record_key, textField(request, "script"), std::nullopt, {}};
    if (source != nullptr) target.source.emplace(reinterpret_cast<const char*>(source), source_size);
    auto mutated = plugin->value;
    const auto updated = textField(request, "kind") == "quest" ? authorQuest(mutated, target, request)
                                                               : authorRecord(mutated, target, request);
    const auto pex = compileFragment(updated, request);
    auto status = radicle_c_detail::copy_out_bytes(std::string_view(updated), out_source, out_source_size);
    if (status == RADICLE_STATUS_OK) {
      status = radicle_c_detail::copy_out_bytes(std::span<const std::uint8_t>(pex), out_pex, out_pex_size);
    }
    if (status == RADICLE_STATUS_OK) {
      status = radicle_c_detail::copy_out_bytes(std::string_view(target.function), out_function, out_function_size);
    }
    if (status != RADICLE_STATUS_OK) {
      radicle_free_bytes(*out_source);
      radicle_free_bytes(*out_pex);
      radicle_c_detail::zero_outs(out_source, out_source_size, out_pex, out_pex_size);
      return status;
    }
    plugin->value = std::move(mutated);
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

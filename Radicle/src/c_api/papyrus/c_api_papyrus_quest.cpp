#include "fo4/c_api_papyrus_quest.h"
#include "fo4/c_api_papyrus_source.h"
#include "fo4/c_api_papyrus_compiler.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_papyrus_internal.hpp"
#include "c_api_papyrus_runtime_internal.hpp"
#include "c_api_pex_internal.hpp"

#include "fo4/papyrus/value.hpp"
#include "fo4/papyrus/quest_rules.hpp"
#include "fo4/papyrus/papyrus_log.hpp"
#include "fo4/papyrus/code_generator.hpp"
#include "fo4/papyrus/parser.hpp"

#include <cstdio>
#include <new>
#include <sstream>

// --- c_api_papyrus_quest.cpp ---
namespace {

char* copyText(const std::string& text) {
  char* out = static_cast<char*>(std::malloc(text.size() + 1));
  if (out == nullptr) throw std::bad_alloc();
  std::memcpy(out, text.c_str(), text.size() + 1);
  return out;
}

void destroyStageReport(radicle_papyrus_stage_report* report) noexcept {
  if (report == nullptr) return;
  if (report->outcomes != nullptr) {
    for (size_t i = 0; i < report->count; ++i) {
      std::free(const_cast<char*>(report->outcomes[i].quest));
      std::free(const_cast<char*>(report->outcomes[i].reason));
    }
  }
  delete[] report->outcomes;
  std::free(report->report);
  std::free(report->digest);
  *report = radicle_papyrus_stage_report{};
}

void destroyBindReport(radicle_papyrus_bind_report* report) noexcept {
  if (report == nullptr) return;
  if (report->properties != nullptr) {
    for (size_t i = 0; i < report->count; ++i) {
      std::free(const_cast<char*>(report->properties[i].owner_key));
      std::free(const_cast<char*>(report->properties[i].name));
      std::free(const_cast<char*>(report->properties[i].reason));
      delete report->properties[i].value;
    }
  }
  delete[] report->properties;
  if (report->unsupported_shapes != nullptr) {
    for (size_t i = 0; i < report->unsupported_shape_count; ++i) {
      std::free(report->unsupported_shapes[i]);
    }
  }
  delete[] report->unsupported_shapes;
  std::free(report->report);
  std::free(report->digest);
  *report = radicle_papyrus_bind_report{};
}

void destroyAliasReport(radicle_papyrus_alias_report* report) noexcept {
  if (report == nullptr) return;
  if (report->outcomes != nullptr) {
    for (size_t i = 0; i < report->count; ++i) {
      std::free(const_cast<char*>(report->outcomes[i].owner_key));
      std::free(const_cast<char*>(report->outcomes[i].value));
      std::free(const_cast<char*>(report->outcomes[i].reason));
    }
  }
  delete[] report->outcomes;
  std::free(report->report);
  std::free(report->digest);
  *report = radicle_papyrus_alias_report{};
}

template <class T, void (*Destroy)(T*) noexcept>
struct ReportGuard {
  T value{};
  ReportGuard() = default;
  ReportGuard(const ReportGuard&) = delete;
  ReportGuard& operator=(const ReportGuard&) = delete;
  ~ReportGuard() noexcept { Destroy(&value); }
  T release() noexcept {
    T out = value;
    value = T{};
    return out;
  }
};

constexpr int kMaxShapeDepth = 16;

bool shapeFrom(const radicle_papyrus_vmad_shape& in, int depth, fo4::papyrus::VmadValueShape& shape) {
  if (depth > kMaxShapeDepth) return false;
  if ((in.elements == nullptr && in.elements_len != 0) || (in.members == nullptr && in.members_len != 0)) return false;
  shape.name = in.name == nullptr ? std::string() : std::string(in.name);
  shape.type = in.type == nullptr ? std::string() : std::string(in.type);
  shape.hasAlias = in.has_alias != 0;
  if (in.has_element_count != 0) shape.elementCount = in.element_count;
  if (in.text != nullptr) shape.text = std::string(in.text);
  if (in.has_real != 0) shape.real = in.real;
  if (in.has_integer != 0) shape.integer = in.integer;
  if (in.has_boolean != 0) shape.boolean = in.boolean != 0;
  if (in.object != nullptr) shape.object = std::string(in.object);
  if (in.element_type != nullptr) shape.elementType = std::string(in.element_type);
  for (size_t i = 0; i < in.elements_len; ++i) {
    fo4::papyrus::VmadValueShape child;
    if (!shapeFrom(in.elements[i], depth + 1, child)) return false;
    shape.elements.push_back(std::move(child));
  }
  for (size_t i = 0; i < in.members_len; ++i) {
    fo4::papyrus::VmadValueShape child;
    if (!shapeFrom(in.members[i], depth + 1, child)) return false;
    shape.members.push_back(std::move(child));
  }
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_papyrus_identify_startup_stages(const radicle_papyrus_quest_stages* quests,  size_t count, 
    radicle_papyrus_stage_report* out_report) {
  radicle_c_detail::clear_error();
  if (out_report != nullptr) *out_report = {};
  if (out_report == nullptr || (quests == nullptr && count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and quests are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while identifying startup stages", [&] {
    std::vector<fo4::papyrus::QuestStages> input;
    input.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      if (quests[i].stages == nullptr && quests[i].stage_count != 0) {
        return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                      "stages is required when stage_count is non-zero");
      }
      fo4::papyrus::QuestStages quest;
      quest.quest = quests[i].quest == nullptr ? std::string() : std::string(quests[i].quest);
      for (size_t j = 0; j < quests[i].stage_count; ++j) {
        const radicle_papyrus_stage_input& stage = quests[i].stages[j];
        quest.stages.push_back(fo4::papyrus::QuestStageInput{stage.index, stage.startup_stage != 0, stage.fragments});
      }
      input.push_back(std::move(quest));
    }
    const fo4::papyrus::StageReport report = fo4::papyrus::identifyStartupStages(input, {});
    ReportGuard<radicle_papyrus_stage_report, destroyStageReport> local;
    local.value.outcomes = new radicle_papyrus_stage_outcome[report.quests.size()]();
    local.value.count = report.quests.size();
    for (size_t i = 0; i < report.quests.size(); ++i) {
      local.value.outcomes[i].quest = copyText(report.quests[i].quest);
      local.value.outcomes[i].state = static_cast<int32_t>(report.quests[i].state);
      local.value.outcomes[i].has_stage = report.quests[i].stage.has_value() ? 1 : 0;
      local.value.outcomes[i].stage = report.quests[i].stage.value_or(0);
      local.value.outcomes[i].reason = copyText(report.quests[i].reason);
    }
    local.value.identified = report.identified;
    local.value.refused = report.refused;
    local.value.unresolved = report.unresolved;
    local.value.report = copyText(report.toReport());
    local.value.digest = copyText(report.digest());
    *out_report = local.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_stage_report_destroy(radicle_papyrus_stage_report* report) {
  radicle_c_detail::clear_error();
  destroyStageReport(report);
}

radicle_status radicle_papyrus_bind_vmad_values(radicle_papyrus_owner_kind owner_kind,  const char* base_form_key, 
    const char* discriminator,  const radicle_papyrus_vmad_shape* shapes,  size_t count, 
    radicle_papyrus_bind_report* out_report) {
  radicle_c_detail::clear_error();
  if (out_report != nullptr) *out_report = {};
  if (out_report == nullptr || (shapes == nullptr && count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and shapes are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while binding VMAD values", [&] {
    const auto owner = radicle_c_papyrus_detail::ownerFrom(owner_kind, base_form_key, discriminator);
    if (!owner.has_value()) return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the owner is not valid");
    std::vector<fo4::papyrus::VmadValueShape> input;
    input.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      fo4::papyrus::VmadValueShape shape;
      if (!shapeFrom(shapes[i], 0, shape)) {
        return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                      "a shape is nested too deeply or has a null child array");
      }
      input.push_back(std::move(shape));
    }
    const fo4::papyrus::VmadBindReport report = fo4::papyrus::bindVmadValues(*owner, input);
    ReportGuard<radicle_papyrus_bind_report, destroyBindReport> local;
    local.value.properties = new radicle_papyrus_bound_property[report.properties.size()]();
    local.value.count = report.properties.size();
    for (size_t i = 0; i < report.properties.size(); ++i) {
      const fo4::papyrus::BoundProperty& property = report.properties[i];
      local.value.properties[i].owner_key = copyText(property.owner.key());
      local.value.properties[i].name = copyText(property.name);
      local.value.properties[i].kind = static_cast<int32_t>(property.kind);
      local.value.properties[i].reason = copyText(property.reason.value_or(std::string()));
      local.value.properties[i].value = nullptr;
      if (property.isBound()) {
        radicle_papyrus_value* value = new radicle_papyrus_value{property.value};
        local.value.properties[i].value = value;
      }
    }
    local.value.bound = report.bound;
    local.value.unsupported = report.unsupported;
    local.value.silently_defaulted = report.silentlyDefaulted;
    local.value.unsupported_shapes = new char*[report.unsupportedShapes.size()]();
    local.value.unsupported_shape_count = report.unsupportedShapes.size();
    for (size_t i = 0; i < report.unsupportedShapes.size(); ++i) {
      local.value.unsupported_shapes[i] = copyText(report.unsupportedShapes[i]);
    }
    local.value.report = copyText(report.toReport());
    local.value.digest = copyText(report.digest());
    *out_report = local.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_bind_report_destroy(radicle_papyrus_bind_report* report) {
  radicle_c_detail::clear_error();
  destroyBindReport(report);
}

radicle_status radicle_papyrus_fill_quest_aliases(const radicle_papyrus_alias_input* aliases,  size_t count, 
    radicle_papyrus_alias_report* out_report) {
  radicle_c_detail::clear_error();
  if (out_report != nullptr) *out_report = {};
  if (out_report == nullptr || (aliases == nullptr && count != 0)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_report and aliases are required");
  }
  return radicle_c_env_detail::guarded("unknown exception while filling quest aliases", [&] {
    std::vector<fo4::papyrus::QuestAliasInput> input;
    input.reserve(count);
    for (size_t i = 0; i < count; ++i) {
      fo4::papyrus::QuestAliasInput alias;
      alias.quest = aliases[i].quest == nullptr ? std::string() : std::string(aliases[i].quest);
      alias.aliasId = aliases[i].alias_id;
      alias.kind = static_cast<fo4::papyrus::AliasFillKind>(aliases[i].kind);
      if (aliases[i].target != nullptr) alias.target = std::string(aliases[i].target);
      if (aliases[i].location != nullptr) alias.location = std::string(aliases[i].location);
      input.push_back(std::move(alias));
    }
    fo4::papyrus::OwnerRegistry references;
    const fo4::papyrus::AliasFillReport report = fo4::papyrus::fillQuestAliases(input, {}, references);
    ReportGuard<radicle_papyrus_alias_report, destroyAliasReport> local;
    local.value.outcomes = new radicle_papyrus_alias_outcome[report.aliases.size()]();
    local.value.count = report.aliases.size();
    for (size_t i = 0; i < report.aliases.size(); ++i) {
      const fo4::papyrus::AliasOutcome& alias = report.aliases[i];
      local.value.outcomes[i].owner_key = copyText(alias.owner.key());
      local.value.outcomes[i].kind = static_cast<int32_t>(alias.kind);
      local.value.outcomes[i].state = static_cast<int32_t>(alias.state);
      local.value.outcomes[i].value = copyText(alias.value.value_or(std::string()));
      local.value.outcomes[i].reason = copyText(alias.reason);
    }
    local.value.filled = report.filled;
    local.value.open = report.open;
    local.value.report = copyText(report.toReport());
    local.value.digest = copyText(report.digest());
    *out_report = local.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_alias_report_destroy(radicle_papyrus_alias_report* report) {
  radicle_c_detail::clear_error();
  destroyAliasReport(report);
}

}  // extern "C"

// --- c_api_papyrus_source.cpp ---
namespace {

using namespace radicle_c_detail;

std::string row_text(const std::string& value) {
  std::string out = value;
  for (char& character : out) {
    if (character == '\t' || character == '\r' || character == '\n' || character == '\0') character = ' ';
  }
  return out;
}

struct CatalogEvent {
  std::string name;
  std::string state;
  std::string declaring_script;
  radicle_event_owner_kind owner_kind{RADICLE_EVENT_OWNER_OTHER};
  bool is_custom{false};
  std::vector<fo4::papyrus::SummaryParameter> params;
};

radicle_event_owner_kind owner_kind_of(const std::string& script) {
  std::string folded = script;
  for (char& character : folded) {
    if (character >= 'A' && character <= 'Z') character = static_cast<char>(character + 32);
  }
  if (folded == "actor") return RADICLE_EVENT_OWNER_ACTOR;
  if (folded == "objectreference") return RADICLE_EVENT_OWNER_OBJECT_REFERENCE;
  if (folded == "quest") return RADICLE_EVENT_OWNER_QUEST;
  if (folded == "alias" || folded == "referencealias") return RADICLE_EVENT_OWNER_ALIAS;
  return RADICLE_EVENT_OWNER_OTHER;
}

}  // namespace

struct radicle_event_catalog {
  std::vector<CatalogEvent> events;
};

extern "C" {

radicle_status radicle_papyrus_source_summary(const uint8_t* source, size_t size, char*** out_rows, size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(out_rows, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_rows and out_count are required");
  radicle_c_detail::zero_outs(out_rows, out_count);
  if (!source) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source is required");
  if (size == 0) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source must not be empty");
  if (size > RADICLE_PAPYRUS_SOURCE_MAX_BYTES) {
    char message[96];
    std::snprintf(message, sizeof(message), "source size %zu is above the %u-byte cap", size,
                  static_cast<unsigned>(RADICLE_PAPYRUS_SOURCE_MAX_BYTES));
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, message);
  }

  return guard_exceptions("unknown exception while summarizing Papyrus source", [&] {
    const std::string text(reinterpret_cast<const char*>(source), size);
    const fo4::papyrus::SourceSummary summary = fo4::papyrus::summarizeSource(text);
    std::vector<std::string> rows;
    if (!summary.ok) {
      rows.push_back("error\t" + std::to_string(summary.errorLine) + "\t" + std::to_string(summary.errorColumn) + "\t" +
                     row_text(summary.errorMessage));
      return copy_strings(rows, out_rows, out_count);
    }

    rows.push_back("script\t" + row_text(summary.name) + "\t" + row_text(summary.extends) + "\t" +
                   row_text(summary.autoState));
    for (const std::string& import_name : summary.imports) {
      rows.push_back("import\t" + row_text(import_name));
    }
    for (const fo4::papyrus::SummaryProperty& property : summary.properties) {
      rows.push_back("property\t" + row_text(property.name) + "\t" + (property.isAuto ? "1" : "0"));
    }
    for (const std::string& state : summary.states) {
      rows.push_back("state\t" + row_text(state));
    }
    for (const fo4::papyrus::SummaryFunction& function : summary.functions) {
      rows.push_back("function\t" + row_text(function.name) + "\t" + row_text(function.state) + "\t" +
                     (function.isNative ? "1" : "0") + "\t" + (function.isEvent ? "1" : "0"));
    }
    return copy_strings(rows, out_rows, out_count);
  });
}

radicle_status radicle_papyrus_event_catalog_parse(const uint8_t* source,  size_t size, 
    radicle_event_catalog** out_catalog) {
  clear_error();
  if (!out_catalog) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_catalog is required");
  *out_catalog = nullptr;
  if (!source) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source is required");
  if (size == 0) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source must not be empty");
  if (size > RADICLE_PAPYRUS_SOURCE_MAX_BYTES) {
    char message[96];
    std::snprintf(message, sizeof(message), "source size %zu is above the %u-byte cap", size,
                  static_cast<unsigned>(RADICLE_PAPYRUS_SOURCE_MAX_BYTES));
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, message);
  }

  return guard_exceptions("unknown exception while cataloging Papyrus events", [&] {
    const std::string text(reinterpret_cast<const char*>(source), size);
    const fo4::papyrus::SourceSummary summary = fo4::papyrus::summarizeSource(text);
    if (!summary.ok) {
      const std::string message = std::to_string(summary.errorLine) + ":" + std::to_string(summary.errorColumn) + ": " +
                                  summary.errorMessage;
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }

    auto catalog = std::make_unique<radicle_event_catalog>();
    const radicle_event_owner_kind kind = owner_kind_of(summary.name);
    for (const fo4::papyrus::SummaryEvent& event : summary.events) {
      catalog->events.push_back({event.name, event.state, summary.name, kind, event.isCustom, event.parameters});
    }
    *out_catalog = catalog.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_event_catalog_destroy(radicle_event_catalog* catalog) { delete catalog; }

size_t radicle_papyrus_event_catalog_count(const radicle_event_catalog* catalog) {
  return catalog ? catalog->events.size() : 0;
}

radicle_status radicle_papyrus_event_catalog_get(const radicle_event_catalog* catalog,  size_t index, 
    radicle_event_info* out_info) {
  clear_error();
  if (out_info) *out_info = radicle_event_info{};
  if (!catalog) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "catalog is required");
  if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
  if (index >= catalog->events.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "event index is at or past the catalog count");
  const CatalogEvent& event = catalog->events[index];
  out_info->name = event.name.c_str();
  out_info->state = event.state.c_str();
  out_info->declaring_script = event.declaring_script.c_str();
  out_info->owner_kind = event.owner_kind;
  out_info->is_custom = event.is_custom ? 1 : 0;
  out_info->param_count = event.params.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_papyrus_event_catalog_param(const radicle_event_catalog* catalog,  size_t event_index, 
    size_t param_index,  radicle_event_param* out_param) {
  clear_error();
  if (out_param) *out_param = radicle_event_param{};
  if (!catalog) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "catalog is required");
  if (!out_param) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_param is required");
  if (event_index >= catalog->events.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "event index is at or past the catalog count");
  const CatalogEvent& event = catalog->events[event_index];
  if (param_index >= event.params.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "param index is at or past the event parameter count");
  }
  const fo4::papyrus::SummaryParameter& param = event.params[param_index];
  out_param->name = param.name.c_str();
  out_param->type = param.type.c_str();
  out_param->is_array = param.isArray ? 1 : 0;
  return RADICLE_STATUS_OK;
}

}  // extern "C"

// --- c_api_papyrus_compiler.cpp ---
namespace {

using namespace radicle_c_detail;

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate listing bytes"};

std::string diagnostic_row(const fo4::papyrus::Diagnostic& diagnostic) {
  return std::string(diagnostic.severity == fo4::papyrus::Severity::Error ? "error" : "warning") + "\t" +
         std::string(fo4::papyrus::codeString(diagnostic.code)) + "\t" +
         std::to_string(diagnostic.span.line) + "\t" + std::to_string(diagnostic.span.column) + "\t" +
         row_text(diagnostic.message);
}

void add_import_roots(fo4::papyrus::ScriptIndex& index, const char* imports) {
  if (!imports) return;
  std::istringstream stream(imports);
  std::string root;
  while (std::getline(stream, root, ';')) {
    if (!root.empty()) index.addRoot(utf8_path(root));
  }
}

}  // namespace

extern "C" {

radicle_status radicle_papyrus_compile_source(const uint8_t* source,  size_t size,  const char* file_name, 
    radicle_papyrus_compile_options options,  radicle_pex** out_pex,  char*** diag_rows,  size_t* diag_count) {
  clear_error();
  if (!radicle_c_detail::all_present(out_pex, diag_rows, diag_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_pex, diag_rows and diag_count are required");
  radicle_c_detail::zero_outs(out_pex, diag_rows, diag_count);
  if (!source) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source is required");
  if (!file_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file_name is required");
  if (size == 0) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source must not be empty");
  if (size > RADICLE_PAPYRUS_SOURCE_MAX_BYTES) {
    char message[96];
    std::snprintf(message, sizeof(message), "source size %zu is above the %u-byte cap", size,
                  static_cast<unsigned>(RADICLE_PAPYRUS_SOURCE_MAX_BYTES));
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, message);
  }

  return guard_exceptions("unknown exception while compiling Papyrus source", [&] {
    const std::string name(file_name);
    const std::string text(reinterpret_cast<const char*>(source), size);
    fo4::papyrus::ScriptIndex index;
    add_import_roots(index, options.imports);
    const auto script = fo4::papyrus::Parser::parse(text, name);
    index.addExternal(&script);
    fo4::papyrus::PapyrusCompileOptions compile_options;
    compile_options.emitDebugInfo = options.no_debug_info == 0;
    compile_options.emitDebugOnlyCode = options.release == 0;
    compile_options.emitBetaOnlyCode = options.release == 0;
    auto result = fo4::papyrus::compileScript(index, &script, name, compile_options);

    std::vector<std::string> rows;
    bool failed = false;
    for (const fo4::papyrus::Diagnostic& diagnostic : result.diagnostics) {
      rows.push_back(diagnostic_row(diagnostic));
      failed = failed || diagnostic.severity == fo4::papyrus::Severity::Error;
    }
    std::unique_ptr<radicle_pex> handle;
    if (!failed && result.pex) handle = make_pex_handle(std::move(*result.pex));
    const radicle_status status = copy_strings(rows, diag_rows, diag_count);
    if (status != RADICLE_STATUS_OK) return status;
    *out_pex = handle.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_papyrus_decompile(const radicle_pex* pex,  int32_t assembly,  uint8_t** out_text, 
    size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_text, out_size);
  if (!radicle_c_detail::all_present(pex, out_text, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "pex, out_text and out_size are required");
  try {
    const std::string text = assembly != 0 ? fo4::papyrus::Decompiler::disassemble(pex->value)
                                           : fo4::papyrus::Decompiler::toSource(pex->value);
    return radicle_c_detail::copy_out_bytes(text, out_text, out_size, k_copy_messages);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while decompiling .pex data");
  }
}

}  // extern "C"

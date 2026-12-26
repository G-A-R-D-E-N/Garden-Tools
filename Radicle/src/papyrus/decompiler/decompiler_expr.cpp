#include "decompiler_internal.hpp"
#include <string>
#include <utility>
#include <vector>
#include "fo4/papyrus/papyrus_log.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/papyrus/ast.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/text/encoding.hpp"
#include <algorithm>
#include <exception>
#include <set>

namespace fo4::papyrus::decompiler_detail {

void translateInstructions(BodyState& s) {
    const auto& instrs = s.fn->instructions;

    const auto selfDot = [](const std::string& self) {
        return iequals(self, "self") ? std::string() : self + ".";
    };
    const auto elemType = [](const std::string& arrayType) {
        if (arrayType.size() >= 2 && arrayType.substr(arrayType.size() - 2) == "[]") {
            return arrayType.substr(0, arrayType.size() - 2);
        }
        return arrayType;
    };
    const auto args = [&](const PexInstruction& ins) {
        std::vector<std::string> varargs;
        for (std::size_t a = static_cast<std::size_t>(ins.fixedArgCount); a < ins.args.size(); ++a) {
            varargs.push_back(s.op(ins.args[a]));
        }
        return join(varargs, ", ");
    };

    for (std::size_t i = 0; i < instrs.size(); ++i) {
        const auto& ins = instrs[i];
        const std::string mnemonic = ins.mnemonic;

        if (mnemonic == "nop") {
            continue;
        } else if (mnemonic == "iadd" || mnemonic == "fadd") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " + " + s.a(ins, 2) + ")");
        } else if (mnemonic == "isub" || mnemonic == "fsub") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " - " + s.a(ins, 2) + ")");
        } else if (mnemonic == "imul" || mnemonic == "fmul") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " * " + s.a(ins, 2) + ")");
        } else if (mnemonic == "idiv" || mnemonic == "fdiv") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " / " + s.a(ins, 2) + ")");
        } else if (mnemonic == "imod") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " % " + s.a(ins, 2) + ")");
        } else if (mnemonic == "ineg" || mnemonic == "fneg") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(-" + s.a(ins, 1) + ")");
        } else if (mnemonic == "not") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(!" + s.a(ins, 1) + ")");
        } else if (mnemonic == "assign") {
            s.put(static_cast<int>(i), s.dest(ins, 0), s.a(ins, 1));
        } else if (mnemonic == "cast") {
            std::string src = s.a(ins, 1);
            if (src == "None") {
                s.put(static_cast<int>(i), s.dest(ins, 0), "None");
                continue;
            }
            const std::string dt = s.typeOf(s.dest(ins, 0));
            if (iequals(dt, "ScriptObject")) {
                s.put(static_cast<int>(i), s.dest(ins, 0), src);
                continue;
            }
            if (ins.args[1].type == PexValueType::Identifier &&
                iequals(s.typeOf(ins.args[1].str), dt)) {
                s.put(static_cast<int>(i), s.dest(ins, 0), src);
                continue;
            }
            s.put(static_cast<int>(i), s.dest(ins, 0),
                  dt.empty() ? src : "(" + src + " as " + dt + ")");
        } else if (mnemonic == "cmp_eq") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " == " + s.a(ins, 2) + ")");
        } else if (mnemonic == "cmp_lt") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " < " + s.a(ins, 2) + ")");
        } else if (mnemonic == "cmp_lte") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " <= " + s.a(ins, 2) + ")");
        } else if (mnemonic == "cmp_gt") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " > " + s.a(ins, 2) + ")");
        } else if (mnemonic == "cmp_gte") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " >= " + s.a(ins, 2) + ")");
        } else if (mnemonic == "strcat") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "(" + s.a(ins, 1) + " + " + s.a(ins, 2) + ")");
        } else if (mnemonic == "is") {
            s.put(static_cast<int>(i), s.dest(ins, 0),
                  "(" + s.a(ins, 1) + " is " + ins.args[2].str + ")");
        } else if (mnemonic == "propget") {
            s.put(static_cast<int>(i), s.dest(ins, 2),
                  selfDot(s.a(ins, 1)) + ins.args[0].str);
        } else if (mnemonic == "propset") {
            s.stmt[i] = selfDot(s.a(ins, 1)) + ins.args[0].str + " = " + s.a(ins, 2);
        } else if (mnemonic == "array_create") {
            s.put(static_cast<int>(i), s.dest(ins, 0),
                  "new " + elemType(s.typeOf(s.dest(ins, 0))) + "[" + s.a(ins, 1) + "]");
        } else if (mnemonic == "array_length") {
            s.put(static_cast<int>(i), s.dest(ins, 0), s.a(ins, 1) + ".Length");
        } else if (mnemonic == "array_getelement") {
            s.put(static_cast<int>(i), s.dest(ins, 0), s.a(ins, 1) + "[" + s.a(ins, 2) + "]");
        } else if (mnemonic == "array_setelement") {
            s.stmt[i] = s.a(ins, 0) + "[" + s.a(ins, 1) + "] = " + s.a(ins, 2);
        } else if (mnemonic == "array_findelement") {
            s.put(static_cast<int>(i), s.dest(ins, 1),
                  s.a(ins, 0) + ".Find(" + s.a(ins, 2) + ", " + s.a(ins, 3) + ")");
        } else if (mnemonic == "array_rfindelement") {
            s.put(static_cast<int>(i), s.dest(ins, 1),
                  s.a(ins, 0) + ".RFind(" + s.a(ins, 2) + ", " + s.a(ins, 3) + ")");
        } else if (mnemonic == "array_findstruct") {
            s.put(static_cast<int>(i), s.dest(ins, 1),
                  s.a(ins, 0) + ".FindStruct(\"" + ins.args[2].str + "\", " + s.a(ins, 3) + ", " +
                      s.a(ins, 4) + ")");
        } else if (mnemonic == "array_rfindstruct") {
            s.put(static_cast<int>(i), s.dest(ins, 1),
                  s.a(ins, 0) + ".RFindStruct(\"" + ins.args[2].str + "\", " + s.a(ins, 3) + ", " +
                      s.a(ins, 4) + ")");
        } else if (mnemonic == "array_add") {
            s.stmt[i] = s.a(ins, 0) + ".Add(" + s.a(ins, 1) + ", " + s.a(ins, 2) + ")";
        } else if (mnemonic == "array_insert") {
            s.stmt[i] = s.a(ins, 0) + ".Insert(" + s.a(ins, 1) + ", " + s.a(ins, 2) + ")";
        } else if (mnemonic == "array_removelast") {
            s.stmt[i] = s.a(ins, 0) + ".RemoveLast()";
        } else if (mnemonic == "array_remove") {
            s.stmt[i] = s.a(ins, 0) + ".Remove(" + s.a(ins, 1) + ", " + s.a(ins, 2) + ")";
        } else if (mnemonic == "array_clear") {
            s.stmt[i] = s.a(ins, 0) + ".Clear()";
        } else if (mnemonic == "struct_create") {
            s.put(static_cast<int>(i), s.dest(ins, 0), "new " + s.typeOf(s.dest(ins, 0)));
        } else if (mnemonic == "struct_get") {
            s.put(static_cast<int>(i), s.dest(ins, 0), s.a(ins, 1) + "." + ins.args[2].str);
        } else if (mnemonic == "struct_set") {
            s.stmt[i] = s.a(ins, 0) + "." + ins.args[1].str + " = " + s.a(ins, 2);
        } else if (mnemonic == "callmethod") {
            const std::string method = ins.args[0].str;
            const std::string self = s.a(ins, 1);
            const std::string destination = s.dest(ins, 2);
            s.put(static_cast<int>(i), destination,
                  selfDot(self) + method + "(" + args(ins) + ")");
        } else if (mnemonic == "callstatic") {
            const std::string type = ins.args[0].str;
            const std::string method = ins.args[1].str;
            const std::string destination = s.dest(ins, 2);
            s.put(static_cast<int>(i), destination, type + "." + method + "(" + args(ins) + ")");
        } else if (mnemonic == "callparent") {
            const std::string method = ins.args[0].str;
            const std::string destination = s.dest(ins, 1);
            s.put(static_cast<int>(i), destination, "Parent." + method + "(" + args(ins) + ")");
        } else if (mnemonic == "return") {
            const auto& rv = ins.args[0];
            const bool none = rv.isNone() ||
                              (rv.type == PexValueType::Identifier &&
                               iequals(rv.str, "::NoneVar"));
            s.stmt[i] = none ? "Return" : "Return " + s.op(rv);
        } else if (mnemonic == "jmp") {
            JInfo info;
            info.kind = JKind::Jmp;
            info.target = static_cast<int>(i) + ins.args[0].int_;
            s.jumps[i] = std::move(info);
        } else if (mnemonic == "jmpt") {
            JInfo info;
            info.kind = JKind::JmpT;
            info.target = static_cast<int>(i) + ins.args[1].int_;
            info.cond = s.a(ins, 0);
            info.condVar = ins.args[0].str;
            s.jumps[i] = std::move(info);
        } else if (mnemonic == "jmpf") {
            JInfo info;
            info.kind = JKind::JmpF;
            info.target = static_cast<int>(i) + ins.args[1].int_;
            info.cond = s.a(ins, 0);
            info.condVar = ins.args[0].str;
            s.jumps[i] = std::move(info);
        } else {
            s.stmt[i] = "; [unhandled " + mnemonic + "]";
        }
    }
}

}

namespace fo4::papyrus::log {

namespace {

RuntimeFormIdContext runtime_context(const env::Environment& environment) {
  std::vector<const Plugin*> load_order;
  load_order.reserve(environment.plugins().size());
  for (std::size_t i = 0; i < environment.plugins().size(); ++i) load_order.push_back(&environment.plugin(i));
  return build_runtime_form_id_context(load_order);
}

ResolvedForm resolve_form(const env::Environment& environment, const RuntimeFormIdContext& context, std::uint32_t raw) {
  ResolvedForm row;
  row.raw = raw;
  const RawFormId id{raw};
  if (id.is_created()) {
    row.status = FormStatus::created;
    return row;
  }
  FormKey key;
  try {
    key = resolve_runtime_form_id(id, context);
  } catch (const FormIdError&) {
    row.status = FormStatus::outside_load_order;
    return row;
  }
  row.form_key = key.to_string();
  const auto* winner = environment.winner(key);
  if (winner == nullptr) {
    row.status = FormStatus::record_missing;
    return row;
  }
  const auto meta = environment.metadata(*winner);
  row.status = FormStatus::resolved;
  row.signature = meta.signature.to_string();
  if (meta.editor_id) row.editor_id = std::string(*meta.editor_id);
  row.winner_plugin = std::string(environment.plugins().at(winner->plugin).key.filename());
  row.deleted = meta.deleted;
  const auto versions = environment.versions(key).size();
  row.override_count = versions > 0 ? versions - 1 : 0;
  return row;
}

ResolvedScript resolve_script(const archive::AssetResolver& assets, const std::string& name) {
  ResolvedScript row;
  row.name = name;
  if (!safeScriptObjectName(name)) {
    row.status = ScriptStatus::invalid;
    return row;
  }
  auto path = "scripts/" + name + ".pex";
  std::ranges::replace(path.begin() + 8, path.end() - 4, ':', '/');
  try {
    const auto key = archive::normalize_asset_path(path);
    const auto found = assets.locate(key);
    if (!found) {
      row.status = ScriptStatus::missing;
    } else if (found->origin == archive::AssetOrigin::loose) {
      row.status = ScriptStatus::loose;
      row.shadows_archive = assets.locate_in_archives(key).has_value();
    } else {
      row.status = ScriptStatus::archive;
      row.archive = fo4::io::utf8(assets.archives().at(found->archive).path().filename());
    }
  } catch (const std::exception&) {
    row.status = ScriptStatus::invalid;
  }
  return row;
}

}  // namespace

LogAnalysis analyze_papyrus_log(ParsedLog log, const env::Environment& environment, const archive::AssetResolver* assets) {
  LogAnalysis analysis;
  analysis.log = std::move(log);

  std::set<std::uint32_t> seen_forms;
  std::set<std::string> seen_scripts;
  const auto context = runtime_context(environment);
  analysis.scripts_checked = assets != nullptr && (!assets->roots().empty() || !assets->archives().empty());
  for (const auto& group : analysis.log.groups) {
    for (const auto raw : group.form_ids) {
      if (raw != 0 && seen_forms.insert(raw).second) analysis.forms.push_back(resolve_form(environment, context, raw));
    }
    for (const auto& name : group.scripts) {
      if (!seen_scripts.insert(text::fold(name)).second) continue;
      if (analysis.scripts_checked) {
        analysis.scripts.push_back(resolve_script(*assets, name));
      } else {
        analysis.scripts.push_back({name, ScriptStatus::unchecked, {}, false});
      }
    }
  }
  if (!analysis.forms.empty()) {
    analysis.warnings.push_back(
        "Record IDs in the log are matched against the load order loaded now. They are only right when it matches the "
        "load order of the session that wrote the log.");
  }
  return analysis;
}

}  // namespace fo4::papyrus::log

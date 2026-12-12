#include "decompiler_internal.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace fo4::papyrus::decompiler_detail {

namespace {

struct LocalDeclarations {
    std::unordered_map<int, std::string> declaredAt;
    std::vector<int> zeroedByDeclaration;
    std::vector<PexTypedName> hoisted;
};

bool isRangeClearOfStmtsAndJumps(const BodyState& s, int firstIdx, int targetIdx) {
    for (int k = firstIdx + 1; k < targetIdx; ++k) {
        if (s.stmt[static_cast<std::size_t>(k)] || s.jumps[static_cast<std::size_t>(k)]) {
            return false;
        }
    }
    return true;
}

void foldChainedConditionJumps(BodyState& s) {
    const auto count = s.fn->instructions.size();
    for (bool folding = true; folding;) {
        folding = false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& first = s.jumps[i];
            if (!first || first->condVar.empty() || first->target <= static_cast<int>(i)) continue;
            if (first->target >= static_cast<int>(count)) continue;
            auto& second = s.jumps[static_cast<std::size_t>(first->target)];
            if (!second || !iequals(second->condVar, first->condVar)) continue;
            if (!isRangeClearOfStmtsAndJumps(s, static_cast<int>(i), first->target)) continue;

            second->cond = first->kind == JKind::JmpT
                               ? "(" + first->cond + " || " + second->cond + ")"
                               : "(" + first->cond + " && " + second->cond + ")";
            s.jumps[i] = std::nullopt;
            folding = true;
        }
    }
}

void emitUnreadCallTemps(BodyState& s) {
    const auto& instrs = s.fn->instructions;
    for (const auto& [idx, expression] : s.tempExpression) {
        if (std::find(s.tempWasRead.begin(), s.tempWasRead.end(), idx) != s.tempWasRead.end()) {
            continue;
        }
        const auto& mnemonic = instrs[static_cast<std::size_t>(idx)].mnemonic;
        if (mnemonic != "callmethod" && mnemonic != "callstatic" && mnemonic != "callparent") {
            continue;
        }
        s.stmt[static_cast<std::size_t>(idx)] = expression;
    }
}

bool isZeroFor(const std::string& type, const PexValue& value) {
    if (iequals(type, "bool")) return value.type == PexValueType::Bool && !value.bool_;
    if (iequals(type, "int")) return value.type == PexValueType::Integer && value.int_ == 0;
    if (iequals(type, "float")) return value.type == PexValueType::Float && value.float_ == 0.0F;
    if (iequals(type, "string")) return value.type == PexValueType::String && value.str.empty();
    return value.isNone();
}

bool runsUnconditionally(const BodyState& s, int idx) {
    const auto count = s.fn->instructions.size();
    for (std::size_t k = 0; k < count; ++k) {
        const auto& j = s.jumps[k];
        if (!j) continue;
        if (static_cast<int>(k) < idx && j->target > idx) return false;
        if (static_cast<int>(k) > idx && j->target <= idx) return false;
    }
    return true;
}

LocalDeclarations planLocalDeclarations(const BodyState& s) {
    const auto& fn = *s.fn;
    const auto& instrs = fn.instructions;
    LocalDeclarations decls;
    for (const auto& l : fn.locals) {
        if (iequals(l.name, "::NoneVar") || iequals(l.type, "None")) continue;
        if (s.inlineTemps && BodyState::isTemp(l.name)) continue;

        const auto write = s.firstWrite.find(l.name);
        if (write != s.firstWrite.end() && write->second >= 0) {
            const auto at = write->second;
            if (instrs[static_cast<std::size_t>(at)].mnemonic == "assign" &&
                isZeroFor(l.type, instrs[static_cast<std::size_t>(at)].args[1])) {
                decls.zeroedByDeclaration.push_back(at);
                decls.hoisted.push_back(l);
                continue;
            }
            if (s.stmt[static_cast<std::size_t>(at)] &&
                startsWith(*s.stmt[static_cast<std::size_t>(at)], BodyState::san(l.name) + " = ") &&
                runsUnconditionally(s, at)) {
                decls.declaredAt[at] = l.type;
                continue;
            }
        }
        decls.hoisted.push_back(l);
    }
    return decls;
}

void emitPlainStmt(BodyState& s, const LocalDeclarations& decls, int idx, std::string_view ind) {
    const auto& stmt = s.stmt[static_cast<std::size_t>(idx)];
    if (!stmt) return;
    if (std::find(decls.zeroedByDeclaration.begin(), decls.zeroedByDeclaration.end(), idx) !=
        decls.zeroedByDeclaration.end()) {
        return;
    }
    const auto declared = decls.declaredAt.find(idx);
    if (declared != decls.declaredAt.end()) {
        s.out << ind << declared->second << " " << *stmt << "\n";
    } else {
        s.out << ind << *stmt << "\n";
    }
}

void emitStructuredRange(BodyState& s, const LocalDeclarations& decls, int start, int end,
                         std::string_view ind);

int emitJmpFBlock(BodyState& s, const LocalDeclarations& decls, int i, int end,
                  std::string_view ind) {
    const auto& j = *s.jumps[static_cast<std::size_t>(i)];
    const int target = j.target;
    const int lastIdx = target - 1;
    const auto& lastJ = (lastIdx > i) ? s.jumps[static_cast<std::size_t>(lastIdx)] : std::nullopt;
    const std::string inner = std::string(ind) + "\t";
    if (lastJ && lastJ->kind == JKind::Jmp && lastJ->target <= i) {
        s.out << ind << "While (" << j.cond << ")\n";
        emitStructuredRange(s, decls, i + 1, lastIdx, inner);
        s.out << ind << "EndWhile\n";
        return target;
    }
    if (lastJ && lastJ->kind == JKind::Jmp && lastJ->target > lastIdx) {
        const int elseEnd = std::min(lastJ->target, end);
        s.out << ind << "If (" << j.cond << ")\n";
        emitStructuredRange(s, decls, i + 1, lastIdx, inner);
        if (elseEnd > target) {
            s.out << ind << "Else\n";
            emitStructuredRange(s, decls, target, elseEnd, inner);
        }
        s.out << ind << "EndIf\n";
        return elseEnd > target ? elseEnd : target;
    }
    s.out << ind << "If (" << j.cond << ")\n";
    emitStructuredRange(s, decls, i + 1, target, inner);
    s.out << ind << "EndIf\n";
    return target;
}

void emitStructuredRange(BodyState& s, const LocalDeclarations& decls, int start, int end,
                         std::string_view ind) {
    constexpr std::size_t kMaxNesting = 256;
    if (ind.size() > s.indent.size() + kMaxNesting) {
        throw std::runtime_error("control flow nests too deeply");
    }
    int i = start;
    while (i < end) {
        const auto& j = s.jumps[static_cast<std::size_t>(i)];
        if (!j) {
            emitPlainStmt(s, decls, i, ind);
            ++i;
            continue;
        }
        if (j->kind == JKind::JmpF && j->target > i && j->target <= end) {
            i = emitJmpFBlock(s, decls, i, end, ind);
            continue;
        }
        if (j->kind == JKind::JmpT && j->target > i && j->target <= end) {
            s.out << ind << "If (!(" << j->cond << "))\n";
            emitStructuredRange(s, decls, i + 1, j->target, std::string(ind) + "\t");
            s.out << ind << "EndIf\n";
            i = j->target;
            continue;
        }
        ++i;
    }
}

}

std::string reconstructStatements(BodyState& s) {
    foldChainedConditionJumps(s);
    emitUnreadCallTemps(s);
    const auto decls = planLocalDeclarations(s);
    std::ostringstream body;
    for (const auto& l : decls.hoisted) {
        body << s.indent << l.type << " " << BodyState::san(l.name) << "\n";
    }
    emitStructuredRange(s, decls, 0, static_cast<int>(s.fn->instructions.size()), s.indent);
    body << s.out.str();
    return body.str();
}

}

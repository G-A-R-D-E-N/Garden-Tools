#include "body_emitter.hpp"
#include "codegen_detail.hpp"
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fo4::papyrus {

using codegen_detail::lower;
using codegen_detail::iequals;
using fo4::pex::PexValue;

void BodyEmitter::emitCall(const CallExpression& call, const std::string& destination) {
    const Binding* binding = gen_.resolution_->bindingFor(&call);
    if (!binding) binding = gen_.resolution_->bindingFor(call.callee.get());
    if (!binding) {
        cannotEmit(call);
        return;
    }

    const auto excluded = gen_.excludedBy(*binding);
    if (excluded) {
        gen_.report(DiagnosticCode::CannotEmit,
                    "'" + binding->name + "' is " + *excluded +
                        " and is not part of this build, but its result is used here. Only a call "
                        "written as a whole statement can be dropped; there is no value to "
                        "substitute for this one.",
                    call.span);
        return;
    }

    if (!gen_.emitDebugOnly_ && binding->owner && iequals(binding->owner->name, "Debug")) {
        gen_.warn(DiagnosticCode::ReleaseDebugCall,
                  "Release mode retained non-DebugOnly call 'Debug." + binding->name +
                      "'; verify this Debug call is intended for release builds.",
                  call.span);
    }

    if (binding->kind == BindingKind::ArrayMember) {
        emitArrayBuiltin(call, *binding, destination);
        return;
    }

    const auto* callee = dynamic_cast<const CallableDecl*>(binding->declaration);
    if (!callee) {
        gen_.report(DiagnosticCode::UnknownCallTarget,
                    "'" + binding->name +
                        "' has no source declaration on the import roots, so its parameter list "
                        "and defaults are unknown and the call cannot be emitted. Add the root "
                        "that declares it.",
                    call.span);
        return;
    }

    if (call.callee->nodeKind() == NodeKind::MemberExpression) {
        const auto* member = static_cast<const MemberExpression*>(call.callee.get());
        const Binding* targetBinding = gen_.resolution_->bindingFor(member->target.get());

        if (targetBinding && targetBinding->kind == BindingKind::ParentKeyword) {
            const auto parentArgs = buildArguments(call, *callee, binding->owner);
            if (!parentArgs) return;
            std::vector<PexValue> parts = {id(binding->name), id(destination)};
            parts.insert(parts.end(), parentArgs->begin(), parentArgs->end());
            emit("callparent", parts);
            return;
        }

        if (targetBinding && targetBinding->kind == BindingKind::Script) {
            const auto staticArgs = buildArguments(call, *callee, binding->owner);
            if (!staticArgs) return;
            std::vector<PexValue> parts = {
                id(targetBinding->owner ? targetBinding->owner->name : targetBinding->name),
                id(binding->name), id(destination)};
            parts.insert(parts.end(), staticArgs->begin(), staticArgs->end());
            emit("callstatic", parts);
            return;
        }

        const auto receiver = value(member->target.get());
        const auto methodArgs = buildArguments(call, *callee, binding->owner);
        if (!methodArgs) return;
        std::vector<PexValue> parts = {id(binding->name), receiver, id(destination)};
        parts.insert(parts.end(), methodArgs->begin(), methodArgs->end());
        emit("callmethod", parts);
        return;
    }

    const auto arguments = buildArguments(call, *callee, binding->owner);
    if (!arguments) return;

    const auto* fn = dynamic_cast<const FunctionDecl*>(callee);
    if (fn && fn->isGlobal) {
        std::vector<PexValue> parts = {
            id(binding->owner ? binding->owner->name : gen_.script_->name), id(binding->name),
            id(destination)};
        parts.insert(parts.end(), arguments->begin(), arguments->end());
        emit("callstatic", parts);
        return;
    }

    std::vector<PexValue> parts = {id(binding->name), id("self"), id(destination)};
    parts.insert(parts.end(), arguments->begin(), arguments->end());
    emit("callmethod", parts);
}

void BodyEmitter::emit(const std::string& mnemonic, const std::vector<PexValue>& parts) {
    add(mnemonic, parts);
}

std::optional<std::vector<PexValue>> BodyEmitter::buildArguments(const CallExpression& call,
                                                                 const CallableDecl& callee,
                                                                 const Script* calleeOwner) {
    std::vector<const Node*> slots(callee.parameters.size(), nullptr);
    std::size_t positional = 0;
    bool named = false;

    for (const auto& argument : call.arguments) {
        if (!argument.name) {
            if (named) {
                gen_.report(DiagnosticCode::ParameterOrder,
                            "A positional argument cannot follow a named one.", argument.span);
                return std::nullopt;
            }
            if (positional >= slots.size()) {
                gen_.report(DiagnosticCode::ArgumentCount,
                            "'" + callee.name + "' takes " + std::to_string(slots.size()) +
                                " argument(s).",
                            argument.span);
                return std::nullopt;
            }
            slots[positional++] = argument.value.get();
            continue;
        }

        named = true;
        std::size_t at = callee.parameters.size();
        for (std::size_t i = 0; i < callee.parameters.size(); ++i) {
            if (iequals(callee.parameters[i].name, *argument.name)) {
                at = i;
                break;
            }
        }
        if (at == callee.parameters.size()) {
            gen_.report(DiagnosticCode::UnknownArgumentName,
                        "'" + callee.name + "' has no parameter named '" + *argument.name + "'.",
                        argument.nameSpan);
            return std::nullopt;
        }
        slots[at] = argument.value.get();
    }

    std::optional<std::string> receiverScript;
    if (call.callee->nodeKind() == NodeKind::MemberExpression) {
        const auto* member = static_cast<const MemberExpression*>(call.callee.get());
        const Type& receiver = gen_.typeOf(member->target.get());
        if (receiver.kind == TypeKind::Object) receiverScript = receiver.name;
    }
    if (!receiverScript) receiverScript = gen_.script_->name;

    std::vector<PexValue> operands;
    operands.reserve(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const auto& parameter = callee.parameters[i];
        const auto parameterType = gen_.foreignType(parameter.type, calleeOwner);

        if (slots[i]) {
            if (parameter.semantic() == ParameterSemantic::CustomEventName) {
                if (const auto qualified =
                        gen_.qualifyCustomEvent(*slots[i], slots, static_cast<int>(i),
                                                receiverScript ? &*receiverScript : nullptr)) {
                    operands.push_back(*qualified);
                    continue;
                }
            }
            operands.push_back(valueAs(slots[i], parameterType));
            continue;
        }

        if (!parameter.defaultValue) {
            gen_.report(DiagnosticCode::ArgumentCount,
                        "'" + callee.name + "' has no default for '" + parameter.name +
                            "', so it must be given.",
                        call.span);
            return std::nullopt;
        }

        const auto constant = CodeGenerator::tryConstant(parameter.defaultValue.get(), &parameterType);
        if (!constant) {
            gen_.report(DiagnosticCode::NonConstantInitializer,
                        "The default for '" + parameter.name +
                            "' is not a literal, so it cannot be materialised at the call site.",
                        call.span);
            return std::nullopt;
        }
        operands.push_back(*constant);
    }

    return operands;
}

namespace {
const std::unordered_map<std::string, std::pair<int, int>>& arrayBuiltinArity() {
    static const std::unordered_map<std::string, std::pair<int, int>> arity = {
        {"find", {1, 2}},       {"rfind", {1, 2}},       {"findstruct", {2, 3}},
        {"rfindstruct", {2, 3}}, {"add", {1, 2}},        {"insert", {2, 2}},
        {"remove", {1, 2}},     {"removelast", {0, 0}},  {"clear", {0, 0}},
    };
    return arity;
}
}

void BodyEmitter::emitArrayBuiltin(const CallExpression& call, const Binding& binding,
                                   const std::string& destination) {
    const auto* member = dynamic_cast<const MemberExpression*>(call.callee.get());
    if (!member) {
        cannotEmit(call);
        return;
    }

    std::vector<const Node*> arguments;
    for (const auto& argument : call.arguments) arguments.push_back(argument.value.get());

    const auto arity = arrayBuiltinArity().find(lower(binding.name));
    if (arity == arrayBuiltinArity().end()) {
        gen_.report(DiagnosticCode::CannotEmit,
                    "The array built-in '" + binding.name +
                        "' has no Fallout 4 opcode, so there is no instruction to emit for it.",
                    call.span);
        return;
    }

    if (arguments.size() < static_cast<std::size_t>(arity->second.first) ||
        arguments.size() > static_cast<std::size_t>(arity->second.second)) {
        std::string wanted = arity->second.first == arity->second.second
                                 ? std::to_string(arity->second.first)
                                 : std::to_string(arity->second.first) + " to " +
                                       std::to_string(arity->second.second);
        gen_.report(DiagnosticCode::ArgumentCount,
                    "'" + binding.name + "' on an array takes " + wanted +
                        " argument(s), not " + std::to_string(arguments.size()) +
                        ". Array built-ins are declared in no script, so this is not caught "
                        "earlier.",
                    call.span);
        return;
    }

    const Type& arrayType = gen_.typeOf(member->target.get());
    const Type& element = arrayType.element ? *arrayType.element : Type::error();
    const auto array = value(member->target.get());

    const auto argumentAt = [&](std::size_t at, const Type& type, int fallback) {
        return at < arguments.size() ? valueAs(arguments[at], type) : intValue(fallback);
    };

    const auto memberType = [&]() -> Type {
        const auto* name = dynamic_cast<const LiteralExpression*>(arguments[0]);
        const auto split = element.name.find_last_of(':');
        if (!name || name->kind != LiteralKind::String || element.kind != TypeKind::Struct ||
            split == std::string::npos) {
            return Type::error();
        }
        const Script* owner = gen_.index_.resolve(element.name.substr(0, split));
        if (!owner) return Type::error();
        for (const auto& structDecl : owner->structs) {
            if (!iequals(structDecl.name, element.name.substr(split + 1))) continue;
            for (const auto& field : structDecl.members) {
                if (iequals(field.name, name->text)) return gen_.foreignType(field.type, owner);
            }
        }
        return Type::error();
    };

    const auto key = lower(binding.name);
    if (key == "findstruct" || key == "rfindstruct") {
        const auto* name = dynamic_cast<const LiteralExpression*>(arguments[0]);
        if (!name || name->kind != LiteralKind::String) {
            gen_.report(DiagnosticCode::CannotEmit,
                        "'" + binding.name +
                            "' needs the member name as a string literal, so the member type is "
                            "known and the search value can be converted to it.",
                        call.span);
            return;
        }
    }
    if (key == "find") {
        add("array_findelement",
            {array, id(destination), valueAs(arguments[0], element), argumentAt(1, Type::int_(), 0)});
        return;
    }
    if (key == "rfind") {
        add("array_rfindelement",
            {array, id(destination), valueAs(arguments[0], element), argumentAt(1, Type::int_(), -1)});
        return;
    }
    if (key == "findstruct") {
        add("array_findstruct",
            {array, id(destination), value(arguments[0]), valueAs(arguments[1], memberType()),
             argumentAt(2, Type::int_(), 0)});
        return;
    }
    if (key == "rfindstruct") {
        add("array_rfindstruct",
            {array, id(destination), value(arguments[0]), valueAs(arguments[1], memberType()),
             argumentAt(2, Type::int_(), -1)});
        return;
    }
    if (key == "add") {
        add("array_add", {array, valueAs(arguments[0], element), argumentAt(1, Type::int_(), 1)});
        return;
    }
    if (key == "insert") {
        add("array_insert",
            {array, valueAs(arguments[0], element), valueAs(arguments[1], Type::int_())});
        return;
    }
    if (key == "remove") {
        add("array_remove",
            {array, valueAs(arguments[0], Type::int_()), argumentAt(1, Type::int_(), 1)});
        return;
    }
    if (key == "removelast") {
        add("array_removelast", {array});
        return;
    }
    if (key == "clear") {
        add("array_clear", {array});
        return;
    }

    cannotEmit(call);
}

void BodyEmitter::cannotEmit(const Node& node) {
    gen_.report(DiagnosticCode::CannotEmit,
                "This did not resolve to anything the back end can name, so no instruction was "
                "emitted for it. Nothing is guessed here; the file is refused instead.",
                node.span);
}

}

namespace fo4::papyrus {

using codegen_detail::lower;
using codegen_detail::opcodeFor;
using fo4::pex::PexFile;
using fo4::pex::PexInstruction;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

void BodyEmitter::run() {
    scopes_.emplace_back();
    for (const auto& p : decl_.parameters) {
        const auto spelled = codegen_detail::keywordAliasSpelling(p.name);
        usedLocalNames_.insert(spelled);
        scopes_.back()[lower(p.name)] = Local{spelled, gen_.typeOf(p.type)};
    }

    emitBlock(decl_.body);
    scopes_.clear();
}

int BodyEmitter::add(const std::string& mnemonic, const std::vector<PexValue>& args) {
    const auto op = opcodeFor(mnemonic);
    const auto& meta = PexFile::kOpCodes[op];
    PexInstruction instruction;
    instruction.opCode = op;
    instruction.mnemonic = meta.name;
    instruction.fixedArgCount = meta.args;
    instruction.hasVarArgs = meta.varargs;
    instruction.line = line_;
    instruction.args = args;
    fn_.instructions.push_back(std::move(instruction));
    return static_cast<int>(fn_.instructions.size()) - 1;
}

void BodyEmitter::patchJump(int jumpIndex, int target) {
    auto& instruction = fn_.instructions[static_cast<std::size_t>(jumpIndex)];
    auto& operand = instruction.args.back();
    operand.type = PexValueType::Integer;
    operand.int_ = target - jumpIndex;
}

std::string BodyEmitter::declareLocal(const std::string& sourceName, const Type& type) {
    auto emitted = codegen_detail::keywordAliasSpelling(sourceName);
    if (!usedLocalNames_.insert(emitted).second) {
        emitted = "::mangled_" + sourceName + "_" + std::to_string(mangleCounter_++);
        usedLocalNames_.insert(emitted);
    }

    PexTypedName local;
    local.name = emitted;
    local.type = gen_.pexTypeName(type);
    fn_.locals.push_back(std::move(local));
    scopes_.back()[lower(sourceName)] = Local{emitted, type};
    return emitted;
}

std::optional<BodyEmitter::Local> BodyEmitter::findLocal(const std::string& name) {
    const auto key = lower(name);
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        const auto found = it->find(key);
        if (found != it->end()) return found->second;
    }
    return std::nullopt;
}

std::string BodyEmitter::noneVar() {
    if (noneVar_) return *noneVar_;
    noneVar_ = "::nonevar";
    usedLocalNames_.insert(*noneVar_);
    PexTypedName local;
    local.name = *noneVar_;
    local.type = "None";
    fn_.locals.push_back(std::move(local));
    return *noneVar_;
}

std::string BodyEmitter::allocTemp(const Type& type) {
    const auto typeName = gen_.pexTypeName(type);
    const auto pool = freeTemps_.find(typeName);
    if (pool != freeTemps_.end() && !pool->second.empty()) {
        const auto reused = pool->second.top();
        pool->second.pop();
        liveTemps_.emplace_back(reused, typeName);
        return reused;
    }

    const auto name = "::temp" + std::to_string(gen_.tempCounter_++);
    PexTypedName local;
    local.name = name;
    local.type = typeName;
    fn_.locals.push_back(std::move(local));
    liveTemps_.emplace_back(name, typeName);
    return name;
}

void BodyEmitter::releaseTemps(int mark) {
    for (std::size_t i = liveTemps_.size(); i > static_cast<std::size_t>(mark); --i) {
        const auto& [name, type] = liveTemps_[i - 1];
        freeTemps_[type].push(name);
    }
    if (static_cast<int>(liveTemps_.size()) > mark) {
        liveTemps_.erase(liveTemps_.begin() + mark, liveTemps_.end());
    }
}

void BodyEmitter::emitBlock(const std::vector<StatementPtr>& body) {
    scopes_.emplace_back();
    for (const auto& statement : body) emitStatement(statement.get());
    scopes_.pop_back();
}

void BodyEmitter::emitStatement(const Statement* statement) {
    const int mark = static_cast<int>(liveTemps_.size());
    line_ = statement->span.line;

    switch (statement->nodeKind()) {
        case NodeKind::DefineStatement: {
            const auto* define = static_cast<const DefineStatement*>(statement);
            const Type& type = gen_.typeOf(define->type);
            const auto name = declareLocal(define->name, type);

            if (define->initializer) {
                emitInto(define->initializer.get(), name, type);
            } else {
                add("assign", {id(name), CodeGenerator::zeroValue(type)});
            }
            break;
        }

        case NodeKind::AssignStatement:
            emitAssign(*static_cast<const AssignStatement*>(statement));
            break;

        case NodeKind::ExpressionStatement: {
            const auto* expr = static_cast<const ExpressionStatement*>(statement);
            emitDiscarded(expr->expression.get());
            break;
        }

        case NodeKind::ReturnStatement: {
            const auto* ret = static_cast<const ReturnStatement*>(statement);
            if (!ret->value || returnType_.kind == TypeKind::None) {
                add("return", {noneValue()});
            } else {
                add("return", {valueAs(ret->value.get(), returnType_)});
            }
            break;
        }

        case NodeKind::IfStatement:
            emitIf(*static_cast<const IfStatement*>(statement));
            break;

        case NodeKind::WhileStatement:
            emitWhile(*static_cast<const WhileStatement*>(statement));
            break;

        default:
            break;
    }

    releaseTemps(mark);
}

void BodyEmitter::emitIf(const IfStatement& iff) {
    std::vector<int> toEnd;

    for (const auto& branch : iff.branches) {
        line_ = branch.condition->span.line;
        const auto condition = value(branch.condition.get());
        const int jumpPastBranch = add("jmpf", {condition, intValue(0)});

        emitBlock(branch.body);

        toEnd.push_back(add("jmp", {intValue(0)}));
        patchJump(jumpPastBranch, here());
    }

    if (!iff.elseBody.empty()) emitBlock(iff.elseBody);

    for (const int jump : toEnd) patchJump(jump, here());
}

void BodyEmitter::emitWhile(const WhileStatement& wh) {
    const int top = here();
    line_ = wh.condition->span.line;
    const auto condition = value(wh.condition.get());
    const int exit = add("jmpf", {condition, intValue(0)});

    emitBlock(wh.body);
    patchJump(add("jmp", {intValue(0)}), top);
    patchJump(exit, here());
}

void BodyEmitter::emitAssign(const AssignStatement& assign) {
    const Type& targetType = gen_.typeOf(assign.target.get());
    const Node* valueNode = assign.value.get();
    const auto op = compoundOperator(assign.op);

    switch (assign.target->nodeKind()) {
        case NodeKind::IdentifierExpression: {
            const auto* idNode = static_cast<const IdentifierExpression*>(assign.target.get());
            const auto slot = storageFor(*idNode);
            if (!slot) return;
            if (slot->isProperty) {
                if (!op) {
                    const auto stored = materialise(valueAs(valueNode, targetType), targetType);
                    add("propset", {id(slot->name), *slot->receiver, stored});
                    return;
                }
                const auto current = propertyGet(*slot, idNode);
                const auto result = binaryInto(std::nullopt, targetType, *op, current,
                                               valueAs(valueNode, targetType), assign.span);
                add("propset", {id(slot->name), *slot->receiver, materialise(result, targetType)});
                return;
            }

            if (!op) {
                emitInto(valueNode, slot->name, targetType);
                return;
            }
            binaryInto(slot->name, targetType, *op, id(slot->name),
                       valueAs(valueNode, targetType), assign.span);
            return;
        }

        case NodeKind::MemberExpression: {
            const auto* member = static_cast<const MemberExpression*>(assign.target.get());
            const Binding* binding = gen_.resolution_->bindingFor(member);
            if (!binding) {
                cannotEmit(*member);
                return;
            }

            if (binding->kind == BindingKind::StructMember) {
                if (!op) {
                    const auto stored = materialise(valueAs(valueNode, targetType), targetType);
                    add("struct_set", {value(member->target.get()), id(member->name), stored});
                    return;
                }
                const auto structValue = value(member->target.get());
                const auto newValue = [&] {
                    const auto current = allocTemp(targetType);
                    add("struct_get", {id(current), structValue, id(member->name)});
                    return binaryInto(std::nullopt, targetType, *op, id(current),
                                      valueAs(valueNode, targetType), assign.span);
                }();
                add("struct_set", {structValue, id(member->name), materialise(newValue, targetType)});
                return;
            }

            if (binding->kind == BindingKind::Property) {
                if (!op) {
                    const auto stored = materialise(valueAs(valueNode, targetType), targetType);
                    add("propset", {id(member->name), value(member->target.get()), stored});
                    return;
                }
                const auto receiver = value(member->target.get());
                const auto current = allocTemp(targetType);
                add("propget", {id(member->name), receiver, id(current)});
                const auto newValue = binaryInto(std::nullopt, targetType, *op, id(current),
                                                 valueAs(valueNode, targetType), assign.span);
                add("propset", {id(member->name), receiver, materialise(newValue, targetType)});
                return;
            }

            cannotEmit(*member);
            return;
        }

        case NodeKind::IndexExpression: {
            const auto* index = static_cast<const IndexExpression*>(assign.target.get());
            if (!op) {
                const auto stored = valueAs(valueNode, targetType);
                const auto target = value(index->target.get());
                const auto subscript = valueAs(index->index.get(), Type::int_());
                add("array_setelement", {target, subscript, stored});
                return;
            }

            const auto array = value(index->target.get());
            const auto subscript = valueAs(index->index.get(), Type::int_());
            const auto current = allocTemp(targetType);
            add("array_getelement", {id(current), array, subscript});
            const auto newValue = binaryInto(std::nullopt, targetType, *op, id(current),
                                             valueAs(valueNode, targetType), assign.span);
            add("array_setelement", {array, subscript, newValue});
            return;
        }

        default:
            cannotEmit(*assign.target);
            return;
    }
}

std::optional<TokenKind> BodyEmitter::compoundOperator(TokenKind assignOperator) {
    switch (assignOperator) {
        case TokenKind::PlusAssign: return TokenKind::Plus;
        case TokenKind::MinusAssign: return TokenKind::Minus;
        case TokenKind::StarAssign: return TokenKind::Star;
        case TokenKind::SlashAssign: return TokenKind::Slash;
        case TokenKind::PercentAssign: return TokenKind::Percent;
        default: return std::nullopt;
    }
}

void BodyEmitter::emitDiscarded(const Node* expression) {
    const auto* call = dynamic_cast<const CallExpression*>(expression);
    if (!call) {
        value(expression);
        return;
    }

    const Binding* callBinding = gen_.resolution_->bindingFor(call);
    if (!callBinding) callBinding = gen_.resolution_->bindingFor(call->callee.get());
    if (callBinding) {
        if (const auto excluded = gen_.excludedBy(*callBinding)) {
            const std::string target = callBinding->owner
                ? (callBinding->owner->name + "." + callBinding->name)
                : callBinding->name;
            gen_.warn(DiagnosticCode::ReleaseDebugCall,
                      "Release mode stripped " + *excluded + " call '" + target + "'.",
                      call->span);
            return;
        }
    }

    const Type& type = gen_.typeOf(call);
    if (type.kind == TypeKind::None) {
        emitCall(*call, noneVar());
        return;
    }
    emitCall(*call, allocTemp(type));
}

}

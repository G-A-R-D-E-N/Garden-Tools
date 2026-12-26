#include <fo4/papyrus/ast.hpp>
#include "codegen_detail.hpp"
#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <fo4/papyrus/parser.hpp>
#include <memory>
#include <string_view>
#include <vector>

namespace fo4::papyrus {

std::vector<Diagnostic> declarationCheck(const Script& script) {
    std::vector<Diagnostic> problems;
    const auto keyOf = [](const Declaration& declaration) -> std::string {
        const auto* ev = dynamic_cast<const EventDecl*>(&declaration);
        if (ev && ev->remoteObjectType && !ev->remoteObjectType->empty()) {
            return *ev->remoteObjectType + "." + ev->name;
        }
        return declaration.name;
    };

    const auto unique = [&](const std::vector<const Declaration*>& declarations, const std::string& kind,
                            const std::string& scope) {
        std::map<std::string, const Declaration*, std::less<>> seen;
        std::vector<const Declaration*> ordered = declarations;
        std::stable_sort(ordered.begin(), ordered.end(),
                         [](const Declaration* a, const Declaration* b) {
                             return a->nameSpan.start < b->nameSpan.start;
                         });
        for (const Declaration* declaration : ordered) {
            if (declaration->name.empty()) continue;
            const auto displayKey = keyOf(*declaration);
            const auto key = codegen_detail::lower(displayKey);
            const auto existing = seen.find(key);
            if (existing != seen.end()) {
                problems.push_back(Diagnostic{
                    DiagnosticCode::DuplicateDeclaration, Severity::Error,
                    "'" + displayKey + "' is already declared as a " + kind + " in " + scope +
                        ", on line " + std::to_string(existing->second->nameSpan.line) +
                        ". Papyrus has no overloading, so the two cannot both exist.",
                    declaration->nameSpan, script.filePath});
                continue;
            }
            seen.emplace(key, declaration);
        }
    };

    {
        std::vector<const Declaration*> members;
        for (const auto& fn : script.functions) members.push_back(&fn);
        for (const auto& ev : script.events) members.push_back(&ev);
        unique(members, "function or event", "the empty state");
    }
    for (const auto& state : script.states) {
        std::vector<const Declaration*> members;
        for (const auto& fn : state.functions) members.push_back(&fn);
        for (const auto& ev : state.events) members.push_back(&ev);
        unique(members, "function or event", "state '" + state.name + "'");
    }
    {
        std::vector<const Declaration*> members;
        for (const auto& v : script.variables) members.push_back(&v);
        unique(members, "variable", "this script");
    }
    {
        std::vector<const Declaration*> members;
        for (const auto& p : script.properties) members.push_back(&p);
        unique(members, "property", "this script");
    }
    {
        std::vector<const Declaration*> members;
        for (const auto& s : script.structs) members.push_back(&s);
        unique(members, "struct", "this script");
    }
    {
        std::vector<const Declaration*> members;
        for (const auto& s : script.states) members.push_back(&s);
        unique(members, "state", "this script");
    }
    {
        std::vector<const Declaration*> members;
        for (const auto& c : script.customEvents) members.push_back(&c);
        unique(members, "custom event", "this script");
    }
    {
        struct Entry {
            const Declaration* declaration;
            std::string kind;
            std::string scope;
        };
        std::vector<Entry> members;
        for (const auto& v : script.variables) members.push_back({&v, "variable", "this script"});
        for (const auto& p : script.properties) members.push_back({&p, "property", "this script"});
        for (const auto& fn : script.functions) {
            members.push_back({&fn, "function or event", "the empty state"});
        }
        for (const auto& ev : script.events) {
            members.push_back({&ev, "function or event", "the empty state"});
        }
        for (const auto& state : script.states) {
            for (const auto& fn : state.functions) {
                members.push_back({&fn, "function or event", "state '" + state.name + "'"});
            }
            for (const auto& ev : state.events) {
                members.push_back({&ev, "function or event", "state '" + state.name + "'"});
            }
        }
        std::stable_sort(members.begin(), members.end(), [](const Entry& a, const Entry& b) {
            return a.declaration->nameSpan.start < b.declaration->nameSpan.start;
        });
        std::map<std::string, Entry, std::less<>> seen;
        for (const auto& entry : members) {
            if (entry.declaration->name.empty()) continue;
            const auto key = codegen_detail::lower(keyOf(*entry.declaration));
            const auto existing = seen.find(key);
            if (existing != seen.end()) {
                if (existing->second.kind == entry.kind) continue;
                problems.push_back(Diagnostic{
                    DiagnosticCode::DuplicateDeclaration, Severity::Warning,
                    "'" + keyOf(*entry.declaration) + "' is already declared as a " +
                        existing->second.kind + " in " + existing->second.scope + ", on line " +
                        std::to_string(existing->second.declaration->nameSpan.line) + ". A " +
                        existing->second.kind + " and a " + entry.kind +
                        " share one name, so bare-name resolution binds the first and the second "
                        "may be unreachable. The Creation Kit's behaviour here is not verified.",
                    entry.declaration->nameSpan, script.filePath});
                continue;
            }
            seen.emplace(key, entry);
        }
    }
    return problems;
}

}

namespace fo4::papyrus {

bool Parser::isBlockTerminator(TokenKind candidate) {
    switch (candidate) {
        case TokenKind::EndFunction:
        case TokenKind::EndEvent:
        case TokenKind::EndIf:
        case TokenKind::EndWhile:
        case TokenKind::Else:
        case TokenKind::ElseIf:
        case TokenKind::EndProperty:
        case TokenKind::EndState:
        case TokenKind::EndStruct:
        case TokenKind::EndGroup:
        case TokenKind::EndOfFile:
            return true;
        default:
            return false;
    }
}

std::vector<StatementPtr> Parser::parseBlock(TokenKind terminator) {
    std::vector<StatementPtr> body;
    if (blockDepth_ >= kMaxBlockDepth) {
        diagnostics_.report(DiagnosticCode::UnexpectedToken, "Block nesting exceeds maximum depth.", current().span);
        return body;
    }
    ++blockDepth_;
    struct Leave {
        int& depth;
        ~Leave() { --depth; }
    } leave{blockDepth_};
    while (true) {
        skipNewlines();
        if (atEnd()) return body;
        if (isBlockTerminator(kind())) return body;
        if (kind() == terminator) return body;

        const auto before = index_;
        auto statement = parseStatement();
        if (statement) body.push_back(std::move(statement));
        if (index_ == before) advance();
    }
}

StatementPtr Parser::parseStatement() {
    switch (kind()) {
        case TokenKind::If:
            return parseIf();
        case TokenKind::While:
            return parseWhile();
        case TokenKind::Return:
            return parseReturn();
        default:
            break;
    }

    StatementPtr define;
    if (tryParseDefine(define)) return define;

    auto expression = parseExpression();
    if (isAssignmentOperator(kind())) {
        const auto op = advance();
        auto value = parseExpression();
        auto assign = std::make_unique<AssignStatement>();
        assign->target = std::move(expression);
        assign->op = op.kind;
        assign->value = std::move(value);
        assign->span = assign->target->span.to(assign->value->span);
        expectEndOfLine();
        return assign;
    }

    auto statement = std::make_unique<ExpressionStatement>();
    statement->expression = std::move(expression);
    statement->span = statement->expression->span;
    expectEndOfLine();
    return statement;
}

bool Parser::isAssignmentOperator(TokenKind candidate) {
    switch (candidate) {
        case TokenKind::Assign:
        case TokenKind::PlusAssign:
        case TokenKind::MinusAssign:
        case TokenKind::StarAssign:
        case TokenKind::SlashAssign:
        case TokenKind::PercentAssign:
            return true;
        default:
            return false;
    }
}

bool Parser::tryParseDefine(StatementPtr& statement) {
    if (!isTypeStart(kind())) return false;

    const auto save = index_;
    const auto savedDiagnostics = diagnostics_.items().size();

    auto type = parseType();
    if (kind() != TokenKind::Identifier) {
        index_ = save;
        diagnostics_.truncateTo(savedDiagnostics);
        return false;
    }

    const auto name = advance();
    auto define = std::make_unique<DefineStatement>();
    define->type = std::move(type);
    define->name = name.text;
    define->nameSpan = name.span;
    define->span = define->type.span.to(name.span);
    if (match(TokenKind::Assign)) {
        define->initializer = parseExpression();
        define->span = define->span.to(define->initializer->span);
    }
    parseFlags(define->flags);
    expectEndOfLine();
    statement = std::move(define);
    return true;
}

StatementPtr Parser::parseIf() {
    const auto keyword = advance();
    auto statement = std::make_unique<IfStatement>();

    auto condition = parseExpression();
    expectEndOfLine();
    IfBranch branch;
    branch.condition = std::move(condition);
    branch.body = parseBlock(TokenKind::EndOfFile);
    branch.span = branch.condition->span.to(
        branch.body.empty() ? branch.condition->span : branch.body.back()->span);
    statement->branches.push_back(std::move(branch));

    while (kind() == TokenKind::ElseIf) {
        advance();
        auto elseCondition = parseExpression();
        expectEndOfLine();
        IfBranch elseBranch;
        elseBranch.condition = std::move(elseCondition);
        elseBranch.body = parseBlock(TokenKind::EndOfFile);
        elseBranch.span = elseBranch.condition->span.to(
            elseBranch.body.empty() ? elseBranch.condition->span : elseBranch.body.back()->span);
        statement->branches.push_back(std::move(elseBranch));
    }

    if (kind() == TokenKind::Else) {
        advance();
        expectEndOfLine();
        statement->elseBody = parseBlock(TokenKind::EndOfFile);
    }

    const auto end = expectBlockEnd(TokenKind::EndIf, "EndIf", keyword.span);
    statement->span = keyword.span.to(end);
    return statement;
}

StatementPtr Parser::parseWhile() {
    const auto keyword = advance();
    auto statement = std::make_unique<WhileStatement>();
    statement->condition = parseExpression();
    expectEndOfLine();
    statement->body = parseBlock(TokenKind::EndOfFile);
    const auto end = expectBlockEnd(TokenKind::EndWhile, "EndWhile", keyword.span);
    statement->span = keyword.span.to(end);
    return statement;
}

StatementPtr Parser::parseReturn() {
    const auto keyword = advance();
    auto statement = std::make_unique<ReturnStatement>();
    statement->span = keyword.span;
    if (kind() != TokenKind::Newline && !atEnd()) {
        statement->value = parseExpression();
        statement->span = keyword.span.to(statement->value->span);
    }
    expectEndOfLine();
    return statement;
}

}

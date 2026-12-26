#pragma once

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/papyrus/parser.hpp"

namespace fo4::graph {

enum class GraphSeverity { Warning, Error };

struct GraphDiagnostic {
    std::string code;
    GraphSeverity severity{GraphSeverity::Error};
    std::string message;
    std::optional<std::string> nodeId;
    std::optional<std::string> pinId;
    std::optional<std::string> wireId;
    std::vector<std::string> relatedNodes;
    int sourceLine{0};
    std::optional<std::string> papyrusCode;

    std::string toString() const {
        std::string where;
        if (nodeId) {
            where = " [" + *nodeId;
            if (pinId) where += ":" + *pinId;
            where += "]";
        }
        const auto kind = severity == GraphSeverity::Error ? "Error" : "Warning";
        return code + " " + kind + ": " + message + where;
    }
};

inline GraphDiagnostic errorDiagnostic(std::string code, std::string message,
                                       std::optional<std::string> nodeId = std::nullopt,
                                       std::optional<std::string> pinId = std::nullopt) {
    return GraphDiagnostic{std::move(code), GraphSeverity::Error, std::move(message),
                           std::move(nodeId), std::move(pinId), std::nullopt, {}, 0, std::nullopt};
}

inline GraphDiagnostic warningDiagnostic(std::string code, std::string message,
                                         std::optional<std::string> nodeId = std::nullopt,
                                         std::optional<std::string> pinId = std::nullopt) {
    return GraphDiagnostic{std::move(code), GraphSeverity::Warning, std::move(message),
                           std::move(nodeId), std::move(pinId), std::nullopt, {}, 0, std::nullopt};
}

namespace codes {
inline constexpr std::string_view kUnsupportedSchema = "GRA0001";
inline constexpr std::string_view kMalformedDocument = "GRA0002";

inline constexpr std::string_view kIncompatibleWireType = "GRA0010";
inline constexpr std::string_view kNarrowingWireNeedsCast = "GRA0011";
inline constexpr std::string_view kWireDirection = "GRA0012";
inline constexpr std::string_view kMultipleDataSources = "GRA0013";
inline constexpr std::string_view kMultipleExecSuccessors = "GRA0014";
inline constexpr std::string_view kJaggedArray = "GRA0015";
inline constexpr std::string_view kPinKindMismatch = "GRA0016";
inline constexpr std::string_view kDanglingWire = "GRA0017";

inline constexpr std::string_view kExecCycle = "GRA0020";
inline constexpr std::string_view kDataCycle = "GRA0021";
inline constexpr std::string_view kUnreachableExec = "GRA0022";
inline constexpr std::string_view kUnstructuredFlow = "GRA0023";
inline constexpr std::string_view kNoEntryNodes = "GRA0024";
inline constexpr std::string_view kLoopExitOutsideLoop = "GRA0025";

inline constexpr std::string_view kMissingRequiredInput = "GRA0030";
inline constexpr std::string_view kUndeclaredReference = "GRA0031";
inline constexpr std::string_view kDuplicateVariableName = "GRA0032";
inline constexpr std::string_view kUnknownCallTarget = "GRA0033";
inline constexpr std::string_view kArgumentCount = "GRA0034";
inline constexpr std::string_view kUnknownStructMember = "GRA0035";
inline constexpr std::string_view kUnknownNodeDefinition = "GRA0036";
inline constexpr std::string_view kDuplicateDeclaration = "GRA0037";
inline constexpr std::string_view kInvalidScriptHeader = "GRA0038";
inline constexpr std::string_view kUnconnectedSelf = "GRA0039";

inline constexpr std::string_view kNotAllPathsReturn = "GRA0040";
inline constexpr std::string_view kUseBeforeAssignment = "GRA0041";
inline constexpr std::string_view kReturnValueMissing = "GRA0042";
inline constexpr std::string_view kReturnValueUnexpected = "GRA0043";
inline constexpr std::string_view kLoopConditionFromLoopBody = "GRA0044";
inline constexpr std::string_view kOrphanNode = "GRA0045";

inline constexpr std::string_view kDuplicateNativeBinding = "GRA0050";
inline constexpr std::string_view kNativeArityUnsupported = "GRA0051";
inline constexpr std::string_view kUnmappedNativeType = "GRA0052";
inline constexpr std::string_view kNativeVersionMismatch = "GRA0053";
inline constexpr std::string_view kInvalidBindingName = "GRA0054";
inline constexpr std::string_view kStructOwnerMismatch = "GRA0055";
inline constexpr std::string_view kNoModules = "GRA0056";

inline constexpr std::string_view kInternalEmitterFault = "GRA0900";
}

}

namespace fo4::graph::ir {

struct IrNode {
    std::optional<std::string> nodeId;
    std::optional<std::string> pinId;
    virtual ~IrNode() = default;
};

struct IrExpression : IrNode {
    std::string typeName;
    bool isArray{false};
};

struct IrLiteral : IrExpression {
    std::string text;
};

struct IrName : IrExpression {
    std::string name;
};

struct IrSelf : IrExpression {};

struct IrParent : IrExpression {};

struct IrMember : IrExpression {
    std::shared_ptr<IrExpression> target;
    std::string name;
};

struct IrIndex : IrExpression {
    std::shared_ptr<IrExpression> target;
    std::shared_ptr<IrExpression> index;
};

struct IrArgument {
    std::shared_ptr<IrExpression> value;
    std::optional<std::string> name;
};

struct IrCall : IrExpression {
    std::shared_ptr<IrExpression> receiver;
    std::string name;
    std::vector<IrArgument> arguments;
    bool isGlobal{false};
};

struct IrUnary : IrExpression {
    std::string op;
    std::shared_ptr<IrExpression> operand;
};

struct IrBinary : IrExpression {
    std::string op;
    std::shared_ptr<IrExpression> left;
    std::shared_ptr<IrExpression> right;
};

struct IrCast : IrExpression {
    std::shared_ptr<IrExpression> value;
    std::string targetType;
    bool targetIsArray{false};
};

struct IrTypeCheck : IrExpression {
    std::shared_ptr<IrExpression> value;
    std::string targetType;
    bool targetIsArray{false};
};

struct IrNewArray : IrExpression {
    std::string elementType;
    std::shared_ptr<IrExpression> size;
};

struct IrNewStruct : IrExpression {
    std::string structName;
};

struct IrStatement : IrNode {};

struct IrDefine : IrStatement {
    std::string name;
    std::string typeName;
    bool isArray{false};
    std::shared_ptr<IrExpression> value;
};

struct IrAssign : IrStatement {
    std::shared_ptr<IrExpression> target;
    std::shared_ptr<IrExpression> value;
};

struct IrExpressionStatement : IrStatement {
    std::shared_ptr<IrExpression> expression;
};

struct IrReturn : IrStatement {
    std::shared_ptr<IrExpression> value;
};

struct IrBranch {
    std::shared_ptr<IrExpression> condition;
    std::vector<std::shared_ptr<IrStatement>> body;
};

struct IrIf : IrStatement {
    std::vector<IrBranch> branches;
    std::vector<std::shared_ptr<IrStatement>> elseBody;
};

struct IrWhile : IrStatement {
    std::shared_ptr<IrExpression> condition;
    std::vector<std::shared_ptr<IrStatement>> body;
};

struct IrParameter {
    std::string name;
    std::string typeName;
    bool isArray{false};
    std::optional<std::string> defaultText;
};

struct IrLocal {
    std::string name;
    std::string typeName;
    bool isArray{false};
};

struct IrCallable {
    std::string name;
    std::string entryNodeId;
    bool isEvent{false};
    bool isGlobal{false};
    std::optional<std::string> remoteObjectType;
    std::optional<std::string> stateName;
    std::optional<std::string> returnTypeName;
    bool returnIsArray{false};
    std::vector<IrParameter> parameters;
    std::vector<IrLocal> locals;
    std::vector<std::shared_ptr<IrStatement>> body;
};

struct IrProperty {
    std::string name;
    std::string typeName;
    bool isArray{false};
    std::vector<std::string> flags;
    std::optional<std::string> initialText;
};

struct IrVariable {
    std::string name;
    std::string typeName;
    bool isArray{false};
    std::vector<std::string> flags;
    std::optional<std::string> initialText;
};

struct IrStructMember {
    std::string name;
    std::string typeName;
    bool isArray{false};
};

struct IrStruct {
    std::string name;
    std::vector<IrStructMember> members;
};

struct IrScript {
    std::string name;
    std::optional<std::string> extends;
    std::vector<std::string> flags;
    std::vector<std::string> imports;
    std::optional<std::string> docComment;
    std::vector<IrStruct> structs;
    std::vector<IrVariable> variables;
    std::vector<IrProperty> properties;
    std::vector<IrCallable> callables;
    std::optional<std::string> autoState;
    std::vector<std::string> customEvents;
};

}

namespace fo4::graph {

class GraphNameTable {
public:
    GraphNameTable(papyrus::ScriptIndex* index = nullptr, const papyrus::Script* owner = nullptr);

    void reserve(std::string_view name);
    bool isReserved(std::string_view name) const;

    std::string allocate(std::string_view hint);

    static std::string clean(std::string_view hint);

private:
    std::set<std::string, std::less<>> taken_;
};

}

namespace fo4::graph::irJson {

std::string serialize(const ir::IrScript& script, bool indented = true);

}

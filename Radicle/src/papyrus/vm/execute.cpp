#include "fo4/papyrus/value.hpp"

#include "fo4/papyrus/runtime.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// --- Merged from vm/execute.cpp ---
namespace fo4::papyrus {
namespace {

bool isNoneIdentifier(const pex::PexValue& operand) {
    return operand.type == pex::PexValueType::None ||
           (operand.type == pex::PexValueType::Identifier && sameName(operand.str, "::NoneVar"));
}

bool isMemberName(const pex::PexValue& operand) {
    return operand.type == pex::PexValueType::String || operand.type == pex::PexValueType::Identifier;
}

}

Status Interpreter::execute(const pex::PexInstruction& instruction, Frame& frame,
                            std::size_t& next) {
    const std::size_t opcodeCount =
        sizeof(pex::PexFile::kOpCodes) / sizeof(pex::PexFile::kOpCodes[0]);
    if (static_cast<std::size_t>(instruction.opCode) >= opcodeCount) {
        return Status::UnknownOpcode;
    }
    const pex::PexFile::OpMeta& meta = pex::PexFile::kOpCodes[instruction.opCode];
    if (!instruction.mnemonic.empty() && instruction.mnemonic != meta.name) {
        return Status::UnknownOpcode;
    }
    if (instruction.args.size() < static_cast<std::size_t>(meta.args)) {
        return Status::StackUnderflow;
    }
    const char* op = meta.name;

    auto jumpTo = [&frame, &next](std::int32_t offset) -> Status {
        const std::int64_t target =
            static_cast<std::int64_t>(frame.ip) + static_cast<std::int64_t>(offset);
        if (target < 0 || target > static_cast<std::int64_t>(frame.function->instructions.size())) {
            return Status::BadJumpTarget;
        }
        next = static_cast<std::size_t>(target);
        return Status::Ok;
    };

    auto findProperty = [this](const pex::PexObject* start, const std::string& name,
                               const pex::PexObject*& owner) -> const pex::PexProperty* {
        const pex::PexObject* current = start;
        for (int hop = 0; current != nullptr && hop < kMaxInheritanceHops; ++hop) {
            for (const pex::PexProperty& property : current->properties) {
                if (sameName(property.name, name)) {
                    owner = current;
                    return &property;
                }
            }
            if (current->parentClassName.empty()) return nullptr;
            current = host_.findObject(current->parentClassName);
        }
        return nullptr;
    };

    if (std::strcmp(op, "nop") == 0) return Status::Ok;

    if (std::strcmp(op, "jmp") == 0) {
        std::int32_t offset = 0;
        const Status status = readIntegerOperand(frame, instruction.args[0], offset);
        if (status != Status::Ok) return status;
        return jumpTo(offset);
    }
    if (std::strcmp(op, "jmpt") == 0 || std::strcmp(op, "jmpf") == 0) {
        const bool jumpOnTrue = std::strcmp(op, "jmpt") == 0;
        bool condition = false;
        Status status = readBoolOperand(frame, instruction.args[0], condition);
        if (status != Status::Ok) return status;
        if (condition != jumpOnTrue) return Status::Ok;
        std::int32_t offset = 0;
        status = readIntegerOperand(frame, instruction.args[1], offset);
        if (status != Status::Ok) return status;
        return jumpTo(offset);
    }

    if (std::strcmp(op, "return") == 0) {
        Value value;
        if (!isNoneIdentifier(instruction.args[0])) {
            const Status readStatus = readOperand(frame, instruction.args[0], value);
            if (readStatus != Status::Ok) return readStatus;
        }
        Value coerced;
        const Status coerceStatus = coerce(value, frame.function->returnType, coerced);
        if (coerceStatus != Status::Ok) return coerceStatus;
        returnValue_ = coerced;
        hasReturn_ = true;
        return Status::Ok;
    }

    if (std::strcmp(op, "callmethod") == 0 || std::strcmp(op, "callstatic") == 0 ||
        std::strcmp(op, "callparent") == 0) {
        std::vector<Value> callArgs;
        const std::size_t firstArgument =
            std::strcmp(op, "callparent") == 0 ? std::size_t{2} : std::size_t{3};
        for (std::size_t i = firstArgument; i < instruction.args.size(); ++i) {
            Value argument;
            const Status status = readOperand(frame, instruction.args[i], argument);
            if (status != Status::Ok) return status;
            callArgs.push_back(std::move(argument));
        }

        if (std::strcmp(op, "callmethod") == 0) {
            Value receiver;
            const Status status = readOperand(frame, instruction.args[1], receiver);
            if (status != Status::Ok) return status;
            if (isNoneLike(receiver)) {
                return noneReceiver(frame, instruction.args[0].str, callArgs, instruction.args[2]);
            }
            if (receiver.type != ValueType::Object) return Status::NullObject;
            const pex::PexObject* script = host_.findObject(receiver.object->type);
            return invoke(frame, receiver, script, host_.getState(*receiver.object), receiver.object->type,
                          instruction.args[0].str, instruction.args[2], callArgs);
        }
        if (std::strcmp(op, "callstatic") == 0) {
            const std::string scriptName = instruction.args[0].str;
            const pex::PexObject* script = host_.findObject(scriptName);
            const std::string state = script == nullptr ? std::string() : script->autoStateName;
            const Value self =
                script == nullptr ? noneValue() : objectValue(0, script->name, state);
            return invoke(frame, self, script, state, scriptName, instruction.args[1].str,
                          instruction.args[2], callArgs);
        }
        const pex::PexObject* parent = nullptr;
        std::string parentName;
        if (frame.object != nullptr) {
            parentName = frame.object->parentClassName;
            if (!parentName.empty()) parent = host_.findObject(parentName);
        }
        const std::string callState =
            frame.self.type == ValueType::Object && frame.self.object != nullptr
                ? host_.getState(*frame.self.object)
                : frame.state;
        return invoke(frame, frame.self, parent, callState, parentName, instruction.args[0].str,
                      instruction.args[1], callArgs);
    }

    if (std::strcmp(op, "propget") == 0 || std::strcmp(op, "propset") == 0) {
        const bool isGetter = std::strcmp(op, "propget") == 0;
        Value receiver;
        Status status = readOperand(frame, instruction.args[1], receiver);
        if (status != Status::Ok) return status;
        if (isNoneLike(receiver)) {
            return noneReceiver(frame, instruction.args[0].str, {},
                                isGetter ? instruction.args[2] : pex::PexValue{});
        }
        if (receiver.type != ValueType::Object) return Status::NullObject;
        const pex::PexObject* script = host_.findObject(receiver.object->type);
        const pex::PexObject* owner = nullptr;
        const pex::PexProperty* property = findProperty(script, instruction.args[0].str, owner);

        Value operand;
        if (!isGetter) {
            status = readOperand(frame, instruction.args[2], operand);
            if (status != Status::Ok) return status;
        }

        if (!isGetter && property != nullptr && !property->canWrite()) {
            return Status::HostError;
        }

        if (property != nullptr && property->isAutoVar()) {
            Status autoStatus = Status::Ok;
            if (isGetter) {
                Value stored;
                if (host_.getVariable(*receiver.object, property->autoVarName, stored, autoStatus)) {
                    return storeResult(frame, instruction.args[2], stored);
                }
            } else {
                const pex::PexVariable* backing = findVariable(owner, property->autoVarName);
                if ((owner != nullptr && owner->isConst) || (backing != nullptr && backing->isConst)) {
                    return Status::HostError;
                }
                const std::string targetType =
                    !property->type.empty() ? property->type : (backing != nullptr ? backing->type : std::string());
                Value coerced;
                const Status coerceStatus = coerce(operand, targetType, coerced);
                if (coerceStatus != Status::Ok) return coerceStatus;
                operand = std::move(coerced);
                if (host_.setVariable(*receiver.object, property->autoVarName, operand, autoStatus)) {
                    return Status::Ok;
                }
            }
        }
        if (property != nullptr) {
            if (isGetter && property->readHandler.has_value() && !property->readHandler->isNative) {
                return pushFrame(owner, *property->readHandler, receiver.object->state, receiver,
                                 instruction.args[2], {});
            }
            if (!isGetter && property->writeHandler.has_value() &&
                !property->writeHandler->isNative) {
                return pushFrame(owner, *property->writeHandler, receiver.object->state, receiver,
                                 pex::PexValue{}, {operand});
            }
        }

        Status hostStatus = Status::Ok;
        if (isGetter) {
            Value out;
            if (host_.getProperty(*receiver.object, instruction.args[0].str, out, hostStatus)) {
                return storeResult(frame, instruction.args[2], out);
            }
            if (hostStatus == Status::UnknownIdentifier && (receiver.object->handle & kEngineHandleBit) == 0 &&
                property != nullptr && property->isAutoVar()) {
                if (const pex::PexVariable* backing = findVariable(owner, property->autoVarName)) {
                    Value initial = defaultValueFor(backing->type);
                    if (backing->defaultValue.has_value()) {
                        Value literal;
                        status = readOperand(frame, *backing->defaultValue, literal);
                        if (status != Status::Ok) return status;
                        status = coerce(literal, backing->type, initial);
                        if (status != Status::Ok) return status;
                    } else if (initial.type == ValueType::Array) {
                        auto array = std::make_shared<Array>();
                        array->elementTypeName = arrayElementTypeName(backing->type);
                        array->elementType = declaredValueType(array->elementTypeName);
                        initial = arrayValue(std::move(array));
                        Status writeStatus = Status::Ok;
                        if (!host_.setVariable(*receiver.object, property->autoVarName, initial, writeStatus)) {
                            return writeStatus == Status::Ok ? Status::UnknownIdentifier : writeStatus;
                        }
                    }
                    return storeResult(frame, instruction.args[2], initial);
                }
            }
        } else if (host_.setProperty(*receiver.object, instruction.args[0].str, operand, hostStatus)) {
            return Status::Ok;
        }
        return hostStatus == Status::Ok ? Status::UnknownIdentifier : hostStatus;
    }

    if (std::strcmp(op, "array_setelement") == 0 || std::strcmp(op, "array_add") == 0 ||
        std::strcmp(op, "array_insert") == 0 || std::strcmp(op, "array_remove") == 0) {
        Value array;
        Value first;
        Value second;
        const Status status = readPair(frame, instruction.args[1], instruction.args[2], first, second);
        if (status != Status::Ok) return status;
        const Status arrayStatus = readOperand(frame, instruction.args[0], array);
        if (arrayStatus != Status::Ok) return arrayStatus;

        Status arrayOpStatus = Status::Ok;
        if (std::strcmp(op, "array_setelement") == 0) {
            arrayOpStatus = arraySetElement(array, first, second);
        } else if (std::strcmp(op, "array_add") == 0) {
            arrayOpStatus = arrayAdd(array, first, second, limits_.maxArrayLength);
        } else if (std::strcmp(op, "array_insert") == 0) {
            arrayOpStatus = arrayInsert(array, first, second, limits_.maxArrayLength);
        } else {
            arrayOpStatus = arrayRemove(array, first, second);
        }
        if (arrayOpStatus == Status::NullArray || arrayOpStatus == Status::IndexOutOfRange) {
            reportUnbound(frame, NativeCall{array, "Array", op, {first, second}, false}, false);
            return Status::Ok;
        }
        return arrayOpStatus;
    }
    if (std::strcmp(op, "array_removelast") == 0) {
        Value array;
        const Status status = readOperand(frame, instruction.args[0], array);
        if (status != Status::Ok) return status;
        const Status arrayOpStatus = arrayRemoveLast(array);
        if (arrayOpStatus == Status::NullArray || arrayOpStatus == Status::IndexOutOfRange) {
            reportUnbound(frame, NativeCall{array, "Array", op, {}, false}, false);
            return Status::Ok;
        }
        return arrayOpStatus;
    }
    if (std::strcmp(op, "array_clear") == 0) {
        Value array;
        const Status status = readOperand(frame, instruction.args[0], array);
        if (status != Status::Ok) return status;
        const Status arrayOpStatus = arrayClear(array);
        if (arrayOpStatus == Status::NullArray) {
            reportUnbound(frame, NativeCall{array, "Array", op, {}, false}, false);
            return Status::Ok;
        }
        return arrayOpStatus;
    }

    if (std::strcmp(op, "array_findelement") == 0 || std::strcmp(op, "array_rfindelement") == 0) {
        const bool reverse = std::strcmp(op, "array_rfindelement") == 0;
        Value array;
        Value wanted;
        Value start;
        Status status = readOperand(frame, instruction.args[0], array);
        if (status != Status::Ok) return status;
        status = readOperand(frame, instruction.args[2], wanted);
        if (status != Status::Ok) return status;
        status = readOperand(frame, instruction.args[3], start);
        if (status != Status::Ok) return status;
        Value found;
        status = arrayFindElement(array, wanted, start, reverse, found);
        if (status != Status::Ok) return status;
        return storeResult(frame, instruction.args[1], found);
    }

    if (std::strcmp(op, "struct_create") == 0) {
        const std::string declared = declaredOperandType(frame, instruction.args[0]);
        Value created;
        const Status status = makeStruct(frame.object, declared, created);
        if (status != Status::Ok) return status;
        return storeResult(frame, instruction.args[0], created);
    }
    if (std::strcmp(op, "struct_get") == 0) {
        if (!isMemberName(instruction.args[2])) return Status::TypeMismatch;
        return structGet(frame, instruction.args[0], instruction.args[1], instruction.args[2].str);
    }
    if (std::strcmp(op, "struct_set") == 0) {
        if (!isMemberName(instruction.args[1])) return Status::TypeMismatch;
        return structSet(frame, instruction.args[0], instruction.args[1].str, instruction.args[2]);
    }
    if (std::strcmp(op, "array_findstruct") == 0 ||
        std::strcmp(op, "array_rfindstruct") == 0) {
        return findStructInArray(frame, instruction, std::strcmp(op, "array_rfindstruct") == 0);
    }
    if (std::strcmp(op, "array_getallmatchingstructs") == 0) {
        return getAllMatchingStructsInArray(frame, instruction);
    }

    if (std::strcmp(op, "is") == 0) {
        Value subject;
        const Status status = readOperand(frame, instruction.args[1], subject);
        if (status != Status::Ok) return status;
        if (subject.type != ValueType::Object && !isNoneLike(subject)) return Status::TypeMismatch;
        const std::string target = instruction.args[2].str;
        bool result = false;
        if (subject.type == ValueType::Object && subject.object != nullptr) {
            result = sameName(target, "ScriptObject") || isObjectOfType(subject, target);
        }
        return storeResult(frame, instruction.args[0], boolValue(result));
    }

    if (std::strcmp(op, "not") == 0 || std::strcmp(op, "ineg") == 0 ||
        std::strcmp(op, "fneg") == 0 || std::strcmp(op, "assign") == 0 ||
        std::strcmp(op, "cast") == 0 || std::strcmp(op, "array_create") == 0 ||
        std::strcmp(op, "array_length") == 0) {
        Value single;
        const Status status = readOperand(frame, instruction.args[1], single);
        if (status != Status::Ok) return status;

        if (std::strcmp(op, "not") == 0) {
            bool flag = false;
            const Status boolStatus = toBool(single, flag);
            if (boolStatus != Status::Ok) return boolStatus;
            return storeResult(frame, instruction.args[0], boolValue(!flag));
        }
        if (std::strcmp(op, "ineg") == 0) {
            if (single.type != ValueType::Integer) return Status::TypeMismatch;
            return storeResult(frame, instruction.args[0],
                               integerValue(static_cast<std::int32_t>(
                                   0u - static_cast<std::uint32_t>(single.integer))));
        }
        if (std::strcmp(op, "fneg") == 0) {
            if (single.type != ValueType::Float) return Status::TypeMismatch;
            return storeResult(frame, instruction.args[0], floatValue(-single.real));
        }
        if (std::strcmp(op, "assign") == 0) {
            return storeResult(frame, instruction.args[0], single);
        }
        if (std::strcmp(op, "cast") == 0) {
            Value converted;
            const Status castStatus =
                castTo(single, declaredOperandType(frame, instruction.args[1]),
                       declaredOperandType(frame, instruction.args[0]), converted);
            if (castStatus != Status::Ok) return castStatus;
            return storeResult(frame, instruction.args[0], converted);
        }
        if (std::strcmp(op, "array_create") == 0) {
            if (single.type != ValueType::Integer) return Status::TypeMismatch;
            const std::string declared = declaredOperandType(frame, instruction.args[0]);
            const std::string elementName = arrayElementTypeName(declared);
            Value created;
            const Status createStatus =
                arrayCreate(single, declaredValueType(elementName), elementName,
                            limits_.maxArrayLength, created);
            if (createStatus != Status::Ok) return createStatus;
            return storeResult(frame, instruction.args[0], created);
        }
        Value length;
        const Status lengthStatus = arrayLength(single, length);
        if (lengthStatus != Status::Ok) return lengthStatus;
        return storeResult(frame, instruction.args[0], length);
    }

    Value left;
    Value right;
    const Status pairStatus = readPair(frame, instruction.args[1], instruction.args[2], left, right);
    if (pairStatus != Status::Ok) return pairStatus;

    if (std::strcmp(op, "iadd") == 0 || std::strcmp(op, "isub") == 0 ||
        std::strcmp(op, "imul") == 0) {
        if (left.type != ValueType::Integer || right.type != ValueType::Integer) {
            return Status::TypeMismatch;
        }
        std::int32_t computed = 0;
        if (std::strcmp(op, "iadd") == 0) {
            computed = static_cast<std::int32_t>(static_cast<std::uint32_t>(left.integer) +
                                                 static_cast<std::uint32_t>(right.integer));
        } else if (std::strcmp(op, "isub") == 0) {
            computed = static_cast<std::int32_t>(static_cast<std::uint32_t>(left.integer) -
                                                 static_cast<std::uint32_t>(right.integer));
        } else {
            computed = static_cast<std::int32_t>(static_cast<std::uint32_t>(left.integer) *
                                                 static_cast<std::uint32_t>(right.integer));
        }
        return storeResult(frame, instruction.args[0], integerValue(computed));
    }

    if (std::strcmp(op, "idiv") == 0 || std::strcmp(op, "imod") == 0) {
        if (left.type != ValueType::Integer || right.type != ValueType::Integer) {
            return Status::TypeMismatch;
        }
        if (right.integer == 0) {
            reportUnbound(frame, NativeCall{noneValue(), "Math", op, {left, right}, false}, false);
            return storeResult(frame, instruction.args[0], integerValue(0));
        }
        const bool divide = std::strcmp(op, "idiv") == 0;
        std::int32_t computed = 0;
        if (left.integer == std::numeric_limits<std::int32_t>::min() && right.integer == -1) {
            computed = divide ? std::numeric_limits<std::int32_t>::min() : 0;
        } else {
            computed = divide ? left.integer / right.integer : left.integer % right.integer;
        }
        return storeResult(frame, instruction.args[0], integerValue(computed));
    }

    if (std::strcmp(op, "fadd") == 0 || std::strcmp(op, "fsub") == 0 ||
        std::strcmp(op, "fmul") == 0 || std::strcmp(op, "fdiv") == 0) {
        if (left.type != ValueType::Float || right.type != ValueType::Float) {
            return Status::TypeMismatch;
        }
        if (std::strcmp(op, "fdiv") == 0) {
            if (right.real == 0.0F) {
                reportUnbound(frame, NativeCall{noneValue(), "Math", op, {left, right}, false}, false);
                return storeResult(frame, instruction.args[0], floatValue(0.0F));
            }
            return storeResult(frame, instruction.args[0], floatValue(left.real / right.real));
        }
        if (std::strcmp(op, "fadd") == 0) {
            return storeResult(frame, instruction.args[0], floatValue(left.real + right.real));
        }
        if (std::strcmp(op, "fsub") == 0) {
            return storeResult(frame, instruction.args[0], floatValue(left.real - right.real));
        }
        return storeResult(frame, instruction.args[0], floatValue(left.real * right.real));
    }

    if (std::strcmp(op, "strcat") == 0) {
        Value leftText;
        Value rightText;
        if (!castScalar(left, ValueType::String, leftText) ||
            !castScalar(right, ValueType::String, rightText)) {
            return Status::TypeMismatch;
        }
        if (leftText.str.size() + rightText.str.size() > limits_.maxStringLength) {
            return Status::StringTooLong;
        }
        return storeResult(frame, instruction.args[0],
                           stringValue(leftText.str + rightText.str));
    }

    if (std::strcmp(op, "cmp_eq") == 0) {
        return storeResult(frame, instruction.args[0], boolValue(equalValues(left, right)));
    }
    if (std::strcmp(op, "cmp_lt") == 0 || std::strcmp(op, "cmp_lte") == 0 ||
        std::strcmp(op, "cmp_gt") == 0 || std::strcmp(op, "cmp_gte") == 0) {
        int order = 0;
        if (!orderValues(left, right, order)) return Status::TypeMismatch;
        bool result = false;
        if (std::strcmp(op, "cmp_lt") == 0) result = order < 0;
        if (std::strcmp(op, "cmp_lte") == 0) result = order <= 0;
        if (std::strcmp(op, "cmp_gt") == 0) result = order > 0;
        if (std::strcmp(op, "cmp_gte") == 0) result = order >= 0;
        return storeResult(frame, instruction.args[0], boolValue(result));
    }

    if (std::strcmp(op, "array_getelement") == 0) {
        Value element;
        const Status status = arrayGetElement(left, right, element);
        if (status == Status::NullArray || status == Status::IndexOutOfRange) {
            reportUnbound(frame, NativeCall{left, "Array", op, {right}, false}, false);
            return storeResult(frame, instruction.args[0],
                               defaultValueFor(declaredOperandType(frame, instruction.args[0])));
        }
        if (status != Status::Ok) return status;
        return storeResult(frame, instruction.args[0], element);
    }

    return Status::UnknownOpcode;
}

}

// --- Merged from vm/execution.cpp ---
namespace fo4::papyrus {

Result Interpreter::startFunction(const std::string& scriptName, const std::string& functionName,
                                  const std::vector<Value>& args, std::size_t sliceBudget) {
    instructions_ = 0;
    maxDepth_ = 0;
    firstError_ = Status::Ok;
    failureDetail_.clear();
    hasReturn_ = false;
    returnValue_ = Value{};
    result_ = Value{};
    frames_.clear();
    paused_ = false;
    latent_ = false;
    latentToken_ = 0;
    latentDestination_ = pex::PexValue{};
    sliceInstructions_ = 0;

    Result failed;
    const pex::PexObject* object = host_.findObject(scriptName);
    if (object == nullptr) {
        failed.status = Status::FunctionNotFound;
        return failed;
    }
    const std::string state = object->autoStateName;
    const pex::PexObject* owner = nullptr;
    const pex::PexFunction* function = findFunction(*object, state, functionName, &owner);
    if (function == nullptr) {
        failed.status = Status::FunctionNotFound;
        return failed;
    }
    if (function->isNative) {
        const Value none = noneValue();
        NativeResult native;
        const NativeCall call{none, object->name, function->name, args, false};
        if (!host_.callNativeEx(call, native)) {
            reportUnboundEntry(call, native.status);
            failed.status = native.status == Status::Ok ? Status::FunctionNotFound : native.status;
            return failed;
        }
        if (native.latentToken != 0) {
            failed.status = Status::HostError;
            return failed;
        }
        failed.status = coerce(native.value, function->returnType, failed.value);
        return failed;
    }
    const Value self = objectValue(0, object->name, state);
    const Status pushed = pushFrame(owner, *function, state, self, pex::PexValue{}, args);
    if (pushed != Status::Ok) {
        failed.status = pushed;
        return failed;
    }
    return finish(runLoop(sliceBudget == 0 ? limits_.maxInstructions : sliceBudget));
}

Result Interpreter::startFunction(const Value& self, const std::string& functionName,
                                  const std::vector<Value>& args, std::size_t sliceBudget) {
    Result failed;
    if (self.type != ValueType::Object || self.object == nullptr) {
        failed.status = Status::NullObject;
        return failed;
    }
    instructions_ = 0;
    maxDepth_ = 0;
    firstError_ = Status::Ok;
    failureDetail_.clear();
    hasReturn_ = false;
    returnValue_ = Value{};
    result_ = Value{};
    frames_.clear();
    paused_ = false;
    latent_ = false;
    latentToken_ = 0;
    latentDestination_ = pex::PexValue{};
    sliceInstructions_ = 0;

    const pex::PexObject* object = host_.findObject(self.object->type);
    if (object == nullptr) {
        failed.status = Status::FunctionNotFound;
        return failed;
    }
    const std::string state = self.object->state;
    const pex::PexObject* owner = nullptr;
    const pex::PexFunction* function = findFunction(*object, state, functionName, &owner);
    if (function == nullptr) {
        failed.status = Status::FunctionNotFound;
        return failed;
    }
    if (function->isNative) {
        NativeResult native;
        const NativeCall call{self, object->name, function->name, args, false};
        if (!host_.callNativeEx(call, native)) {
            reportUnboundEntry(call, native.status);
            failed.status = native.status == Status::Ok ? Status::FunctionNotFound : native.status;
            return failed;
        }
        if (native.latentToken != 0) {
            failed.status = Status::HostError;
            return failed;
        }
        failed.status = coerce(native.value, function->returnType, failed.value);
        return failed;
    }
    const Status pushed = pushFrame(owner, *function, state, self, pex::PexValue{}, args);
    if (pushed != Status::Ok) {
        failed.status = pushed;
        return failed;
    }
    return finish(runLoop(sliceBudget == 0 ? limits_.maxInstructions : sliceBudget));
}

Status Interpreter::runLoop(std::size_t sliceBudget) {
    sliceInstructions_ = 0;
    paused_ = false;
    while (!frames_.empty() && firstError_ == Status::Ok) {
        if (instructions_ >= limits_.maxInstructions) {
            record(Status::InstructionBudgetExceeded);
            break;
        }
        if (sliceInstructions_ >= sliceBudget) {
            paused_ = true;
            break;
        }
        const std::size_t frameIndex = frames_.size() - 1;
        Frame& frame = frames_[frameIndex];
        if (frame.function == nullptr || frame.ip >= frame.function->instructions.size()) {
            hasReturn_ = false;
            returnValue_ = Value{};
            popFrame(noneValue());
            continue;
        }
        const pex::PexInstruction& instruction = frame.function->instructions[frame.ip];
        std::size_t next = frame.ip + 1;
        ++instructions_;
        ++sliceInstructions_;
        const Status status = execute(instruction, frame, next);
        if (status == Status::Latent) {
            frames_[frameIndex].ip = next;
            latent_ = true;
            break;
        }
        if (status != Status::Ok) {
            record(status);
            break;
        }
        if (hasReturn_) {
            hasReturn_ = false;
            const Value value = returnValue_;
            returnValue_ = Value{};
            popFrame(value);
            continue;
        }
        frames_[frameIndex].ip = next;
    }
    if (firstError_ != Status::Ok) return firstError_;
    if (latent_) return Status::Latent;
    if (paused_ && !frames_.empty()) return Status::Paused;
    return Status::Ok;
}

Result Interpreter::finish(Status status) const {
    Result result;
    result.status = status;
    result.value = status == Status::Ok ? result_ : noneValue();
    result.instructions = instructions_;
    result.callDepth = maxDepth_;
    result.latentToken = latent_ ? latentToken_ : 0;
    if (status == Status::FunctionNotFound) result.detail = failureDetail_;
    return result;
}

Result Interpreter::resumeSlice(std::size_t sliceBudget) {
    if (latent_) {
        Result waiting;
        waiting.status = Status::Latent;
        waiting.instructions = instructions_;
        waiting.latentToken = latentToken_;
        return waiting;
    }
    if (frames_.empty()) return finish(firstError_);
    return finish(runLoop(sliceBudget == 0 ? limits_.maxInstructions : sliceBudget));
}

Result Interpreter::completeLatent(std::uint64_t token, const Value& value,
                                   std::size_t sliceBudget) {
    Result failed;
    if (!latent_ || token != latentToken_ || frames_.empty()) {
        failed.status = Status::InvalidCount;
        return failed;
    }
    const Status wrote = writeOperand(frames_.back(), latentDestination_, value);
    if (wrote != Status::Ok) {
        record(wrote);
        failed.status = wrote;
        return failed;
    }
    latent_ = false;
    latentToken_ = 0;
    latentDestination_ = pex::PexValue{};
    return finish(runLoop(sliceBudget == 0 ? limits_.maxInstructions : sliceBudget));
}

void Interpreter::abort() {
    frames_.clear();
    paused_ = false;
    latent_ = false;
    latentToken_ = 0;
    firstError_ = Status::Ok;
    failureDetail_.clear();
    result_ = Value{};
}

Status Interpreter::suspendLatent(const pex::PexValue& destination, std::uint64_t token,
                                  const std::string& native) {
    latent_ = true;
    latentToken_ = token;
    latentDestination_ = destination;
    latentNative_ = native;
    return Status::Latent;
}

ThreadSnapshot Interpreter::snapshot() const {
    ThreadSnapshot snapshot;
    if (frames_.empty()) return snapshot;
    snapshot.frames.reserve(frames_.size());
    for (const Frame& active : frames_) {
        SavedFrame saved;
        if (active.object != nullptr) saved.script = active.object->name;
        saved.state = active.state;
        if (active.function != nullptr) saved.function = active.function->name;
        saved.pc = static_cast<std::int32_t>(active.ip);
        for (const Slot& slot : active.slots) saved.locals.push_back(valueToString(slot.value));
        if (active.destination.type == pex::PexValueType::Identifier) {
            saved.destination = active.destination.str;
        }
        snapshot.frames.push_back(std::move(saved));
    }
    const Frame& top = frames_.back();
    if (top.function != nullptr) snapshot.function = top.function->name;
    snapshot.pc = static_cast<std::int32_t>(top.ip);
    for (const Slot& slot : top.slots) snapshot.locals.push_back(valueToString(slot.value));
    if (latent_) {
        snapshot.latentToken = latentToken_;
        snapshot.latentNative = latentNative_;
    }
    return snapshot;
}


}

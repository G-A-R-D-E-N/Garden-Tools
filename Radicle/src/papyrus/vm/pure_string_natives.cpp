#include "pure_natives.hpp"

#include "fo4/papyrus/value.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace fo4::papyrus {
namespace {

bool fail(Status& status, Status reason) {
    status = reason;
    return false;
}

bool floatArg(const Value& value, float& out) {
    if (value.type == ValueType::Float) {
        out = value.real;
        return true;
    }
    if (value.type == ValueType::Integer) {
        out = static_cast<float>(value.integer);
        return true;
    }
    return false;
}

using StaticBody = std::function<bool(const std::vector<Value>& args, Value& out, Status& status)>;

NativeRegistration staticNative(StaticBody body) {
    NativeRegistration registration;
    registration.body = [run = std::move(body)](const Value&, const std::vector<Value>& args, Value& out,
                                                Status& status) { return run(args, out, status); };
    return registration;
}

std::string formatGameTime(float gameDays) {
    if (!std::isfinite(gameDays) || gameDays < 0.0F) gameDays = 0.0F;
    const double wholeDays = std::floor(static_cast<double>(gameDays));
    const double frac = std::clamp(static_cast<double>(gameDays) - wholeDays, 0.0, 0.9999999);
    const std::int64_t totalDays = static_cast<std::int64_t>(wholeDays);
    const std::int32_t totalSeconds = std::clamp(static_cast<std::int32_t>(std::floor(frac * 86400.0)), 0, 86399);
    const std::int32_t hour24 = totalSeconds / 3600;
    const std::int32_t minute = (totalSeconds % 3600) / 60;
    const std::int32_t second = totalSeconds % 60;
    const bool isPm = hour24 >= 12;
    const std::int32_t hour12 = (hour24 % 12) == 0 ? 12 : (hour24 % 12);

    static constexpr std::array<std::int32_t, 12> kMonthDays = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const std::int64_t year = totalDays / 365;
    std::int32_t dayOfYear = static_cast<std::int32_t>(totalDays % 365);
    std::int32_t month = 1;
    for (std::int32_t days : kMonthDays) {
        if (dayOfYear < days) break;
        dayOfYear -= days;
        month += 1;
    }
    const std::int32_t day = dayOfYear + 1;

    char buffer[96]{};
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%04lld - %02d:%02d:%02d%s", month, day,
                  static_cast<long long>(year), hour12, minute, second, isPm ? "PM" : "AM");
    return std::string(buffer);
}

bool gameTimeToString(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
    float days = 0.0F;
    if (!floatArg(args[0], days)) return fail(status, Status::TypeMismatch);
    out = stringValue(formatGameTime(days));
    return true;
}

bool strGetLength(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::String) return fail(status, Status::TypeMismatch);
    out = integerValue(static_cast<std::int32_t>(args[0].str.size()));
    return true;
}

bool strGetNthChar(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 2) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::String || args[1].type != ValueType::Integer) {
        return fail(status, Status::TypeMismatch);
    }
    const std::int32_t index = args[1].integer;
    if (index < 0 || static_cast<std::size_t>(index) >= args[0].str.size()) {
        out = stringValue("");
        return true;
    }
    out = stringValue(std::string(1, args[0].str[static_cast<std::size_t>(index)]));
    return true;
}

bool strFind(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 2 && args.size() != 3) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::String || args[1].type != ValueType::String) {
        return fail(status, Status::TypeMismatch);
    }
    std::int32_t start = 0;
    if (args.size() == 3) {
        if (args[2].type != ValueType::Integer) return fail(status, Status::TypeMismatch);
        start = args[2].integer;
    }
    if (start < 0 || static_cast<std::size_t>(start) > args[0].str.size()) {
        out = integerValue(-1);
        return true;
    }
    const std::string haystack = lowerAscii(args[0].str);
    const std::string needle = lowerAscii(args[1].str);
    const std::size_t pos = haystack.find(needle, static_cast<std::size_t>(start));
    out = integerValue(pos == std::string::npos ? -1 : static_cast<std::int32_t>(pos));
    return true;
}

bool strSubstring(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 2 && args.size() != 3) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::String || args[1].type != ValueType::Integer) {
        return fail(status, Status::TypeMismatch);
    }
    std::int32_t len = 0;
    if (args.size() == 3) {
        if (args[2].type != ValueType::Integer) return fail(status, Status::TypeMismatch);
        len = args[2].integer;
    }
    const std::int32_t start = args[1].integer;
    if (start < 0 || static_cast<std::size_t>(start) >= args[0].str.size()) {
        out = stringValue("");
        return true;
    }
    const std::size_t pos = static_cast<std::size_t>(start);
    if (len <= 0) {
        out = stringValue(args[0].str.substr(pos));
    } else {
        out = stringValue(args[0].str.substr(pos, static_cast<std::size_t>(len)));
    }
    return true;
}

bool strAsOrd(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::String) return fail(status, Status::TypeMismatch);
    out = integerValue(args[0].str.empty() ? 0 : static_cast<std::int32_t>(static_cast<unsigned char>(args[0].str[0])));
    return true;
}

bool strAsChar(const std::vector<Value>& args, Value& out, Status& status) {
    if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
    if (args[0].type != ValueType::Integer) return fail(status, Status::TypeMismatch);
    const std::int32_t code = args[0].integer;
    if (code <= 0 || code > 255) {
        out = stringValue("");
        return true;
    }
    out = stringValue(std::string(1, static_cast<char>(code)));
    return true;
}

NativeRegistration charPredicate(int (*predicate)(int)) {
    return staticNative([predicate](const std::vector<Value>& args, Value& out, Status& status) {
        if (args.size() != 1) return fail(status, Status::ArgumentCountMismatch);
        if (args[0].type != ValueType::String) return fail(status, Status::TypeMismatch);
        const bool match = !args[0].str.empty() && predicate(static_cast<unsigned char>(args[0].str[0])) != 0;
        out = boolValue(match);
        return true;
    });
}

}  // namespace

void appendExtendedPureNatives(std::vector<BuiltinNative>& natives) {
    natives.push_back(BuiltinNative{"Utility", "GameTimeToString", staticNative(&gameTimeToString)});
    natives.push_back(BuiltinNative{"StringUtil", "GetLength", staticNative(&strGetLength)});
    natives.push_back(BuiltinNative{"StringUtil", "GetNthChar", staticNative(&strGetNthChar)});
    natives.push_back(BuiltinNative{"StringUtil", "Find", staticNative(&strFind)});
    natives.push_back(BuiltinNative{"StringUtil", "Substring", staticNative(&strSubstring)});
    natives.push_back(BuiltinNative{"StringUtil", "AsOrd", staticNative(&strAsOrd)});
    natives.push_back(BuiltinNative{"StringUtil", "AsChar", staticNative(&strAsChar)});
    natives.push_back(BuiltinNative{"StringUtil", "IsLetter", charPredicate(&std::isalpha)});
    natives.push_back(BuiltinNative{"StringUtil", "IsDigit", charPredicate(&std::isdigit)});
    natives.push_back(BuiltinNative{"StringUtil", "IsPunctuation", charPredicate(&std::ispunct)});
    natives.push_back(BuiltinNative{"StringUtil", "IsPrintable", charPredicate(&std::isprint)});
}

}  // namespace fo4::papyrus

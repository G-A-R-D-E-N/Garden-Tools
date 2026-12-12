#pragma once

#include "fo4/papyrus/runtime.hpp"

#include <string>
#include <vector>

namespace fo4::papyrus {

struct BuiltinNative {
    std::string script;
    std::string function;
    NativeRegistration registration;
};

std::vector<BuiltinNative> pureNatives();
// Requires: data outlives every registration returned; the Runtime passes its own member.
std::vector<BuiltinNative> formNatives(const FormData& data);

}  // namespace fo4::papyrus

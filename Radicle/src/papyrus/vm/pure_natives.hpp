#pragma once

#include "fo4/papyrus/runtime.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace fo4::papyrus {

struct BuiltinNative {
    std::string script;
    std::string function;
    NativeRegistration registration;
};

using GlobalValueMap = std::map<FormKey, float>;

std::vector<BuiltinNative> pureNatives();
// Requires: data outlives every registration returned; the Runtime passes its own member.
std::vector<BuiltinNative> formNatives(const FormData& data, std::shared_ptr<GlobalValueMap> globalSession = {});

void appendExtendedPureNatives(std::vector<BuiltinNative>& natives);
void appendExtendedFormNatives(const FormData& data, std::vector<BuiltinNative>& natives);

}  // namespace fo4::papyrus

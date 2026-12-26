#include "fo4/papyrus/runtime.hpp"

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace fo4::papyrus {

std::vector<UnboundDeclaredNative> Runtime::unboundDeclaredNatives() const {
    std::map<std::string, UnboundDeclaredNative> found;
    for (const pex::PexObject* object : scripts_) {
        if (object == nullptr) continue;
        for (const pex::PexState& state : object->states) {
            for (const pex::PexFunction& function : state.functions) {
                if (!function.isNative || nativeBinding(object->name, function.name) != NativeBinding::None) continue;
                found.try_emplace(lowerAscii(object->name) + "." + lowerAscii(function.name),
                                  UnboundDeclaredNative{object->name, function.name, 0});
            }
        }
    }
    std::vector<UnboundDeclaredNative> out;
    out.reserve(found.size());
    for (auto& declared : found) {
        UnboundDeclaredNative& entry = declared.second;
        if (diagnosticsEnabled_) for (const auto& recorded : unboundHits_) {
            const UnboundNativeHit& hit = recorded.second;
            if (sameName(hit.function, entry.function) && scriptInherits(hit.script, entry.script)) {
                entry.hits += hit.count;
            }
        }
        out.push_back(std::move(entry));
    }
    return out;
}

}  // namespace fo4::papyrus

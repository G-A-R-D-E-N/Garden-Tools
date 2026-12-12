#include "../../common/RadiclePluginSupport.hpp"

#include <string>
#include <utility>

#include <fo4/plugin/reference_remap_list.hpp>

namespace fo4ide::plugin {

Result<nlohmann::json> RadiclePluginBackend::batchChangeReferencingRecords(const nlohmann::json& arguments) {
    const auto listText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const bool apply = support::boolArgument(arguments, 2, false);
    const auto cap = support::argumentAt(arguments, 3);
    if (listText.empty() || patchName.empty()) {
        return std::unexpected(Error{"BatchReferenceRemapArgumentsMissing",
                                      "BatchChangeReferencingRecords requires the list text and the patch plugin"});
    }

    const auto list = fo4::parse_reference_remap_list(listText);
    nlohmann::json lines = nlohmann::json::array();
    std::size_t failed = list.messages.size();
    for (const auto& entry : list.entries) {
        nlohmann::json call = nlohmann::json::array({entry.from, entry.to, patchName, apply});
        if (cap.is_number_unsigned()) call.push_back(cap);
        auto result = changeReferencingRecords(call);
        nlohmann::json row{{"line", entry.line}, {"from", entry.from}, {"to", entry.to}};
        if (result) {
            row["ok"] = true;
            row["result"] = std::move(*result);
        } else {
            ++failed;
            row["ok"] = false;
            row["error"] = result.error().message;
        }
        lines.push_back(std::move(row));
    }
    return nlohmann::json{{"entries", std::move(lines)},
                          {"messages", list.messages},
                          {"failed", failed},
                          {"skipped", list.messages.size()},
                          {"dryRun", !apply}};
}

}  // namespace fo4ide::plugin

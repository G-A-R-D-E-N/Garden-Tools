#include "../../common/RadiclePluginSupport.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4/plugin/maintenance.hpp>

namespace fo4ide::plugin {

namespace {

constexpr const char* kReadOnlyNote =
    "read-only: official master, Creation Club or game Data plugin (never written)";
constexpr std::int64_t kNoLimit = 2000000000;

std::string trimmed(std::string_view value) {
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

std::vector<std::string> namesArgument(const nlohmann::json& args, std::size_t index) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto add = [&](std::string_view raw) {
        auto name = trimmed(raw);
        if (!name.empty() && seen.insert(support::asciiLower(name)).second) out.push_back(std::move(name));
    };
    if (!args.is_array() || index >= args.size()) return out;
    const auto& value = args[index];
    if (value.is_array()) {
        for (const auto& item : value) {
            if (item.is_string()) add(item.get<std::string>());
        }
    } else if (value.is_string()) {
        const auto text = value.get<std::string>();
        std::size_t start = 0;
        while (start <= text.size()) {
            auto comma = text.find(',', start);
            if (comma == std::string::npos) comma = text.size();
            add(std::string_view(text).substr(start, comma - start));
            start = comma + 1;
        }
    }
    return out;
}

const char* verdictName(fo4::EslVerdict verdict) {
    switch (verdict) {
        case fo4::EslVerdict::already_light: return "already_light";
        case fo4::EslVerdict::eligible: return "eligible";
        case fo4::EslVerdict::needs_compaction: return "needs_compaction";
        case fo4::EslVerdict::cannot: return "cannot";
    }
    return "cannot";
}

const char* kindName(const fo4::PluginHealth& health) {
    if (health.light) return "ESL";
    return health.master ? "ESM" : "ESP";
}

nlohmann::json batchRow(const std::string& plugin, std::string status, std::string message) {
    return {{"Plugin", plugin}, {"Status", std::move(status)}, {"Message", std::move(message)}};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::scanLoadOrderHealth() const {
    OpLock lock(*this, OpLock::Mode::Read);
    const auto count = plugins_.size();
    std::vector<const fo4::Plugin*> order;
    order.reserve(count);
    auto writable = std::make_unique<bool[]>(count);
    for (std::size_t index = 0; index < count; ++index) {
        order.push_back(&plugins_[index].plugin);
        writable[index] = isEditable(plugins_[index]);
    }

    try {
        const auto health = fo4::scan_load_order_health(order, std::span<const bool>(writable.get(), count));
        nlohmann::json rows = nlohmann::json::array();
        std::size_t eligible = 0;
        std::size_t compaction = 0;
        std::size_t cannot = 0;
        std::size_t light = 0;
        std::size_t full = 0;
        std::size_t itm = 0;
        std::size_t udr = 0;
        std::size_t navmeshes = 0;
        for (std::size_t index = 0; index < count; ++index) {
            const auto& item = health[index];
            const auto& loaded = plugins_[index];
            const bool canWrite = writable[index];
            if (item.light) {
                ++light;
            } else {
                ++full;
            }
            if (canWrite) {
                switch (item.esl) {
                    case fo4::EslVerdict::already_light: break;
                    case fo4::EslVerdict::eligible: ++eligible; break;
                    case fo4::EslVerdict::needs_compaction: ++compaction; break;
                    case fo4::EslVerdict::cannot: ++cannot; break;
                }
            }
            nlohmann::json row{
                {"Name", loaded.name},
                {"LoadOrder", index},
                {"Kind", kindName(item)},
                {"Light", item.light},
                {"Writable", canWrite},
                {"WriteNote", canWrite ? "" : kReadOnlyNote},
                {"EslVerdict", verdictName(item.esl)},
                {"EslReason", item.esl_reason},
                {"NativeRecords", item.eligibility.native_records},
                {"OutOfRange", item.eligibility.out_of_range},
                {"Capacity", item.eligibility.capacity},
                {"Pending", loaded.dirty},
                {"Error", item.error},
            };
            if (item.cleaning_scanned) {
                row["Itm"] = item.itm;
                row["Udr"] = item.deleted.references;
                row["DeletedNavmeshes"] = item.deleted.navmeshes;
                row["DeletedRecords"] = item.deleted.records;
                itm += item.itm;
                udr += item.deleted.references;
                navmeshes += item.deleted.navmeshes;
            } else {
                row["Itm"] = nullptr;
                row["Udr"] = nullptr;
                row["DeletedNavmeshes"] = nullptr;
                row["DeletedRecords"] = nullptr;
            }
            rows.push_back(std::move(row));
        }
        return nlohmann::json(nlohmann::json{
            {"Plugins", std::move(rows)},
            {"Totals", {
                {"Plugins", count}, {"AlreadyLight", light}, {"Full", full}, {"Eligible", eligible},
                {"NeedsCompaction", compaction}, {"Cannot", cannot},
                {"Itm", itm}, {"Udr", udr}, {"DeletedNavmeshes", navmeshes},
            }},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ScanLoadOrderHealthFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::flagEslBatch(const nlohmann::json& arguments) {
    const auto names = namesArgument(arguments, 0);
    if (names.empty()) return std::unexpected(Error{"PluginsMissing", "FlagEslBatch requires plugin names"});

    nlohmann::json rows = nlohmann::json::array();
    for (const auto& name : names) {
        std::optional<std::string> refusal;
        bool alreadyLight = false;
        {
            OpLock lock(*this, OpLock::Mode::Read);
            const auto* loaded = findPlugin(name);
            if (loaded == nullptr) {
                refusal = "Plugin is not loaded";
            } else if (!isEditable(*loaded)) {
                refusal = kReadOnlyNote;
            } else {
                try {
                    const std::vector<const fo4::Plugin*> single{&loaded->plugin};
                    const bool noCleaning[] = {false};
                    const auto health = fo4::scan_load_order_health(single, noCleaning).front();
                    if (health.esl == fo4::EslVerdict::already_light) {
                        alreadyLight = true;
                    } else if (health.esl == fo4::EslVerdict::needs_compaction) {
                        refusal = "Needs compaction before it can be flagged (" + health.esl_reason +
                                  "); run Compact to ESL first";
                    } else if (health.esl == fo4::EslVerdict::cannot) {
                        refusal = "Cannot be an ESL: " + health.esl_reason;
                    }
                } catch (const std::exception& error) {
                    refusal = error.what();
                }
            }
        }
        if (refusal) {
            rows.push_back(batchRow(name, "refused", *refusal));
            continue;
        }
        if (alreadyLight) {
            rows.push_back(batchRow(name, "skipped", "Already light"));
            continue;
        }
        auto flagged = setLight(nlohmann::json::array({name, true}));
        if (!flagged) {
            rows.push_back(batchRow(name, "failed", flagged.error().message));
            continue;
        }
        rows.push_back(batchRow(name, "flagged", flagged->is_string() ? flagged->get<std::string>() : ""));
    }
    return nlohmann::json(nlohmann::json{{"Results", std::move(rows)}}.dump());
}

Result<nlohmann::json> RadiclePluginBackend::cleanPluginsBatch(const nlohmann::json& arguments) {
    const auto names = namesArgument(arguments, 0);
    const bool itm = support::boolArgument(arguments, 1, true);
    const bool udr = support::boolArgument(arguments, 2, true);
    const bool apply = support::boolArgument(arguments, 3, false);
    if (names.empty()) return std::unexpected(Error{"PluginsMissing", "CleanPluginsBatch requires plugin names"});
    if (!itm && !udr) return std::unexpected(Error{"NothingToClean", "Choose ITM removal, UDR cleaning or both"});

    struct Counts {
        bool found{false};
        bool writable{false};
        bool scanned{false};
        std::size_t itm{0};
        std::size_t udr{0};
        std::size_t navmeshes{0};
        std::string error;
    };
    std::vector<Counts> counts(names.size());
    {
        OpLock lock(*this, OpLock::Mode::Read);
        std::vector<const fo4::Plugin*> order;
        order.reserve(plugins_.size());
        auto mask = std::make_unique<bool[]>(plugins_.size());
        for (std::size_t index = 0; index < plugins_.size(); ++index) order.push_back(&plugins_[index].plugin);
        std::vector<std::size_t> indexes(names.size(), plugins_.size());
        for (std::size_t i = 0; i < names.size(); ++i) {
            const auto* found = findPlugin(names[i]);
            if (found == nullptr) continue;
            const auto index = static_cast<std::size_t>(found - plugins_.data());
            indexes[i] = index;
            counts[i].found = true;
            counts[i].writable = isEditable(*found);
            mask[index] = counts[i].writable;
        }
        try {
            const auto health = fo4::scan_load_order_health(order, std::span<const bool>(mask.get(), plugins_.size()));
            for (std::size_t i = 0; i < names.size(); ++i) {
                if (indexes[i] >= health.size()) continue;
                const auto& item = health[indexes[i]];
                counts[i].scanned = item.cleaning_scanned;
                counts[i].itm = item.itm;
                counts[i].udr = item.deleted.references;
                counts[i].navmeshes = item.deleted.navmeshes;
                counts[i].error = item.error;
            }
        } catch (const std::exception& error) {
            return std::unexpected(Error{"CleanPluginsBatchFailed", error.what()});
        }
    }

    nlohmann::json rows = nlohmann::json::array();
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto& name = names[i];
        const auto& count = counts[i];
        if (!count.found) {
            rows.push_back(batchRow(name, "refused", "Plugin is not loaded"));
            continue;
        }
        if (!count.writable) {
            rows.push_back(batchRow(name, "refused", kReadOnlyNote));
            continue;
        }
        if (!count.error.empty()) {
            rows.push_back(batchRow(name, "failed", count.error));
            continue;
        }

        std::string message;
        const auto append = [&](const std::string& text) {
            if (!message.empty()) message += "\n";
            message += text;
        };
        const bool skipUdr = udr && count.navmeshes != 0;
        std::string status = apply ? "applied" : "preview";
        bool failed = false;

        if (itm) {
            if (!apply) {
                append(std::to_string(count.itm) + " identical-to-master record(s) would be removed");
            } else {
                auto removed = invokeLegacyBackend(
                    "RemoveIdenticalToMaster", nlohmann::json::array({name, true, kNoLimit}));
                if (!removed) {
                    append("ITM removal failed: " + removed.error().message);
                    failed = true;
                } else {
                    append(removed->is_string() ? removed->get<std::string>() : std::string{});
                }
            }
        }
        if (udr && !failed) {
            if (skipUdr) {
                append("UDR skipped: " + std::to_string(count.navmeshes) +
                       " deleted navmesh(es) need manual cleaning in the Creation Kit");
            } else {
                auto cleaned = invokeLegacyBackend("CleanPlugin", nlohmann::json::array({name, apply}));
                if (!cleaned) {
                    append("UDR cleaning failed: " + cleaned.error().message);
                    failed = true;
                } else {
                    append(cleaned->is_string() ? cleaned->get<std::string>() : std::string{});
                }
            }
        }
        if (failed) status = "failed";

        nlohmann::json row = batchRow(name, status, message);
        row["Itm"] = count.itm;
        row["Udr"] = count.udr;
        row["DeletedNavmeshes"] = count.navmeshes;
        {
            OpLock lock(*this, OpLock::Mode::Read);
            const auto* loaded = findPlugin(name);
            row["Pending"] = loaded != nullptr && loaded->dirty;
        }
        rows.push_back(std::move(row));
    }
    return nlohmann::json(nlohmann::json{{"Applied", apply}, {"Results", std::move(rows)}}.dump());
}

}  // namespace fo4ide::plugin

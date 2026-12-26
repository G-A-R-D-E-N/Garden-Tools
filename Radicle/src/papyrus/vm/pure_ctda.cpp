#include "fo4/papyrus/pure_ctda.hpp"

#include "fo4/environment/world.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/papyrus/runtime.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <vector>

namespace fo4::papyrus {
namespace {

constexpr std::uint16_t kFnGetQuestRunning = 56;
constexpr std::uint16_t kFnGetStage = 58;
constexpr std::uint16_t kFnGetStageDone = 59;
constexpr std::uint16_t kFnGetIsRace = 69;
constexpr std::uint16_t kFnGetIsSex = 70;
constexpr std::uint16_t kFnGetInFaction = 71;
constexpr std::uint16_t kFnGetIsID = 72;
constexpr std::uint16_t kFnGetFactionRank = 73;
constexpr std::uint16_t kFnGetGlobalValue = 74;
constexpr std::uint16_t kFnIsInList = 372;
constexpr std::uint16_t kFnGetIsVoiceType = 426;
constexpr std::uint16_t kFnGetQuestCompleted = 543;
constexpr std::uint16_t kFnHasKeyword = 560;
constexpr std::uint16_t kFnLocationHasKeyword = 562;

constexpr std::uint8_t kUnsupportedFlags = k_ctda_flag_aliases | k_ctda_flag_pack_data;
constexpr std::uint32_t kNpcFemaleFlag = 0x00000001u;

std::uint32_t leU32(const std::vector<std::byte>& bytes, std::size_t offset = 0) {
    std::uint32_t raw = 0;
    for (std::size_t i = 4; i-- > 0;) {
        raw = (raw << 8) | std::to_integer<std::uint32_t>(bytes[offset + i]);
    }
    return raw;
}

std::optional<FormKey> resolveRawLink(const env::Environment& env, const env::RecordRef& owner, std::uint32_t raw) {
    if (raw == 0) return std::nullopt;
    try {
        FormKey key = env.resolve_link(owner, RawFormId{raw});
        return key.owner().empty() ? std::nullopt : std::optional<FormKey>(key);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<double> readGlobal(const PureCtdaContext& context, const FormKey& key) {
    if (context.globalOverrides != nullptr) {
        const auto found = context.globalOverrides->find(key);
        if (found != context.globalOverrides->end()) return static_cast<double>(found->second);
    }
    const env::RecordRef* ref = context.environment->winner(key);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable ||
        ref->record->header.flags.is_deleted() || ref->record->header.signature != sig("GLOB")) {
        return std::nullopt;
    }
    forms::GlobalValue stored{};
    try {
        stored = forms::read_global_value(*ref, false);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (stored.reason != forms::GlobalValueReason::ok) return std::nullopt;
    return stored.value;
}

std::optional<FormKey> resolveRunOn(const PureCtdaContext& context, const env::RecordRef& owner,
                                    const CtdaCondition& row) {
    const bool swap = (row.flags_byte & k_ctda_flag_swap) != 0;
    if (row.run_on == 0) return swap ? context.target : context.subject;
    if (row.run_on == 1) return swap ? context.subject : context.target;
    if (row.run_on == 2) return resolveRawLink(*context.environment, owner, row.reference);
    return std::nullopt;
}

const env::RecordRef* resolveBaseRecord(const env::Environment& env, const FormKey& key) {
    const env::RecordRef* ref = env.winner(key);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable ||
        ref->record->header.flags.is_deleted()) {
        return nullptr;
    }
    if (!is_placed_reference_signature(ref->record->header.signature)) return ref;
    const auto nameSub = ref->record->subrecords.first_nonempty_data(sig("NAME"));
    if (!nameSub.has_value() || nameSub->size() != 4) return nullptr;
    const auto baseKey = resolveRawLink(env, *ref, leU32(*nameSub));
    if (!baseKey.has_value()) return nullptr;
    const env::RecordRef* baseRef = env.winner(*baseKey);
    if (baseRef == nullptr || baseRef->record == nullptr || baseRef->record->undecodable ||
        baseRef->record->header.flags.is_deleted()) {
        return nullptr;
    }
    return baseRef;
}

const env::RecordRef* resolveNpcTemplateRecord(const env::Environment& env, const env::RecordRef& npc,
                                               forms::NpcTemplateSlot slot) {
    forms::NpcTemplateSource resolved{};
    try {
        resolved = forms::resolve_npc_template_source(env, npc, slot);
    } catch (const std::exception&) {
        return nullptr;
    }
    if (resolved.reason == forms::NpcTemplateReason::own) return &npc;
    if (resolved.reason != forms::NpcTemplateReason::template_npc) return nullptr;
    const env::RecordRef* src = env.winner(resolved.source);
    if (src == nullptr || src->record == nullptr || src->record->undecodable ||
        src->record->header.flags.is_deleted() || src->record->header.signature != sig("NPC_")) {
        return nullptr;
    }
    return src;
}

std::optional<double> evalNpcFaction(const env::Environment& env, const env::RecordRef& npc,
                                     const FormKey& faction, bool wantRank) {
    const env::RecordRef* factionsNpc = resolveNpcTemplateRecord(env, npc, forms::NpcTemplateSlot::factions);
    if (factionsNpc == nullptr) return std::nullopt;
    for (const auto& sub : factionsNpc->record->subrecords) {
        if (sub.signature != sig("SNAM") || sub.data.size() < 5) continue;
        const auto memberFaction = resolveRawLink(env, *factionsNpc, leU32(sub.data));
        if (memberFaction.has_value() && *memberFaction == faction) {
            const auto rank = static_cast<std::int8_t>(std::to_integer<std::uint8_t>(sub.data[4]));
            if (wantRank) return static_cast<double>(rank);
            return rank >= 0 ? 1.0 : 0.0;
        }
    }
    return wantRank ? -1.0 : 0.0;
}

std::optional<double> evalNpcVoiceType(const env::Environment& env, const env::RecordRef& npc,
                                       const FormKey& param) {
    forms::NpcVoiceType resolved{};
    try {
        resolved = forms::resolve_npc_voice_type(env, npc);
    } catch (const std::exception&) {
        return std::nullopt;
    }
    if (resolved.voice.has_value()) return *resolved.voice == param ? 1.0 : 0.0;
    if (resolved.origin.reason != forms::NpcTemplateReason::no_link) return std::nullopt;
    const env::RecordRef* traitsNpc = resolveNpcTemplateRecord(env, npc, forms::NpcTemplateSlot::traits);
    if (traitsNpc == nullptr) return std::nullopt;
    const auto rnam = traitsNpc->record->subrecords.first_nonempty_data(sig("RNAM"));
    if (!rnam.has_value() || rnam->size() != 4) return 0.0;
    const auto raceKey = resolveRawLink(env, *traitsNpc, leU32(*rnam));
    if (!raceKey.has_value()) return 0.0;
    const env::RecordRef* race = env.winner(*raceKey);
    if (race == nullptr || race->record == nullptr || race->record->undecodable) return 0.0;
    const auto raceVtck = race->record->subrecords.first_nonempty_data(sig("VTCK"));
    if (!raceVtck.has_value() || raceVtck->size() != 8) return 0.0;
    const auto acbs = traitsNpc->record->subrecords.first_nonempty_data(sig("ACBS"));
    const bool female = acbs.has_value() && acbs->size() >= 4 && (leU32(*acbs) & kNpcFemaleFlag) != 0;
    const auto voice = resolveRawLink(env, *race, leU32(*raceVtck, female ? 4 : 0));
    return (voice.has_value() && *voice == param) ? 1.0 : 0.0;
}

std::optional<double> evalNpcCondition(const env::Environment& env, const env::RecordRef& npc,
                                       const env::RecordRef& owner, const CtdaCondition& row) {
    if (npc.record->header.signature != sig("NPC_")) return std::nullopt;
    if (row.function == kFnGetIsSex) {
        const env::RecordRef* traitsNpc = resolveNpcTemplateRecord(env, npc, forms::NpcTemplateSlot::traits);
        if (traitsNpc == nullptr) return std::nullopt;
        const auto acbs = traitsNpc->record->subrecords.first_nonempty_data(sig("ACBS"));
        if (!acbs.has_value() || acbs->size() < 4) return std::nullopt;
        const std::int32_t sex = (leU32(*acbs) & kNpcFemaleFlag) != 0 ? 1 : 0;
        return sex == row.param1 ? 1.0 : 0.0;
    }
    const auto param = resolveRawLink(env, owner, static_cast<std::uint32_t>(row.param1));
    if (!param.has_value()) return std::nullopt;
    if (row.function == kFnGetIsRace) {
        const env::RecordRef* traitsNpc = resolveNpcTemplateRecord(env, npc, forms::NpcTemplateSlot::traits);
        if (traitsNpc == nullptr) return std::nullopt;
        const auto rnam = traitsNpc->record->subrecords.first_nonempty_data(sig("RNAM"));
        if (!rnam.has_value() || rnam->size() != 4) return 0.0;
        const auto race = resolveRawLink(env, *traitsNpc, leU32(*rnam));
        return (race.has_value() && *race == *param) ? 1.0 : 0.0;
    }
    if (row.function == kFnGetInFaction || row.function == kFnGetFactionRank) {
        return evalNpcFaction(env, npc, *param, row.function == kFnGetFactionRank);
    }
    if (row.function == kFnGetIsVoiceType) {
        return evalNpcVoiceType(env, npc, *param);
    }
    return std::nullopt;
}

std::optional<double> evalQuestCondition(const PureCtdaContext& context, const env::RecordRef& owner,
                                         const CtdaCondition& row) {
    const auto quest = resolveRawLink(*context.environment, owner, static_cast<std::uint32_t>(row.param1));
    if (!quest.has_value()) return std::nullopt;
    if (row.function == kFnGetQuestRunning && context.questRunning) {
        const auto val = context.questRunning(*quest);
        return val.has_value() ? std::optional<double>(*val ? 1.0 : 0.0) : std::nullopt;
    }
    if (row.function == kFnGetQuestCompleted && context.questCompleted) {
        const auto val = context.questCompleted(*quest);
        return val.has_value() ? std::optional<double>(*val ? 1.0 : 0.0) : std::nullopt;
    }
    if (row.function == kFnGetStage && context.questStage) {
        const auto val = context.questStage(*quest);
        return val.has_value() ? std::optional<double>(static_cast<double>(*val)) : std::nullopt;
    }
    if (row.function == kFnGetStageDone && context.questStageDone) {
        const auto val = context.questStageDone(*quest, row.param2);
        return val.has_value() ? std::optional<double>(*val ? 1.0 : 0.0) : std::nullopt;
    }
    return std::nullopt;
}

std::optional<double> evalKeywordOrList(const PureCtdaContext& context, const env::RecordRef& owner,
                                        const CtdaCondition& row, const env::RecordRef& baseRef) {
    const auto param = resolveRawLink(*context.environment, owner, static_cast<std::uint32_t>(row.param1));
    if (!param.has_value()) return std::nullopt;
    if (row.function == kFnGetIsID) {
        return baseRef.record->form_key == *param ? 1.0 : 0.0;
    }
    if (row.function == kFnHasKeyword) {
        const env::RecordRef* keywordRef = &baseRef;
        if (baseRef.record->header.signature == sig("NPC_")) {
            keywordRef = resolveNpcTemplateRecord(*context.environment, baseRef, forms::NpcTemplateSlot::keywords);
            if (keywordRef == nullptr) return std::nullopt;
        }
        try {
            const auto keywords = env::decode_record_keywords(*context.environment, *keywordRef);
            return std::find(keywords.begin(), keywords.end(), *param) != keywords.end() ? 1.0 : 0.0;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    if (row.function == kFnIsInList) {
        const env::RecordRef* listRef = context.environment->winner(*param);
        if (listRef == nullptr || listRef->record == nullptr || listRef->record->undecodable ||
            listRef->record->header.signature != sig("FLST")) {
            return std::nullopt;
        }
        try {
            const auto members = env::decode_form_list_members(*context.environment, *listRef);
            return std::find(members.begin(), members.end(), baseRef.record->form_key) != members.end() ? 1.0 : 0.0;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::optional<double> evalLocationKeyword(const PureCtdaContext& context, const env::RecordRef& owner,
                                          const CtdaCondition& row, const std::optional<FormKey>& runOn) {
    const auto kw = resolveRawLink(*context.environment, owner, static_cast<std::uint32_t>(row.param1));
    if (!kw.has_value()) return std::nullopt;
    const bool swap = (row.flags_byte & k_ctda_flag_swap) != 0;
    const bool targetsSubject = (!swap && row.run_on == 0) || (swap && row.run_on == 1);
    std::optional<FormKey> locKey;
    if (runOn.has_value()) {
        const env::RecordRef* ref = context.environment->winner(*runOn);
        if (ref != nullptr && ref->record != nullptr && ref->record->header.signature == sig("LCTN")) {
            locKey = *runOn;
        }
    }
    if (!locKey.has_value() && targetsSubject) {
        locKey = context.subjectLocation;
    }
    if (!locKey.has_value()) return std::nullopt;
    const env::RecordRef* locRef = context.environment->winner(*locKey);
    if (locRef == nullptr || locRef->record == nullptr || locRef->record->undecodable ||
        locRef->record->header.signature != sig("LCTN")) {
        return std::nullopt;
    }
    try {
        const auto keywords = env::decode_record_keywords(*context.environment, *locRef);
        return std::find(keywords.begin(), keywords.end(), *kw) != keywords.end() ? 1.0 : 0.0;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<double> evalFunctionValue(const PureCtdaContext& context, const env::RecordRef& owner,
                                        const CtdaCondition& row) {
    if (row.function == kFnGetGlobalValue) {
        const auto glob = resolveRawLink(*context.environment, owner, static_cast<std::uint32_t>(row.param1));
        return glob.has_value() ? readGlobal(context, *glob) : std::nullopt;
    }
    if (row.function == kFnGetQuestRunning || row.function == kFnGetQuestCompleted ||
        row.function == kFnGetStage || row.function == kFnGetStageDone) {
        return evalQuestCondition(context, owner, row);
    }
    const auto runOn = resolveRunOn(context, owner, row);
    if (row.function == kFnLocationHasKeyword) {
        return evalLocationKeyword(context, owner, row, runOn);
    }
    if (!runOn.has_value()) return std::nullopt;
    const env::RecordRef* baseRef = resolveBaseRecord(*context.environment, *runOn);
    if (baseRef == nullptr) return std::nullopt;
    if (row.function == kFnGetIsID || row.function == kFnHasKeyword || row.function == kFnIsInList) {
        return evalKeywordOrList(context, owner, row, *baseRef);
    }
    return evalNpcCondition(*context.environment, *baseRef, owner, row);
}

env::ConditionValue evaluateRow(const PureCtdaContext& context, const env::RecordRef& owner,
                                const CtdaCondition& row) {
    env::ConditionValue out{};
    if ((row.flags_byte & kUnsupportedFlags) != 0) return out;
    const auto val = evalFunctionValue(context, owner, row);
    if (!val.has_value()) return out;
    out.known = true;
    out.value = *val;
    out.resolved_run_on = row.run_on;
    out.resolved_reference = row.reference;
    if (row.use_global()) {
        const auto glob = resolveRawLink(*context.environment, owner, row.comparison_raw);
        if (glob.has_value()) {
            const auto gval = readGlobal(context, *glob);
            if (gval.has_value()) {
                out.global_known = true;
                out.global_value = *gval;
            }
        }
    }
    return out;
}

}  // namespace

env::ConditionEvaluation evaluatePureConditions(const PureCtdaContext& context,
                                                const env::RecordRef& ownerRecord,
                                                std::span<const CtdaCondition> rows) {
    if (rows.empty()) return env::ConditionEvaluation{};
    std::vector<env::ConditionRow> coreRows;
    std::vector<env::ConditionValue> coreValues;
    coreRows.reserve(rows.size());
    coreValues.reserve(rows.size());
    for (const CtdaCondition& row : rows) {
        coreRows.push_back(env::ConditionRow{row.flags_byte, row.comparison_raw, row.function, row.run_on, row.reference});
        if (context.environment == nullptr) {
            coreValues.push_back(env::ConditionValue{});
        } else {
            coreValues.push_back(evaluateRow(context, ownerRecord, row));
        }
    }
    return env::evaluate_conditions(coreRows, coreValues);
}

env::ConditionEvaluation Runtime::evaluatePureConditions(const env::RecordRef& ownerRecord,
                                                         std::span<const CtdaCondition> rows,
                                                         PureCtdaContext context) const {
    if (context.environment == nullptr) context.environment = formData_.environment;
    if (context.globalOverrides == nullptr && globalValues_ != nullptr) {
        context.globalOverrides = globalValues_.get();
    }
    return fo4::papyrus::evaluatePureConditions(context, ownerRecord, rows);
}

}  // namespace fo4::papyrus

#include "pure_natives.hpp"

#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/faction.hpp"
#include "fo4/papyrus/value.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <exception>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::papyrus {
namespace {

constexpr int kMaxLocationHops = 64;
constexpr std::uint32_t kFactionTrackCrimeFlag = 0x00000040u;
constexpr std::size_t kRaceFlagsOffset = 32;

std::uint32_t leU32(const std::vector<std::byte>& bytes, std::size_t offset = 0) {
    std::uint32_t raw = 0;
    for (std::size_t i = 4; i-- > 0;) {
        raw = (raw << 8) | std::to_integer<std::uint32_t>(bytes[offset + i]);
    }
    return raw;
}

// --- Extended Form / Record Data Natives ---

struct DataCall {
    const FormData& data;
    const NativeCall& call;
    NativeResult& result;

    bool fail(Status reason) {
        result.status = reason;
        return false;
    }

    bool done(Value value) {
        result = NativeResult{};
        result.value = std::move(value);
        return true;
    }

    std::optional<FormKey> keyOf(const Value& value) const {
        if (value.type != ValueType::Object || value.object == nullptr || !data.keyOf) return std::nullopt;
        return data.keyOf(*value.object);
    }

    std::optional<FormKey> argKey(std::size_t index, bool& isNone) const {
        isNone = call.args[index].type == ValueType::None ||
                 (call.args[index].type == ValueType::Object &&
                  (call.args[index].object == nullptr || call.args[index].object->handle == 0));
        return isNone ? std::nullopt : keyOf(call.args[index]);
    }

    bool returnObject(const FormKey& key, const char* type) {
        if (!data.handleFor) return fail(Status::HostError);
        const std::optional<std::uint64_t> handle = data.handleFor(key);
        if (!handle.has_value() || *handle == 0) return fail(Status::HostError);
        return done(objectValue(*handle, type, ""));
    }
};

using DataBody = std::function<bool(DataCall& call)>;

NativeRegistration dataNative(const FormData& data, std::size_t minArgs, std::size_t maxArgs, DataBody body,
                              NativeTargetKind kind = NativeTargetKind::EngineObject) {
    NativeRegistration registration;
    registration.kind = kind;
    registration.acceptScriptInstance = kind == NativeTargetKind::EngineObject;
    registration.invoke = [&data, minArgs, maxArgs, body = std::move(body)](const NativeCall& call,
                                                                            NativeResult& result) {
        DataCall ctx{data, call, result};
        if (data.environment == nullptr) return ctx.fail(Status::HostError);
        if (call.args.size() < minArgs || call.args.size() > maxArgs) {
            return ctx.fail(Status::ArgumentCountMismatch);
        }
        try {
            return body(ctx);
        } catch (const std::exception&) {
            return ctx.fail(Status::HostError);
        }
    };
    return registration;
}

const env::RecordRef* requireLiveRecord(DataCall& ctx, std::optional<Signature> expected = std::nullopt) {
    const std::optional<FormKey> self = ctx.keyOf(ctx.call.self);
    if (!self.has_value()) {
        ctx.fail(Status::HostError);
        return nullptr;
    }
    const env::RecordRef* ref = ctx.data.environment->winner(*self);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable ||
        ref->record->header.flags.is_deleted()) {
        ctx.fail(Status::HostError);
        return nullptr;
    }
    if (expected.has_value() && ref->record->header.signature != *expected) {
        ctx.fail(Status::HostError);
        return nullptr;
    }
    return ref;
}

const env::RecordRef* requireBaseRecord(DataCall& ctx, bool allowQuest) {
    const env::RecordRef* ref = requireLiveRecord(ctx);
    if (ref == nullptr) return nullptr;
    const Signature signature = ref->record->header.signature;
    if (is_placed_reference_signature(signature) || (!allowQuest && signature == sig("QUST"))) {
        ctx.fail(Status::FunctionNotFound);
        return nullptr;
    }
    return ref;
}

std::optional<FormKey> parentLocationOf(const env::Environment& env, const FormKey& loc) {
    const env::RecordRef* ref = env.winner(loc);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable) {
        throw std::runtime_error("location record is missing or undecodable");
    }
    const auto pnam = ref->record->subrecords.first_nonempty_data(sig("PNAM"));
    if (!pnam.has_value()) return std::nullopt;
    if (pnam->size() != 4) throw std::runtime_error("LCTN PNAM must be 4 bytes");
    FormKey parent = env.resolve_link(*ref, RawFormId{leU32(*pnam)});
    return parent.owner().empty() ? std::nullopt : std::optional<FormKey>(parent);
}

bool recordHasKeyword(const env::Environment& env, const FormKey& form, const FormKey& keyword) {
    const env::RecordRef* ref = env.winner(form);
    if (ref == nullptr || ref->record == nullptr || ref->record->undecodable) return false;
    const auto keywords = env::decode_record_keywords(env, *ref);
    return std::find(keywords.begin(), keywords.end(), keyword) != keywords.end();
}

std::optional<FormKey> nearestLocationWithKeyword(const env::Environment& env, const FormKey& start,
                                                  const FormKey& keyword) {
    std::optional<FormKey> current = start;
    for (int hop = 0; hop <= kMaxLocationHops && current.has_value(); ++hop) {
        if (recordHasKeyword(env, *current, keyword)) return current;
        current = parentLocationOf(env, *current);
    }
    return std::nullopt;
}

bool formGetName(DataCall& ctx) {
    const env::RecordRef* ref = requireBaseRecord(ctx, true);
    if (ref == nullptr) return false;
    const env::RecordMetadata meta = ctx.data.environment->metadata(*ref);
    if (meta.name.kind == env::NameKind::inline_text) return ctx.done(stringValue(std::string(meta.name.text)));
    if (meta.name.kind == env::NameKind::absent) return ctx.done(stringValue(""));
    if (meta.name.kind == env::NameKind::string_id) return ctx.fail(Status::FunctionNotFound);
    return ctx.fail(Status::HostError);
}

bool formHasKeywordString(DataCall& ctx) {
    if (ctx.call.args[0].type != ValueType::String) return ctx.fail(Status::TypeMismatch);
    const env::RecordRef* ref = requireBaseRecord(ctx, false);
    if (ref == nullptr) return false;
    const std::string& wanted = ctx.call.args[0].str;
    if (wanted.empty()) return ctx.done(boolValue(false));
    const auto keywords = env::decode_record_keywords(*ctx.data.environment, *ref);
    for (const FormKey& kw : keywords) {
        const env::RecordRef* kwRef = ctx.data.environment->winner(kw);
        if (kwRef == nullptr || kwRef->record == nullptr || kwRef->record->undecodable) continue;
        const env::RecordMetadata meta = ctx.data.environment->metadata(*kwRef);
        if (meta.editor_id.has_value() && text::equals_folded(*meta.editor_id, wanted)) {
            return ctx.done(boolValue(true));
        }
    }
    return ctx.done(boolValue(false));
}

bool formGetKeywords(DataCall& ctx) {
    const env::RecordRef* ref = requireBaseRecord(ctx, false);
    if (ref == nullptr) return false;
    const auto keywords = env::decode_record_keywords(*ctx.data.environment, *ref);
    auto arr = std::make_shared<Array>();
    arr->elementType = ValueType::Object;
    arr->elementTypeName = "Keyword";
    arr->elements.reserve(keywords.size());
    for (const FormKey& kw : keywords) {
        if (!ctx.data.handleFor) return ctx.fail(Status::HostError);
        const std::optional<std::uint64_t> handle = ctx.data.handleFor(kw);
        if (!handle.has_value() || *handle == 0) return ctx.fail(Status::HostError);
        arr->elements.push_back(objectValue(*handle, "Keyword", ""));
    }
    return ctx.done(arrayValue(std::move(arr)));
}

bool locationHasKeyword(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("LCTN"));
    if (ref == nullptr) return false;
    bool isNone = false;
    const std::optional<FormKey> kw = ctx.argKey(0, isNone);
    if (isNone) return ctx.done(boolValue(false));
    if (!kw.has_value()) return ctx.fail(Status::HostError);
    const auto keywords = env::decode_record_keywords(*ctx.data.environment, *ref);
    return ctx.done(boolValue(std::find(keywords.begin(), keywords.end(), *kw) != keywords.end()));
}

bool locationIsSameLocation(DataCall& ctx) {
    const env::RecordRef* selfRef = requireLiveRecord(ctx, sig("LCTN"));
    if (selfRef == nullptr) return false;
    bool otherNone = false;
    const std::optional<FormKey> other = ctx.argKey(0, otherNone);
    if (otherNone) return ctx.done(boolValue(false));
    if (!other.has_value()) return ctx.fail(Status::HostError);
    const FormKey self = selfRef->record->form_key;
    if (self == *other) return ctx.done(boolValue(true));
    if (ctx.call.args.size() == 1) return ctx.done(boolValue(false));
    bool kwNone = false;
    const std::optional<FormKey> keyword = ctx.argKey(1, kwNone);
    if (kwNone) return ctx.done(boolValue(false));
    if (!keyword.has_value()) return ctx.fail(Status::HostError);
    const auto left = nearestLocationWithKeyword(*ctx.data.environment, self, *keyword);
    const auto right = nearestLocationWithKeyword(*ctx.data.environment, *other, *keyword);
    return ctx.done(boolValue(left.has_value() && right.has_value() && *left == *right));
}

bool locationHasCommonParent(DataCall& ctx) {
    const env::RecordRef* selfRef = requireLiveRecord(ctx, sig("LCTN"));
    if (selfRef == nullptr) return false;
    bool otherNone = false;
    const std::optional<FormKey> other = ctx.argKey(0, otherNone);
    if (otherNone) return ctx.done(boolValue(false));
    if (!other.has_value()) return ctx.fail(Status::HostError);
    std::optional<FormKey> filter;
    if (ctx.call.args.size() == 2) {
        bool kwNone = false;
        filter = ctx.argKey(1, kwNone);
        if (!kwNone && !filter.has_value()) return ctx.fail(Status::HostError);
    }
    std::set<FormKey> ancestors;
    std::optional<FormKey> cur = parentLocationOf(*ctx.data.environment, selfRef->record->form_key);
    for (int hop = 0; hop < kMaxLocationHops && cur.has_value(); ++hop) {
        ancestors.insert(*cur);
        cur = parentLocationOf(*ctx.data.environment, *cur);
    }
    cur = parentLocationOf(*ctx.data.environment, *other);
    for (int hop = 0; hop < kMaxLocationHops && cur.has_value(); ++hop) {
        if (ancestors.count(*cur) != 0 &&
            (!filter.has_value() || recordHasKeyword(*ctx.data.environment, *cur, *filter))) {
            return ctx.done(boolValue(true));
        }
        cur = parentLocationOf(*ctx.data.environment, *cur);
    }
    return ctx.done(boolValue(false));
}

bool factionGetReaction(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("FACT"));
    if (ref == nullptr) return false;
    bool otherNone = false;
    const std::optional<FormKey> other = ctx.argKey(0, otherNone);
    if (otherNone) return ctx.done(integerValue(0));
    if (!other.has_value()) return ctx.fail(Status::HostError);
    const auto relations = forms::decode_faction_relations(ctx.data.environment->plugin(ref->plugin),
                                                           ref->record->form_key);
    for (const forms::FactionRelation& rel : relations) {
        if (rel.faction == *other) return ctx.done(integerValue(static_cast<std::int32_t>(rel.reaction)));
    }
    return ctx.done(integerValue(0));
}

bool factionIsInCrimeGroup(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("FACT"));
    if (ref == nullptr) return false;
    bool otherNone = false;
    const std::optional<FormKey> other = ctx.argKey(0, otherNone);
    if (otherNone) return ctx.done(boolValue(false));
    if (!other.has_value()) return ctx.fail(Status::HostError);
    const auto crgr = ref->record->subrecords.first_nonempty_data(sig("CRGR"));
    if (!crgr.has_value()) return ctx.done(boolValue(false));
    if (crgr->size() != 4) return ctx.fail(Status::HostError);
    const FormKey listKey = ctx.data.environment->resolve_link(*ref, RawFormId{leU32(*crgr)});
    if (listKey.owner().empty()) return ctx.done(boolValue(false));
    const env::RecordRef* listRef = ctx.data.environment->winner(listKey);
    if (listRef == nullptr || listRef->record == nullptr || listRef->record->undecodable ||
        listRef->record->header.signature != sig("FLST")) {
        return ctx.done(boolValue(false));
    }
    const auto members = env::decode_form_list_members(*ctx.data.environment, *listRef);
    return ctx.done(boolValue(std::find(members.begin(), members.end(), *other) != members.end()));
}

bool factionCanPayCrimeGold(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("FACT"));
    if (ref == nullptr) return false;
    const auto dataSub = ref->record->subrecords.first_nonempty_data(sig("DATA"));
    if (!dataSub.has_value() || dataSub->size() < 4) return ctx.done(boolValue(false));
    if ((leU32(*dataSub) & kFactionTrackCrimeFlag) == 0) return ctx.done(boolValue(false));
    const auto crva = ref->record->subrecords.first_nonempty_data(sig("CRVA"));
    if (!crva.has_value() || crva->empty()) return ctx.done(boolValue(false));
    return ctx.done(boolValue(std::to_integer<std::uint8_t>((*crva)[0]) != 0));
}

bool factionIsFlagSet(DataCall& ctx) {
    if (ctx.call.args[0].type != ValueType::Integer) return ctx.fail(Status::TypeMismatch);
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("FACT"));
    if (ref == nullptr) return false;
    const auto dataSub = ref->record->subrecords.first_nonempty_data(sig("DATA"));
    if (!dataSub.has_value() || dataSub->size() < 4) return ctx.done(boolValue(false));
    const std::uint32_t mask = static_cast<std::uint32_t>(ctx.call.args[0].integer);
    return ctx.done(boolValue((leU32(*dataSub) & mask) != 0));
}

bool findByEditorIdStatic(DataCall& ctx, Signature signature, const char* typeName) {
    if (ctx.call.args[0].type != ValueType::String) return ctx.fail(Status::TypeMismatch);
    const std::string& wanted = ctx.call.args[0].str;
    if (wanted.empty()) return ctx.done(noneValue());
    const env::RecordRef* found = ctx.data.environment->find_by_editor_id(wanted, signature);
    if (found == nullptr || found->record == nullptr) return ctx.done(noneValue());
    const env::RecordRef* win = ctx.data.environment->winner(found->record->form_key);
    if (win == nullptr || win->record == nullptr || win->record->undecodable ||
        win->record->header.flags.is_deleted()) {
        return ctx.done(noneValue());
    }
    const env::RecordMetadata meta = ctx.data.environment->metadata(*win);
    if (!meta.editor_id.has_value() || !text::equals_folded(*meta.editor_id, wanted)) {
        return ctx.done(noneValue());
    }
    return ctx.returnObject(win->record->form_key, typeName);
}

bool raceGetRace(DataCall& ctx) { return findByEditorIdStatic(ctx, sig("RACE"), "Race"); }

bool raceIsFlagSet(DataCall& ctx) {
    if (ctx.call.args[0].type != ValueType::Integer) return ctx.fail(Status::TypeMismatch);
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("RACE"));
    if (ref == nullptr) return false;
    const auto dataSub = ref->record->subrecords.first_nonempty_data(sig("DATA"));
    if (!dataSub.has_value() || dataSub->size() < kRaceFlagsOffset + 4) return ctx.done(boolValue(false));
    const std::uint32_t mask = static_cast<std::uint32_t>(ctx.call.args[0].integer);
    return ctx.done(boolValue((leU32(*dataSub, kRaceFlagsOffset) & mask) != 0));
}

bool raceGetSkin(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("RACE"));
    if (ref == nullptr) return false;
    const auto wnam = ref->record->subrecords.first_nonempty_data(sig("WNAM"));
    if (!wnam.has_value()) return ctx.done(noneValue());
    if (wnam->size() != 4) return ctx.fail(Status::HostError);
    const FormKey skin = ctx.data.environment->resolve_link(*ref, RawFormId{leU32(*wnam)});
    if (skin.owner().empty()) return ctx.done(noneValue());
    return ctx.returnObject(skin, "Armor");
}

bool raceGetDefaultVoiceType(DataCall& ctx) {
    if (ctx.call.args[0].type != ValueType::Bool) return ctx.fail(Status::TypeMismatch);
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("RACE"));
    if (ref == nullptr) return false;
    const auto vtck = ref->record->subrecords.first_nonempty_data(sig("VTCK"));
    if (!vtck.has_value()) return ctx.done(noneValue());
    if (vtck->size() != 8) return ctx.fail(Status::HostError);
    const std::size_t offset = ctx.call.args[0].boolean ? 4 : 0;
    const FormKey voice = ctx.data.environment->resolve_link(*ref, RawFormId{leU32(*vtck, offset)});
    if (voice.owner().empty()) return ctx.done(noneValue());
    return ctx.returnObject(voice, "VoiceType");
}

std::vector<FormKey> raceSpells(const env::Environment& env, const env::RecordRef& ref) {
    std::vector<FormKey> spells;
    for (const auto& sub : ref.record->subrecords) {
        if (sub.signature != sig("SPLO")) continue;
        if (sub.data.size() != 4) throw std::runtime_error("RACE SPLO must be 4 bytes");
        const FormKey spell = env.resolve_link(ref, RawFormId{leU32(sub.data)});
        if (!spell.owner().empty()) spells.push_back(spell);
    }
    return spells;
}

bool raceGetSpellCount(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("RACE"));
    if (ref == nullptr) return false;
    return ctx.done(integerValue(static_cast<std::int32_t>(raceSpells(*ctx.data.environment, *ref).size())));
}

bool raceGetNthSpell(DataCall& ctx) {
    if (ctx.call.args[0].type != ValueType::Integer) return ctx.fail(Status::TypeMismatch);
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("RACE"));
    if (ref == nullptr) return false;
    const auto spells = raceSpells(*ctx.data.environment, *ref);
    const std::int32_t index = ctx.call.args[0].integer;
    if (index < 0 || static_cast<std::size_t>(index) >= spells.size()) return ctx.done(noneValue());
    return ctx.returnObject(spells[static_cast<std::size_t>(index)], "Spell");
}

bool keywordGetKeyword(DataCall& ctx) { return findByEditorIdStatic(ctx, sig("KYWD"), "Keyword"); }

bool keywordGetString(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("KYWD"));
    if (ref == nullptr) return false;
    const env::RecordMetadata meta = ctx.data.environment->metadata(*ref);
    return ctx.done(stringValue(meta.editor_id.has_value() ? std::string(*meta.editor_id) : std::string{}));
}

bool messageGetDescription(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("MESG"));
    if (ref == nullptr) return false;
    for (const auto& sub : ref->record->subrecords) {
        if (sub.signature != sig("DESC")) continue;
        const auto text = schema::read_localized_string(ctx.data.environment->plugin(ref->plugin),
                                                        sig("MESG"), sig("DESC"), sub);
        if (text.text.has_value()) return ctx.done(stringValue(*text.text));
        return ctx.fail(Status::FunctionNotFound);
    }
    return ctx.done(stringValue(""));
}

bool messageGetButtonCount(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("MESG"));
    if (ref == nullptr) return false;
    std::int32_t count = 0;
    for (const auto& sub : ref->record->subrecords) {
        if (sub.signature == sig("ITXT")) count += 1;
    }
    return ctx.done(integerValue(count));
}

std::uint32_t messageFlags(const env::RecordRef& ref) {
    const auto dnam = ref.record->subrecords.first_nonempty_data(sig("DNAM"));
    if (!dnam.has_value() || dnam->size() < 4) return 0u;
    return leU32(*dnam);
}

bool messageGetFlags(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("MESG"));
    if (ref == nullptr) return false;
    return ctx.done(integerValue(static_cast<std::int32_t>(messageFlags(*ref))));
}

bool messageIsMessageBox(DataCall& ctx) {
    const env::RecordRef* ref = requireLiveRecord(ctx, sig("MESG"));
    if (ref == nullptr) return false;
    return ctx.done(boolValue((messageFlags(*ref) & 1u) != 0));
}

}  // namespace

void appendExtendedFormNatives(const FormData& data, std::vector<BuiltinNative>& natives) {
    natives.push_back(BuiltinNative{"Form", "GetName", dataNative(data, 0, 0, &formGetName)});
    natives.push_back(BuiltinNative{"Form", "HasKeywordString", dataNative(data, 1, 1, &formHasKeywordString)});
    natives.push_back(BuiltinNative{"Form", "GetKeywords", dataNative(data, 0, 0, &formGetKeywords)});
    natives.push_back(BuiltinNative{"Location", "HasKeyword", dataNative(data, 1, 1, &locationHasKeyword)});
    natives.push_back(BuiltinNative{"Location", "IsSameLocation", dataNative(data, 1, 2, &locationIsSameLocation)});
    natives.push_back(BuiltinNative{"Location", "HasCommonParent", dataNative(data, 1, 2, &locationHasCommonParent)});
    natives.push_back(BuiltinNative{"Faction", "GetReaction", dataNative(data, 1, 1, &factionGetReaction)});
    natives.push_back(BuiltinNative{"Faction", "IsFactionInCrimeGroup", dataNative(data, 1, 1, &factionIsInCrimeGroup)});
    natives.push_back(BuiltinNative{"Faction", "CanPayCrimeGold", dataNative(data, 0, 0, &factionCanPayCrimeGold)});
    natives.push_back(BuiltinNative{"Faction", "IsFactionFlagSet", dataNative(data, 1, 1, &factionIsFlagSet)});
    natives.push_back(BuiltinNative{"Race", "GetRace", dataNative(data, 1, 1, &raceGetRace, NativeTargetKind::Static)});
    natives.push_back(BuiltinNative{"Race", "IsRaceFlagSet", dataNative(data, 1, 1, &raceIsFlagSet)});
    natives.push_back(BuiltinNative{"Race", "GetSkin", dataNative(data, 0, 0, &raceGetSkin)});
    natives.push_back(BuiltinNative{"Race", "GetDefaultVoiceType", dataNative(data, 1, 1, &raceGetDefaultVoiceType)});
    natives.push_back(BuiltinNative{"Race", "GetSpellCount", dataNative(data, 0, 0, &raceGetSpellCount)});
    natives.push_back(BuiltinNative{"Race", "GetNthSpell", dataNative(data, 1, 1, &raceGetNthSpell)});
    natives.push_back(
        BuiltinNative{"Keyword", "GetKeyword", dataNative(data, 1, 1, &keywordGetKeyword, NativeTargetKind::Static)});
    natives.push_back(BuiltinNative{"Keyword", "GetString", dataNative(data, 0, 0, &keywordGetString)});
    natives.push_back(BuiltinNative{"Message", "GetDescription", dataNative(data, 0, 0, &messageGetDescription)});
    natives.push_back(BuiltinNative{"Message", "GetButtonCount", dataNative(data, 0, 0, &messageGetButtonCount)});
    natives.push_back(BuiltinNative{"Message", "GetFlags", dataNative(data, 0, 0, &messageGetFlags)});
    natives.push_back(BuiltinNative{"Message", "IsMessageBox", dataNative(data, 0, 0, &messageIsMessageBox)});
}

}  // namespace fo4::papyrus

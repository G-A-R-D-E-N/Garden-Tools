#include "fo4/forms/quest.hpp"
#include "../../plugin/field_writer_internal.hpp"
#include "quest_aliases_internal.hpp"

#include <set>

namespace fo4::forms {
using namespace detail;
namespace {

std::int32_t req_i32(const Subrecord& s, const char* err) {
  if (s.data.size() != 4) {
    throw QuestError(err);
  }
  return read_i32(s.data);
}

void decode_matching_ref_fill(QuestAlias& alias, const Subrecord* na, const Subrecord* nt,
                              const Subrecord* ev, const Subrecord* ed, const Subrecord* cc) {
  const bool near = na || nt, from_ev = ev || ed, nearest = cc != nullptr;
  if (static_cast<unsigned>(near) + static_cast<unsigned>(from_ev) + static_cast<unsigned>(nearest) != 1u) {
    throw QuestError("QUST Find Matching Reference contains mixed Match Type selectors");
  }
  if (near) {
    if (!na || !nt || na->data.size() != 4 || nt->data.size() != 4) {
      throw QuestError("QUST Near Alias match requires four-byte ALNA and ALNT");
    }
    alias.fill = QuestFindMatchingReferenceFill{QuestMatchingReferenceNearAlias{read_i32(na->data), read_u32(nt->data)}};
  } else if (from_ev) {
    if (!ev || !ed || ev->data.size() != 4 || ed->data.size() != 4) {
      throw QuestError("QUST From Event match requires four-byte ALFE and ALFD");
    }
    alias.fill = QuestFindMatchingReferenceFill{QuestMatchingReferenceEvent{read_u32(ev->data), read_u32(ed->data)}};
  } else {
    alias.fill = QuestFindMatchingReferenceFill{QuestMatchingReferenceClosest{
        req_i32(*cc, "QUST Closest To match ALCC must be exactly four bytes")}};
  }
}

void decode_create_ref_fill(QuestAlias& alias, const PluginFormIdContext& ctx,
                            const Subrecord* cr_obj, const Subrecord* cr_alias, const Subrecord* cr_lvl) {
  if (!cr_obj || !cr_alias) {
    throw QuestError("QUST Create Reference fill requires both ALCO and ALCA");
  }
  if (cr_alias->data.size() != 4) {
    throw QuestError("QUST ALCA Create Reference data must be exactly four bytes");
  }
  std::uint32_t lvl = 0;
  if (cr_lvl) {
    if (cr_lvl->data.size() != 4) {
      throw QuestError("QUST ALCL Level must be exactly four bytes");
    }
    lvl = read_u32(cr_lvl->data);
    if (lvl > 4u) {
      throw QuestError("QUST ALCL Level must be 0..4 (Easy, Medium, Hard, VeryHard, None)");
    }
  }
  alias.fill = QuestCreateReferenceFill{decode_optional_form_key(*cr_obj, ctx, "ALCO Object"),
                                        read_i16(cr_alias->data), read_u16(cr_alias->data, 2), lvl};
}

void decode_reference_fill(QuestAlias& alias, const PluginFormIdContext& ctx) {
  const auto* specific = unique_member(alias, sig_alfr, "ALFR");
  const auto* unique_actor = unique_member(alias, sig_alua, "ALUA");
  const auto* loc_alias = unique_member(alias, sig_alfa, "ALFA");
  const auto* loc_type = unique_member(alias, sig_alrt, "ALRT");
  const auto* ext_q = unique_member(alias, sig_aleq, "ALEQ");
  const auto* ext_a = unique_member(alias, sig_alea, "ALEA");
  const auto* cr_obj = unique_member(alias, sig_alco, "ALCO");
  const auto* cr_alias = unique_member(alias, sig_alca, "ALCA");
  const auto* cr_lvl = unique_member(alias, sig_alcl, "ALCL");
  const auto* na = unique_member(alias, sig_alna, "ALNA");
  const auto* nt = unique_member(alias, sig_alnt, "ALNT");
  const auto* ev = unique_member(alias, sig_alfe, "ALFE");
  const auto* ed = unique_member(alias, sig_alfd, "ALFD");
  const auto* cc = unique_member(alias, sig_alcc, "ALCC");

  const bool has_loc = loc_alias || loc_type, has_ext = ext_q || ext_a, has_cr = cr_obj || cr_alias || cr_lvl;
  const bool has_match = na || nt || ev || ed || cc;
  if (unsigned(specific != nullptr) + unsigned(unique_actor != nullptr) + unsigned(has_loc) +
      unsigned(has_ext) + unsigned(has_cr) + unsigned(has_match) > 1) {
    throw QuestError("QUST reference alias contains multiple Fill Type variants");
  }
  if (specific) {
    alias.fill = QuestSpecificReferenceFill{decode_optional_form_key(*specific, ctx, "ALFR Specific Reference")}
    ;
    return;
  }
  if (unique_actor) {
    alias.fill = QuestUniqueActorFill{decode_required_form_key(*unique_actor, ctx, "ALUA Unique Actor")}
    ;
    return;
  }
  if (has_loc) {
    if (!loc_alias || !loc_type) {
      throw QuestError("QUST Location Alias Reference fill requires both ALFA and ALRT");
    }
    alias.fill = QuestLocationAliasReferenceFill{req_i32(*loc_alias, "QUST ALFA alias ID must be exactly four bytes"),
                                                 decode_required_form_key(*loc_type, ctx, "ALRT Ref Type")};
    return;
  }
  if (has_ext) {
    if (!ext_a) {
      throw QuestError("QUST External Alias Reference fill requires ALEA");
    }
    std::optional<FormKey> q;
    if (ext_q) {
      q = decode_optional_form_key(*ext_q, ctx, "ALEQ Quest");
    }
    alias.fill = QuestExternalAliasReferenceFill{std::move(q), req_i32(*ext_a, "QUST ALEA external alias ID must be exactly four bytes")};
    return;
  }
  if (has_cr) {
    decode_create_ref_fill(alias, ctx, cr_obj, cr_alias, cr_lvl);
    return;
  }
  if (has_match) {
    decode_matching_ref_fill(alias, na, nt, ev, ed, cc);
  }
}

void decode_location_fill(QuestAlias& alias, const PluginFormIdContext& ctx) {
  const auto* specific = unique_member(alias, sig_alfl, "ALFL");
  const auto* ref_a = unique_member(alias, sig_alfa, "ALFA");
  const auto* kw = unique_member(alias, sig_knam, "KNAM");
  const auto* ext_q = unique_member(alias, sig_aleq, "ALEQ");
  const auto* ext_a = unique_member(alias, sig_alea, "ALEA");
  const auto* ev = unique_member(alias, sig_alfe, "ALFE");
  const auto* ed = unique_member(alias, sig_alfd, "ALFD");

  const bool has_ref = ref_a || kw, has_ext = ext_q || ext_a, has_match = ev || ed;
  if (unsigned(specific != nullptr) + unsigned(has_ref) + unsigned(has_ext) + unsigned(has_match) > 1) {
    throw QuestError("QUST location alias contains multiple Fill Type variants");
  }
  if (specific) {
    alias.fill = QuestSpecificLocationFill{decode_required_form_key(*specific, ctx, "ALFL Specific Location")}
    ;
    return;
  }
  if (has_ref) {
    if (!ref_a) {
      throw QuestError("QUST Reference Alias Location fill requires ALFA");
    }
    std::optional<FormKey> rkw;
    if (kw) {
      rkw = decode_required_form_key(*kw, ctx, "KNAM Keyword");
    }
    alias.fill = QuestReferenceAliasLocationFill{req_i32(*ref_a, "QUST ALFA alias ID must be exactly four bytes"), std::move(rkw)};
    return;
  }
  if (has_ext) {
    std::optional<FormKey> q;
    if (ext_q) {
      q = decode_optional_form_key(*ext_q, ctx, "ALEQ Quest");
    }
    std::optional<std::int32_t> id;
    if (ext_a) {
      id = req_i32(*ext_a, "QUST ALEA external alias ID must be exactly four bytes");
    }
    alias.fill = QuestExternalAliasLocationFill{std::move(q), id};
    return;
  }
  if (has_match) {
    if (!ev || !ed || ev->data.size() != 4 || ed->data.size() != 4) {
      throw QuestError("QUST Find Matching Location requires four-byte ALFE and ALFD");
    }
    alias.fill = QuestFindMatchingLocationFill{read_u32(ev->data), read_u32(ed->data)};
  }
}

bool has_any_member(const QuestAlias& alias, std::initializer_list<std::pair<Signature, const char*>> specs) {
  bool any = false;
  for (const auto& [sig, label] : specs) {
    any |= (unique_member(alias, sig, label) != nullptr);
  }
  return any;
}

QuestAlias take_next_alias(const Record& record, std::size_t& i, std::set<std::uint32_t>& alias_ids) {
  QuestAlias alias;
  alias.kind = alias_kind(record.subrecords[i].signature);
  alias.id = alias_id(record.subrecords[i], alias_label(alias.kind));
  if (!alias_ids.insert(alias.id).second) {
    throw QuestError("QUST contains duplicate Alias ID " + std::to_string(alias.id));
  }
  if (alias.kind == QuestAliasKind::collection) {
    if (i + 2 >= record.subrecords.size() || record.subrecords[i + 1].signature != sig_almi ||
        record.subrecords[i + 2].signature != sig_alst) {
      throw QuestError("QUST collection alias requires ALCS, ALMI, then ALST");
    }
    static_cast<void>(alias_id(record.subrecords[i + 2], "collection ALST"));
    alias.subrecords.push_back(record.subrecords[i++]);
    alias.subrecords.push_back(record.subrecords[i++]);
  }
  const auto prefix = alias.subrecords.size();
  for (; i < record.subrecords.size(); ++i) {
    const auto& m = record.subrecords[i];
    if (alias.subrecords.size() > prefix && is_alias_start(m.signature)) {
      throw QuestError("QUST " + std::string(alias_label(alias.kind)) + " alias begins another alias before required ALED");
    }
    alias.subrecords.push_back(m);
    if (m.signature != sig_aled) {
      continue;
    }
    if (!m.data.empty()) {
      throw QuestError("QUST ALED Alias End marker must be empty");
    }
    ++i;
    return alias;
  }
  throw QuestError("QUST " + std::string(alias_label(alias.kind)) + " alias is missing required ALED end marker");
}

QuestAliases decode_quest_aliases_record(const Plugin& plugin, const FormKey& key, const Record* record,
                                         const RecordIndex* record_index, const FormLinkTypeLookup* owner_types) {
  if (record == nullptr) {
    throw QuestError("QUST record not found: " + key.to_string());
  }
  if (record->header.signature != sig_qust) {
    throw QuestError("record is not QUST: " + key.to_string());
  }
  QuestAliases result;
  std::optional<std::size_t> anam_idx;
  for (std::size_t i = 0; i < record->subrecords.size(); ++i) {
    if (record->subrecords[i].signature != sig_anam) {
      continue;
    }
    if (anam_idx) {
      throw QuestError("QUST contains duplicate ANAM Next Alias ID subrecords");
    }
    if (record->subrecords[i].data.size() != 4) {
      throw QuestError("QUST ANAM Next Alias ID must be exactly four bytes");
    }
    anam_idx = i;
    result.next_alias_id = read_u32(record->subrecords[i].data);
  }
  if (!anam_idx) {
    if (std::none_of(record->subrecords.begin(), record->subrecords.end(),
                     [](const Subrecord& s) { return is_alias_start(s.signature); })) {
      return result;
    }
    throw QuestError("QUST is missing required ANAM Next Alias ID");
  }
  const auto ctx = plugin_form_id_context(plugin);
  std::set<std::uint32_t> alias_ids;
  std::size_t i = *anam_idx + 1;
  while (i < record->subrecords.size() && is_alias_start(record->subrecords[i].signature)) {
    auto alias = take_next_alias(*record, i, alias_ids);
    decode_alias_semantics(alias, &ctx, &plugin, record_index, owner_types);
    result.aliases.push_back(std::move(alias));
  }
  for (; i < record->subrecords.size(); ++i) {
    const auto s = record->subrecords[i].signature;
    if (is_alias_start(s) || s == sig_aled || s == sig_almi) {
      throw QuestError("QUST alias member appears after the Alias array tail boundary");
    }
  }
  return result;
}

}  // namespace

namespace detail {

void decode_collection_alias(QuestAlias& alias) {
  for (std::size_t i = 0; i < alias.subrecords.size();) {
    if (alias.subrecords[i].signature != sig_alcs) {
      ++i;
      continue;
    }
    QuestCollectionEntry e{alias_id(alias.subrecords[i++], "collection ALCS"), std::nullopt};
    if (i < alias.subrecords.size() && alias.subrecords[i].signature == sig_almi) {
      if (alias.subrecords[i].data.size() != 1) {
        throw QuestError("QUST collection alias ALMI must be exactly one byte");
      }
      e.max_initial_fill_count = fio::u8_at(alias.subrecords[i++].data, 0);
    }
    alias.collection_entries.push_back(e);
  }
}

void decode_alias_semantics(QuestAlias& alias, const PluginFormIdContext* ctx, const Plugin* plugin,
                            const RecordIndex* index, const FormLinkTypeLookup* owner_types) {
  alias.unresolved_links.clear();
  t_unresolved = &alias.unresolved_links;
  struct Guard { ~Guard() { t_unresolved = nullptr; } } guard;
  const bool collection = alias.kind == QuestAliasKind::collection;
  if (collection) {
    decode_collection_alias(alias);
  }

  const auto* name = unique_member(alias, sig_alid, "ALID");
  if (alias.kind == QuestAliasKind::reference && !name) {
    throw QuestError("QUST reference alias is missing required ALID Alias Name");
  }
  if (name) {
    alias.name = alias_string(*name, "ALID Alias Name");
  }

  const auto* flags = unique_member(alias, sig_fnam, "FNAM");
  if (!flags && !collection) {
    throw QuestError("QUST " + std::string(alias_label(alias.kind)) + " alias is missing required FNAM Flags");
  }
  if (flags) {
    if (flags->data.size() != 4) {
      throw QuestError("QUST alias FNAM Flags must be exactly four bytes");
    }
    alias.flags = read_u32(flags->data);
  }

  if (const auto* f = unique_member(alias, sig_alfi, "ALFI")) {
    alias.force_into_alias = req_i32(*f, "QUST alias ALFI Force Into Alias must be exactly four bytes");
  }
  if (alias.kind == QuestAliasKind::location) {
    if (const auto* c = unique_member(alias, sig_alcc, "ALCC")) {
      alias.closest_to_alias = req_i32(*c, "QUST location alias ALCC Closest To Alias must be four bytes");
    }
  }

  const bool ref_fill = has_any_member(alias, {{sig_alfr, "ALFR"}, {sig_alua, "ALUA"}, {sig_alfa, "ALFA"},
      {sig_alrt, "ALRT"}, {sig_aleq, "ALEQ"}, {sig_alea, "ALEA"}, {sig_alco, "ALCO"}, {sig_alca, "ALCA"},
      {sig_alcl, "ALCL"}, {sig_alna, "ALNA"}, {sig_alnt, "ALNT"}, {sig_alfe, "ALFE"}, {sig_alfd, "ALFD"},
      {sig_alcc, "ALCC"}});
  const bool loc_fill = has_any_member(alias, {{sig_alfl, "ALFL"}, {sig_alfa, "ALFA"}, {sig_knam, "KNAM"},
      {sig_aleq, "ALEQ"}, {sig_alea, "ALEA"}, {sig_alfe, "ALFE"}, {sig_alfd, "ALFD"}});
  const bool reference_body = alias.kind != QuestAliasKind::location;
  if ((reference_body && ref_fill) || (alias.kind == QuestAliasKind::location && loc_fill)) {
    if (ctx == nullptr) {
      throw QuestError("QUST FormLink-bearing alias fill requires plugin form ID context");
    }
    if (reference_body) {
      decode_reference_fill(alias, *ctx);
    }
    else {
      decode_location_fill(alias, *ctx);
    }
  }
  if (reference_body && ctx != nullptr) {
    decode_alias_extras(alias, *ctx, plugin, index, owner_types);
  }
}

}  // namespace detail

QuestAliases decode_quest_aliases(const Plugin& plugin, const FormKey& key) {
  return decode_quest_aliases_record(plugin, key, find_record(plugin, key), nullptr, nullptr);
}
QuestAliases decode_quest_aliases(const RecordIndex& index, const FormKey& key) {
  return decode_quest_aliases_record(index.plugin(), key, index.find(key), &index, nullptr);
}
QuestAliases decode_quest_aliases(const Plugin& plugin, const FormKey& key, const FormLinkTypeLookup& owner_types) {
  return decode_quest_aliases_record(plugin, key, find_record(plugin, key), nullptr, &owner_types);
}

}  // namespace fo4::forms

namespace fo4::detail {

std::optional<std::uint32_t> highest_quest_alias_id(const Plugin& plugin, const FormKey& record_key) {
  std::optional<std::uint32_t> highest;
  try {
    for (const auto& alias : forms::decode_quest_aliases(plugin, record_key).aliases) {
      highest = highest ? std::max(*highest, alias.id) : alias.id;
    }
  } catch (const forms::QuestError& error) {
    throw QuestAliasesUndecodable(error.what());
  }
  return highest;
}

}  // namespace fo4::detail

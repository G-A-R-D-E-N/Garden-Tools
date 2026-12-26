#include "fo4/forms/quest.hpp"
#include "fo4/schema/ctda.hpp"
#include "quest_aliases_internal.hpp"

#include <set>
#include <type_traits>
#include <variant>

namespace fo4::forms {
using namespace detail;
namespace {

void require_kind(const QuestAlias& a, QuestAliasKind expected, const char* msg) {
  if (a.kind != expected) {
    throw QuestError(msg);
  }
}

QuestAlias encode_base_alias(const QuestAliasCreation& c) {
  QuestAlias alias;
  alias.kind = c.kind;
  alias.id = c.id;
  if (!c.flags) {
    throw QuestError("QUST reference/location alias creation requires FNAM Flags");
  }
  if (c.kind == QuestAliasKind::reference && !c.name) {
    throw QuestError("QUST reference alias creation requires ALID Alias Name");
  }
  if (c.kind == QuestAliasKind::reference && c.closest_to_alias) {
    throw QuestError("QUST reference aliases use ALCC only inside Find Matching Reference");
  }
  if (c.max_initial_fill_count) {
    throw QuestError("QUST reference/location aliases do not use collection ALMI");
  }
  if (!c.collection_entries.empty()) {
    throw QuestError("QUST collection entries are valid only on collection aliases");
  }

  alias.subrecords.push_back(make_subrecord(c.kind == QuestAliasKind::reference ? sig_alst : sig_alls, write_u32(c.id)));
  if (c.name) {
    alias.subrecords.push_back(make_subrecord(sig_alid, zstring(*c.name)));
  }
  alias.subrecords.push_back(make_subrecord(sig_fnam, write_u32(*c.flags)));
  if (c.force_into_alias) {
    alias.subrecords.push_back(make_subrecord(sig_alfi, write_i32(*c.force_into_alias)));
  }
  alias.subrecords.push_back(make_subrecord(sig_aled));
  return alias;
}

void append_matching_ref_fill(std::vector<Subrecord>& m, const QuestFindMatchingReferenceFill& v) {
  std::visit([&](const auto& sel) {
    using S = std::decay_t<decltype(sel)>;
    if constexpr (std::is_same_v<S, QuestMatchingReferenceNearAlias>) {
      if (sel.type > 1u) {
        throw QuestError("QUST ALNT match type must be 0 or 1");
      }
      m.push_back(make_subrecord(sig_alna, write_i32(sel.alias)));
      m.push_back(make_subrecord(sig_alnt, write_u32(sel.type)));
    } else if constexpr (std::is_same_v<S, QuestMatchingReferenceEvent>) {
      m.push_back(make_subrecord(sig_alfe, write_u32(sel.event)));
      m.push_back(make_subrecord(sig_alfd, write_u32(sel.data)));
    } else if constexpr (std::is_same_v<S, QuestMatchingReferenceClosest>) {
      m.push_back(make_subrecord(sig_alcc, write_i32(sel.alias)));
    }
  }, v.selector);
}

void append_location_fill(const QuestAlias& alias, const QuestAliasFill& fill, const PluginFormIdContext& ctx,
                          std::vector<Subrecord>& m) {
  std::visit([&](const auto& v) {
    using T = std::decay_t<decltype(v)>;
    if constexpr (std::is_same_v<T, QuestSpecificLocationFill>) {
      require_kind(alias, QuestAliasKind::location, "Specific Location fill is valid only on location aliases");
      m.push_back(encoded_form_key(sig_alfl, v.location, ctx));
    } else if constexpr (std::is_same_v<T, QuestReferenceAliasLocationFill>) {
      require_kind(alias, QuestAliasKind::location, "Reference Alias Location fill is valid only on location aliases");
      m.push_back(make_subrecord(sig_alfa, write_i32(v.alias)));
      if (v.keyword) {
        m.push_back(encoded_form_key(sig_knam, *v.keyword, ctx));
      }
    } else if constexpr (std::is_same_v<T, QuestExternalAliasLocationFill>) {
      require_kind(alias, QuestAliasKind::location, "External Alias Location fill is valid only on location aliases");
      if (!v.quest && !v.alias) {
        throw QuestError("External Alias Location fill must contain ALEQ or ALEA");
      }
      if (v.quest) {
        m.push_back(encoded_form_key(sig_aleq, *v.quest, ctx));
      }
      if (v.alias) {
        m.push_back(make_subrecord(sig_alea, write_i32(*v.alias)));
      }
    } else if constexpr (std::is_same_v<T, QuestFindMatchingLocationFill>) {
      require_kind(alias, QuestAliasKind::location, "Find Matching Location fill is valid only on location aliases");
      m.push_back(make_subrecord(sig_alfe, write_u32(v.event)));
      m.push_back(make_subrecord(sig_alfd, write_u32(v.data)));
    }
  }, fill);
}

void insert_alias_fill(QuestAlias& alias, const QuestAliasFill& fill, const PluginFormIdContext& ctx) {
  if (std::holds_alternative<std::monostate>(fill)) {
    return;
  }
  std::vector<Subrecord> m;
  std::visit([&](const auto& v) {
    using T = std::decay_t<decltype(v)>;
    if constexpr (std::is_same_v<T, QuestSpecificReferenceFill>) {
      require_kind(alias, QuestAliasKind::reference, "Specific Reference fill is valid only on reference aliases");
      m.push_back(encoded_optional_form_key(sig_alfr, v.reference, ctx));
    } else if constexpr (std::is_same_v<T, QuestUniqueActorFill>) {
      require_kind(alias, QuestAliasKind::reference, "Unique Actor fill is valid only on reference aliases");
      m.push_back(encoded_form_key(sig_alua, v.actor, ctx));
    } else if constexpr (std::is_same_v<T, QuestLocationAliasReferenceFill>) {
      require_kind(alias, QuestAliasKind::reference, "Location Alias Reference fill is valid only on reference aliases");
      m.push_back(make_subrecord(sig_alfa, write_i32(v.alias)));
      m.push_back(encoded_form_key(sig_alrt, v.reference_type, ctx));
    } else if constexpr (std::is_same_v<T, QuestExternalAliasReferenceFill>) {
      require_kind(alias, QuestAliasKind::reference, "External Alias Reference fill is valid only on reference aliases");
      if (v.quest) {
        m.push_back(encoded_form_key(sig_aleq, *v.quest, ctx));
      }
      m.push_back(make_subrecord(sig_alea, write_i32(v.alias)));
    } else if constexpr (std::is_same_v<T, QuestCreateReferenceFill>) {
      require_kind(alias, QuestAliasKind::reference, "Create Reference fill is valid only on reference aliases");
      if (v.create_mode != 0 && v.create_mode != 0x8000u) {
        throw QuestError("QUST ALCA Create mode must be 0 (At) or 0x8000 (In)");
      }
      if (v.level > 4u) {
        throw QuestError("QUST ALCL Level must be 0..4 (Easy, Medium, Hard, VeryHard, None)");
      }
      m.push_back(encoded_optional_form_key(sig_alco, v.object, ctx));
      m.push_back(make_subrecord(sig_alca, write_i16_u16(v.alias, v.create_mode)));
      m.push_back(make_subrecord(sig_alcl, write_u32(v.level)));
    } else if constexpr (std::is_same_v<T, QuestFindMatchingReferenceFill>) {
      require_kind(alias, QuestAliasKind::reference, "Find Matching Reference fill is valid only on reference aliases");
      append_matching_ref_fill(m, v);
    } else {
      append_location_fill(alias, fill, ctx, m);
    }
  }, fill);
  insert_before_aled(alias, std::move(m));
}

void insert_tail_fields(QuestAlias& alias, const QuestAliasCreation& c) {
  if (!c.conditions.empty()) {
    insert_before_aled(alias, fo4::serialize_ctda_run(c.conditions));
  }
  if (c.closest_to_alias) {
    require_kind(alias, QuestAliasKind::location, "QUST Closest To Alias is valid only on location aliases");
    insert_before_aled(alias, {make_subrecord(sig_alcc, write_i32(*c.closest_to_alias))});
  }
}

// Constraint: each entry is one ALCS, ALMI, ALST..ALED unit; the game fails the load without ALMI or ALST.
template <class Encode>
QuestAlias encode_collection_alias(const QuestAliasCreation& c, Encode&& encode_body) {
  auto entries = c.collection_entries;
  if (entries.empty()) {
    entries.push_back({c.id, c.max_initial_fill_count});
  }
  else if (c.max_initial_fill_count) {
    throw QuestError("QUST collection aliases cannot mix entries with max_initial_fill_count");
  }
  QuestAlias alias;
  std::set<std::uint32_t> ids;
  for (const auto& e : entries) {
    if (!ids.insert(e.id).second) {
      throw QuestError("QUST collection alias contains duplicate ALCS id " + std::to_string(e.id));
    }
    auto body = c;
    body.kind = QuestAliasKind::reference;
    body.id = e.id;
    body.name = c.name.value_or(std::string_view{});
    body.flags = c.flags.value_or(0u);
    body.max_initial_fill_count.reset();
    body.collection_entries.clear();
    auto unit = encode_body(body);
    const auto max = e.max_initial_fill_count.value_or(1);
    unit.subrecords.insert(unit.subrecords.begin(), {make_subrecord(sig_alcs, write_u32(e.id)),
                                                     make_subrecord(sig_almi, {std::byte{max}})});
    if (alias.subrecords.empty()) {
      alias = std::move(unit);
      alias.kind = QuestAliasKind::collection;
    } else {
      alias.subrecords.insert(alias.subrecords.end(), unit.subrecords.begin(), unit.subrecords.end());
    }
    alias.collection_entries.push_back({e.id, max});
  }
  return alias;
}

}  // namespace

QuestAlias encode_quest_alias(const QuestAliasCreation& c) {
  if (c.kind == QuestAliasKind::collection) {
    return encode_collection_alias(c, [](const QuestAliasCreation& body) { return encode_quest_alias(body); });
  }
  if (!std::holds_alternative<std::monostate>(c.fill)) {
    throw QuestError("QUST FormLink-bearing Fill Type encoding requires a plugin context");
  }
  if (has_reference_extras(c)) {
    throw QuestError("QUST alias extra FormLinks require a plugin context");
  }
  auto alias = encode_base_alias(c);
  insert_tail_fields(alias, c);
  decode_alias_semantics(alias, nullptr, nullptr, nullptr);
  return alias;
}

QuestAlias encode_quest_alias(const Plugin& plugin, const QuestAliasCreation& c) {
  if (c.kind == QuestAliasKind::collection) {
    return encode_collection_alias(c, [&](const QuestAliasCreation& body) { return encode_quest_alias(plugin, body); });
  }
  auto alias = encode_base_alias(c);
  const auto ctx = plugin_form_id_context(plugin);
  insert_alias_fill(alias, c.fill, ctx);
  if (!c.conditions.empty()) {
    insert_before_aled(alias, fo4::serialize_ctda_run(c.conditions));
  }
  insert_alias_extras(alias, c, ctx);
  if (c.closest_to_alias) {
    require_kind(alias, QuestAliasKind::location, "QUST Closest To Alias is valid only on location aliases");
    insert_before_aled(alias, {make_subrecord(sig_alcc, write_i32(*c.closest_to_alias))});
  }
  decode_alias_semantics(alias, &ctx, &plugin, nullptr);
  return alias;
}

}  // namespace fo4::forms

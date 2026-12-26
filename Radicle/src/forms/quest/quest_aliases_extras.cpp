#include "fo4/forms/quest.hpp"
#include "quest_aliases_internal.hpp"

#include <cmath>

namespace fo4::forms {
using namespace detail;
namespace {

void append_form_id(std::vector<std::byte>& packed, const FormKey& key, const PluginFormIdContext& ctx) {
  try {
    fio::append_le(packed, encode_plugin_form_id(key, ctx).value());
  } catch (const FormIdError& e) {
    throw QuestError("QUST alias FormLink cannot be encoded: " + std::string(e.what()));
  }
}

QuestAliasItemExtra decode_coed_member(const Subrecord& m, const PluginFormIdContext& ctx, const Plugin* plugin,
                                       const RecordIndex* index, const FormLinkTypeLookup* owner_types) {
  if (m.data.size() != 12) {
    throw QuestError("QUST alias COED must be exactly twelve bytes");
  }
  QuestAliasItemExtra extra;
  extra.owner = decode_optional_form_key_at(m.data, 0, sig_coed, ctx, "COED owner");
  extra.item_condition = read_f32(m.data, 8);
  if (!std::isfinite(extra.item_condition)) {
    throw QuestError("QUST alias COED item condition must be finite");
  }
  std::optional<Signature> owner_sig;
  if (extra.owner && owner_types) {
    owner_sig = (*owner_types)(*extra.owner);
  }
  else if (extra.owner && plugin) {
    if (const Record* r = index ? index->find(*extra.owner) : find_record(*plugin, *extra.owner)) {
      owner_sig = r->header.signature;
    }
  }
  if (owner_sig == sig_fact) {
    extra.required_rank = read_i32(m.data, 4);
  }
  else if (owner_sig == sig_npc_) {
    extra.global = decode_optional_form_key_at(m.data, 4, sig_coed, ctx, "COED global");
  }
  return extra;
}

struct ItemCounts { std::size_t cnto{0}, coed_total{0}, coed_before{0}; };

ItemCounts count_item_members(const QuestAlias& alias) {
  ItemCounts c;
  bool seen_coct = false;
  for (const auto& m : alias.subrecords) {
    if (m.signature == sig_coct) {
      seen_coct = true;
    }
    else if (m.signature == sig_cnto) {
      ++c.cnto;
    }
    else if (m.signature == sig_coed) {
      ++c.coed_total;
      if (!seen_coct) {
        ++c.coed_before;
      }
    }
  }
  return c;
}

bool append_cnto_item(QuestAlias& alias, const Subrecord& m, const PluginFormIdContext& ctx) {
  if (m.data.size() != 8) {
    throw QuestError("QUST alias CNTO must be exactly eight bytes");
  }
  const auto key = decode_optional_form_key_at(m.data, 0, sig_cnto, ctx, "CNTO");
  if (key) {
    alias.items.push_back({*key, read_i32(m.data, 4), {}});
  }
  return key.has_value();
}

void decode_alias_items(QuestAlias& alias, const PluginFormIdContext& ctx, const Plugin* plugin,
                        const RecordIndex* index, const FormLinkTypeLookup* owner_types) {
  const auto counts = count_item_members(alias);
  const auto* coct = unique_member(alias, sig_coct, "COCT");
  if (!coct) {
    if (counts.cnto != 0) {
      throw QuestError("QUST alias CNTO is missing COCT");
    }
    if (counts.coed_before != 0) {
      throw QuestError("QUST alias COED is missing preceding CNTO");
    }
    return;
  }
  if (counts.coed_before != 0) {
    throw QuestError("QUST alias COED is missing preceding CNTO");
  }
  if (coct->data.size() != 4) {
    throw QuestError("QUST alias COCT must be exactly four bytes");
  }
  const auto expected = read_u32(coct->data);
  std::size_t seen = 0, coed_seen = 0;
  bool after_coct = false, item_open = false, item_has_extra = false;
  for (const auto& m : alias.subrecords) {
    if (m.signature == sig_coct) {
      after_coct = true;
      continue;
    }
    if (!after_coct) {
      continue;
    }
    if (m.signature == sig_cnto) {
      if (seen == expected) {
        throw QuestError("QUST alias COCT does not match CNTO");
      }
      item_open = append_cnto_item(alias, m, ctx);
      item_has_extra = false;
      ++seen;
    } else if (m.signature == sig_coed) {
      if (seen == 0 || item_has_extra) {
        throw QuestError("QUST alias COED is missing preceding CNTO");
      }
      auto extra = decode_coed_member(m, ctx, plugin, index, owner_types);
      if (item_open) {
        alias.items.back().extra = std::move(extra);
      }
      item_has_extra = true;
      item_open = false;
      ++coed_seen;
    } else {
      break;
    }
  }
  if (seen != expected) {
    throw QuestError("QUST alias COCT does not match CNTO");
  }
  if (coed_seen != counts.coed_total) {
    throw QuestError("QUST alias COED is missing preceding CNTO");
  }
}

void encode_alias_items(std::vector<Subrecord>& extra, const std::vector<QuestAliasItem>& items, const PluginFormIdContext& ctx) {
  if (items.empty()) {
    return;
  }
  extra.push_back(make_subrecord(sig_coct, write_u32(static_cast<std::uint32_t>(items.size()))));
  for (const auto& item : items) {
    if (item.count < 1) {
      throw QuestError("QUST alias item count must be at least 1");
    }
    std::vector<std::byte> cnto;
    append_form_id(cnto, item.item, ctx);
    fio::append_le(cnto, item.count);
    extra.push_back(make_subrecord(sig_cnto, std::move(cnto)));
    if (!item.extra) {
      continue;
    }
    const auto& ed = *item.extra;
    if (ed.global && ed.required_rank) {
      throw QuestError("QUST alias COED cannot set both global and requiredRank");
    }
    if (!std::isfinite(ed.item_condition)) {
      throw QuestError("QUST alias COED item condition must be finite");
    }
    std::vector<std::byte> coed;
    if (ed.owner) {
      append_form_id(coed, *ed.owner, ctx);
    }
    else {
      fio::append_le(coed, std::uint32_t{0});
    }
    if (ed.global) {
      append_form_id(coed, *ed.global, ctx);
    }
    else if (ed.required_rank) {
      fio::append_le(coed, *ed.required_rank);
    }
    else {
      fio::append_le(coed, std::uint32_t{0});
    }
    fio::append_le(coed, ed.item_condition);
    extra.push_back(make_subrecord(sig_coed, std::move(coed)));
  }
}

}  // namespace

namespace detail {

void decode_alias_extras(QuestAlias& alias, const PluginFormIdContext& ctx, const Plugin* plugin,
                         const RecordIndex* index, const FormLinkTypeLookup* owner_types) {
  if (alias.kind == QuestAliasKind::location) {
    return;
  }
  const auto* ksiz = unique_member(alias, sig_ksiz, "KSIZ");
  const auto* kwda = unique_member(alias, sig_kwda, "KWDA");
  if (ksiz || kwda) {
    if (!ksiz || !kwda) {
      throw QuestError("QUST alias keywords require both KSIZ and KWDA");
    }
    if (ksiz->data.size() != 4) {
      throw QuestError("QUST alias KSIZ must be exactly four bytes");
    }
    if (kwda->data.size() % 4 != 0) {
      throw QuestError("QUST alias KWDA must be a multiple of four bytes");
    }
    const auto count = read_u32(ksiz->data);
    if (count != kwda->data.size() / 4) {
      throw QuestError("QUST alias KSIZ does not match KWDA");
    }
    for (std::uint32_t n = 0; n < count; ++n) {
      if (auto k = decode_optional_form_key_at(kwda->data, n * 4u, sig_kwda, ctx, "KWDA")) {
        alias.keywords.push_back(*k);
      }
    }
  }
  decode_alias_items(alias, ctx, plugin, index, owner_types);

  const auto opt = [&](Signature s, std::string_view l, std::optional<FormKey>& out) {
    if (const auto* m = unique_member(alias, s, l)) {
      out = decode_optional_form_key(*m, ctx, l);
    }
  };
  opt(sig_spor, "SPOR", alias.spectator_override);
  opt(sig_ocor, "OCOR", alias.observe_dead_body_override);
  opt(sig_gwor, "GWOR", alias.guard_warn_override);
  opt(sig_ecor, "ECOR", alias.combat_override);
  if (const auto* alla = unique_member(alias, sig_alla, "ALLA")) {
    if (alla->data.size() % 8 != 0) {
      throw QuestError("QUST alias ALLA must be a multiple of eight bytes");
    }
    for (std::size_t o = 0; o < alla->data.size(); o += 8) {
      auto kw = decode_optional_form_key_at(alla->data, o, sig_alla, ctx, "ALLA");
      if (!kw && read_i32(alla->data, o) != 0) {
        continue;
      }
      alias.linked_aliases.push_back({kw, read_i32(alla->data, o + 4)});
    }
  }
  opt(sig_aldn, "ALDN", alias.display_name);
  opt(sig_alfv, "ALFV", alias.forced_voice);
  opt(sig_aldi, "ALDI", alias.death_item);
  const auto rep = [&](Signature s, std::string_view l, std::vector<FormKey>& out) {
    for (const auto& m : alias.subrecords) {
      if (m.signature == s) {
        if (auto k = decode_optional_form_key(m, ctx, l)) {
          out.push_back(*k);
        }
      }
    }
  };
  rep(sig_alsp, "ALSP", alias.spells);
  rep(sig_alfc, "ALFC", alias.factions);
  rep(sig_alpc, "ALPC", alias.packages);
  opt(sig_vtck, "VTCK", alias.voice_types);
}

bool has_reference_extras(const QuestAliasCreation& c) {
  return !c.keywords.empty() || !c.items.empty() || !c.linked_aliases.empty() || !c.spells.empty() ||
         !c.factions.empty() || !c.packages.empty() || c.spectator_override || c.observe_dead_body_override ||
         c.guard_warn_override || c.combat_override || c.display_name || c.forced_voice || c.death_item || c.voice_types;
}

void insert_alias_extras(QuestAlias& alias, const QuestAliasCreation& c, const PluginFormIdContext& ctx) {
  if (!has_reference_extras(c)) {
    return;
  }
  if (alias.kind != QuestAliasKind::reference) {
    throw QuestError("QUST keywords, items, linked aliases, package-list overrides, "
                     "display name, voice, death item, spells, factions, and packages "
                     "are valid only on reference aliases");
  }
  std::vector<Subrecord> extra;
  if (!c.keywords.empty()) {
    extra.push_back(make_subrecord(sig_ksiz, write_u32(static_cast<std::uint32_t>(c.keywords.size()))));
    std::vector<std::byte> packed;
    packed.reserve(c.keywords.size() * 4);
    for (const auto& k : c.keywords) {
      append_form_id(packed, k, ctx);
    }
    extra.push_back(make_subrecord(sig_kwda, std::move(packed)));
  }
  encode_alias_items(extra, c.items, ctx);
  const auto emit_opt = [&](Signature s, const std::optional<FormKey>& k) { if (k) { extra.push_back(encoded_form_key(s, *k, ctx)); } };
  emit_opt(sig_spor, c.spectator_override);
  emit_opt(sig_ocor, c.observe_dead_body_override);
  emit_opt(sig_gwor, c.guard_warn_override);
  emit_opt(sig_ecor, c.combat_override);
  if (!c.linked_aliases.empty()) {
    std::vector<std::byte> alla;
    alla.reserve(c.linked_aliases.size() * 8);
    for (const auto& l : c.linked_aliases) {
      if (l.keyword) {
        append_form_id(alla, *l.keyword, ctx);
      }
      else {
        fio::append_le(alla, std::uint32_t{0});
      }
      fio::append_le(alla, l.alias);
    }
    extra.push_back(make_subrecord(sig_alla, std::move(alla)));
  }
  emit_opt(sig_aldn, c.display_name);
  emit_opt(sig_alfv, c.forced_voice);
  emit_opt(sig_aldi, c.death_item);
  for (const auto& k : c.spells) {
    extra.push_back(encoded_form_key(sig_alsp, k, ctx));
  }
  for (const auto& k : c.factions) {
    extra.push_back(encoded_form_key(sig_alfc, k, ctx));
  }
  for (const auto& k : c.packages) {
    extra.push_back(encoded_form_key(sig_alpc, k, ctx));
  }
  emit_opt(sig_vtck, c.voice_types);
  insert_before_aled(alias, std::move(extra));
}

}  // namespace detail
}  // namespace fo4::forms

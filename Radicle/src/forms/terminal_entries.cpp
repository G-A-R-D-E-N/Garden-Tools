#include "fo4/forms/ui_records.hpp"
#include "form_io.hpp"

#include "fo4/plugin_core/record_edit.hpp"

#include <utility>

namespace fo4::forms {
namespace {

constexpr std::size_t k_max_entries = 65535;
bool is_cond(Signature s) {
  return s == sig_ctda || s == sig_cis1 || s == sig_cis2;
}
bool is_item_member(Signature s) {
  return s == sig_rnam || s == sig_anam || s == sig_itid || s == sig_unam || s == sig_vnam || s == sig_tnam;
}
bool opens_block(Signature s) {
  return s == sig_bsiz || s == sig_btxt || s == sig_isiz || s == sig_itxt;
}
bool is_prefix(Signature s) {
  return s == sig_edid || s == sig_vmad || s == sig_obnd || s == sig_ptrn;
}

struct Existing {
  std::size_t block_start{0};
  std::vector<Subrecord> tail;
  bool had_bsiz{false}, had_isiz{false};
  std::vector<std::vector<Subrecord>> body_conditions, item_conditions;
};

std::optional<Existing> read_existing(const Record& record) {
  const auto& src = record.subrecords;
  Existing out;
  const auto first = std::find_if(src.begin(), src.end(), [](const Subrecord& s) { return opens_block(s.signature); });
  out.block_start = static_cast<std::size_t>(first - src.begin());
  enum class Owner { none, body, item } owner = Owner::none;
  for (auto at = first; at != src.end(); ++at) {
    const auto sig = at->signature;
    if (sig == sig_bsiz || sig == sig_isiz) {
      (sig == sig_bsiz ? out.had_bsiz : out.had_isiz) = true;
      owner = Owner::none;
    }
    else if (sig == sig_btxt) {
      out.body_conditions.emplace_back();
      owner = Owner::body;
    }
    else if (sig == sig_itxt) {
      out.item_conditions.emplace_back();
      owner = Owner::item;
    }
    else if (is_cond(sig) && owner != Owner::none) {
      (owner == Owner::body ? out.body_conditions : out.item_conditions).back().push_back(*at);
    }
    else if (!(is_item_member(sig) && owner == Owner::item)) {
      for (auto rest = at; rest != src.end(); ++rest) {
        if (opens_block(rest->signature) || is_cond(rest->signature) || is_item_member(rest->signature)) {
          return std::nullopt;
        }
      }
      out.tail.assign(at, src.end());
      break;
    }
  }
  return out;
}

TerminalEntriesWrite check_lstring(const schema::LocalizedString& v, bool localized, bool allow_empty) {
  if (v.localized() != localized) {
    return TerminalEntriesWrite::localization_mismatch;
  }
  if (localized) {
    return TerminalEntriesWrite::written;
  }
  return (v.text && v.text->find('\0') == std::string::npos && (allow_empty || !v.text->empty()))
             ? TerminalEntriesWrite::written : TerminalEntriesWrite::invalid_text;
}

TerminalEntriesWrite check_entries(const TerminalEntries& entries, const Existing& existing, bool localized) {
  if (entries.body.size() > k_max_entries || entries.items.size() > k_max_entries) {
    return TerminalEntriesWrite::too_many_entries;
  }
  std::vector<const schema::LocalizedString*> req, opt;
  if (entries.header) {
    opt.push_back(&*entries.header);
  }
  if (entries.welcome) {
    opt.push_back(&*entries.welcome);
  }
  for (const auto& b : entries.body) {
    if (b.from && *b.from >= existing.body_conditions.size()) {
      return TerminalEntriesWrite::unknown_source;
    }
    req.push_back(&b.text);
  }
  for (const auto& it : entries.items) {
    if (it.from && *it.from >= existing.item_conditions.size()) {
      return TerminalEntriesWrite::unknown_source;
    }
    if (it.image.find('\0') != std::string::npos) {
      return TerminalEntriesWrite::invalid_text;
    }
    req.push_back(&it.text);
    if (it.response) {
      opt.push_back(&*it.response);
    }
    if (it.display) {
      opt.push_back(&*it.display);
    }
  }
  for (const auto* v : req) {
    if (const auto s = check_lstring(*v, localized, false); s != TerminalEntriesWrite::written) {
      return s;
    }
  }
  for (const auto* v : opt) {
    if (const auto s = check_lstring(*v, localized, true); s != TerminalEntriesWrite::written) {
      return s;
    }
  }
  return TerminalEntriesWrite::written;
}

void emit_entries(std::vector<Subrecord>& out, const TerminalEntries& entries, const Existing& existing,
                  const std::vector<std::optional<std::uint32_t>>& submenus) {
  if (!entries.body.empty() || existing.had_bsiz) {
    out.push_back(make_subrecord(sig_bsiz, fio::le_bytes(static_cast<std::uint32_t>(entries.body.size()))));
  }
  for (const auto& b : entries.body) {
    out.push_back(make_subrecord(sig_btxt, schema::write_localized_string(b.text)));
    if (b.from) {
      const auto& k = existing.body_conditions[*b.from];
      out.insert(out.end(), k.begin(), k.end());
    }
  }
  if (!entries.items.empty() || existing.had_isiz) {
    out.push_back(make_subrecord(sig_isiz, fio::le_bytes(static_cast<std::uint32_t>(entries.items.size()))));
  }
  for (std::size_t i = 0; i < entries.items.size(); ++i) {
    const auto& it = entries.items[i];
    out.push_back(make_subrecord(sig_itxt, schema::write_localized_string(it.text)));
    if (it.response) {
      out.push_back(make_subrecord(sig_rnam, schema::write_localized_string(*it.response)));
    }
    out.push_back(make_subrecord(sig_anam, {static_cast<std::byte>(it.type)}));
    out.push_back(make_subrecord(sig_itid, fio::le_bytes(it.id)));
    const auto kind = it.type & 0x3C;
    if (it.display && (kind == 0 || (kind & 0x08) != 0)) {
      out.push_back(make_subrecord(sig_unam, schema::write_localized_string(*it.display)));
    }
    if (!it.image.empty() && (kind == 0 || (kind & 0x10) != 0)) {
      out.push_back(make_subrecord(sig_vnam, encode_zstring(it.image)));
    }
    if (submenus[i] && (kind == 0 || (kind & 0x04) != 0)) {
      out.push_back(make_subrecord(sig_tnam, fio::le_bytes(*submenus[i])));
    }
    if (it.from) {
      const auto& k = existing.item_conditions[*it.from];
      out.insert(out.end(), k.begin(), k.end());
    }
  }
  out.insert(out.end(), existing.tail.begin(), existing.tail.end());
}

}  // namespace

TerminalEntriesWrite set_terminal_entries(Plugin& plugin, const FormKey& record_key, const TerminalEntries& entries) {
  auto* record = fo4::detail::locate_mutable_record(plugin, record_key);
  if (!record) {
    return TerminalEntriesWrite::record_missing;
  }
  if (record->header.signature != sig_term) {
    return TerminalEntriesWrite::unsupported_record;
  }
  require_decodable(*record);

  const auto existing = read_existing(*record);
  if (!existing) {
    return TerminalEntriesWrite::unexpected_layout;
  }
  if (const auto s = check_entries(entries, *existing, plugin.header.tes4_flags.is_localized()); s != TerminalEntriesWrite::written) {
    return s;
  }

  const auto ctx = plugin_form_id_context(plugin);
  std::vector<std::optional<std::uint32_t>> submenus;
  submenus.reserve(entries.items.size());
  for (const auto& it : entries.items) {
    if (!it.submenu) {
      submenus.emplace_back();
      continue;
    }
    try {
      submenus.emplace_back(encode_plugin_form_id(*it.submenu, ctx).value());
    }
    catch (const FormIdError&) {
      return TerminalEntriesWrite::unknown_submenu;
    }
  }

  std::vector<Subrecord> out;
  for (std::size_t i = 0; i < existing->block_start; ++i) {
    if (record->subrecords[i].signature != sig_nam0 && record->subrecords[i].signature != sig_wnam) {
      out.push_back(record->subrecords[i]);
    }
  }
  std::size_t pos = 0;
  for (std::size_t i = 0; i < out.size(); ++i) {
    if (is_prefix(out[i].signature)) {
      pos = i + 1;
    }
  }
  std::vector<Subrecord> texts;
  if (entries.header) {
    texts.push_back(make_subrecord(sig_nam0, schema::write_localized_string(*entries.header)));
  }
  if (entries.welcome) {
    texts.push_back(make_subrecord(sig_wnam, schema::write_localized_string(*entries.welcome)));
  }
  out.insert(out.begin() + static_cast<std::ptrdiff_t>(pos), texts.begin(), texts.end());

  emit_entries(out, entries, *existing, submenus);
  record->subrecords = std::move(out);
  fo4::detail::mark_record_modified(plugin, *record);
  return TerminalEntriesWrite::written;
}

}  // namespace fo4::forms

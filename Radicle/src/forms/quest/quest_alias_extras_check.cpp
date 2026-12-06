#include "fo4/forms/quest_alias_extras_check.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string_view>

namespace fo4::forms {

namespace {

enum class Phase {
  keywords,
  items,
  spor,
  ocor,
  gwor,
  ecor,
  linked,
  display,
  forced_voice,
  death_item,
  spells,
  factions,
  packages,
  voice_types,
  done
};

template <class T>
T read_at(std::span<const std::byte> data, std::size_t offset) {
  T value{};
  std::memcpy(&value, data.data() + offset, sizeof(T));
  return value;
}

bool four_bytes(const Subrecord& member) { return member.data.size() == 4; }

std::string alias_message(std::string_view slot, std::string_view rest) {
  return "existing QUST alias " + std::string(slot) + std::string(rest);
}

struct Checker {
  std::span<const Subrecord> members;
  const ConflictGraph& graph;
  PluginFormIdContext context;

  std::string sig(std::size_t index) const { return members[index].signature.to_string(); }

  std::optional<std::string> typed_link(std::span<const std::byte> data,
                                        std::size_t offset,
                                        std::initializer_list<std::string_view> accepted,
                                        bool base_objects,
                                        std::string_view slot,
                                        bool allow_null = false) const {
    if (offset + 4 > data.size()) return alias_message(slot, " cannot be reconstructed");
    const auto raw = read_at<std::uint32_t>(data, offset);
    if (raw == 0) {
      if (allow_null) return std::nullopt;
      return alias_message(slot, " is null");
    }
    FormKey key;
    try {
      key = resolve_plugin_form_id(RawFormId{raw}, context);
    } catch (const FormIdError&) {
      return alias_message(slot, " cannot be reconstructed");
    }
    const auto* winner = graph.winner(key);
    if (winner == nullptr) return alias_message(slot, " does not resolve to a loaded record");
    if (base_objects) {
      if (!schema::is_sig_base_object(winner->signature)) {
        return alias_message(slot, " is a " + winner->signature.to_string() + ", but this slot holds an item");
      }
      return std::nullopt;
    }
    const auto signature = winner->signature.to_string();
    for (const auto name : accepted) {
      if (signature == name) return std::nullopt;
    }
    return alias_message(slot, " is a " + signature + ", which this adapter cannot reconstruct");
  }

  std::optional<std::string> item_extra(const Subrecord& member) const {
    if (member.data.size() != 12) return std::string("existing QUST alias item extra cannot be reconstructed");
    if (!std::isfinite(read_at<float>(member.data, 8))) {
      return std::string("existing QUST alias item extra itemCondition cannot be reconstructed");
    }
    const auto owner_raw = read_at<std::uint32_t>(member.data, 0);
    if (owner_raw == 0) {
      if (read_at<std::uint32_t>(member.data, 4) != 0) {
        return std::string("existing QUST alias item extra unused owner data cannot be reconstructed");
      }
      return std::nullopt;
    }
    if (auto error = typed_link(member.data, 0, {"NPC_", "FACT"}, false, "item extra owner")) return error;
    const auto* owner = graph.winner(resolve_plugin_form_id(RawFormId{owner_raw}, context));
    if (owner->signature.to_string() == "NPC_") {
      return typed_link(member.data, 4, {"GLOB"}, false, "item extra global", true);
    }
    return std::nullopt;
  }

  std::optional<std::string> run() const {
    auto phase = Phase::keywords;
    std::size_t i = 0;
    const auto out_of_order = std::string("existing QUST alias extra members are out of order");
    const auto is_extra_start = [](std::string_view name) {
      return name == "KSIZ" || name == "KWDA" || name == "COCT" || name == "CNTO" || name == "COED" ||
             name == "SPOR" || name == "OCOR" || name == "GWOR" || name == "ECOR" || name == "ALLA" ||
             name == "ALDN" || name == "ALFV" || name == "ALDI" || name == "ALSP" || name == "ALFC" ||
             name == "ALPC" || name == "VTCK";
    };
    while (i < members.size() && sig(i) != "ALED" && !is_extra_start(sig(i))) ++i;
    while (i < members.size() && sig(i) != "ALED") {
      const auto name = sig(i);
      if (name == "KSIZ") {
        if (phase > Phase::keywords) return out_of_order;
        if (i + 1 >= members.size() || sig(i + 1) != "KWDA") {
          return std::string("existing QUST alias KSIZ is missing KWDA");
        }
        if (!four_bytes(members[i]) || members[i + 1].data.size() % 4 != 0) {
          return std::string("existing QUST alias keywords cannot be reconstructed");
        }
        const auto count = read_at<std::uint32_t>(members[i].data, 0);
        if (count != members[i + 1].data.size() / 4) {
          return std::string("existing QUST alias KSIZ does not match KWDA");
        }
        for (std::uint32_t n = 0; n < count; ++n) {
          if (auto error = typed_link(members[i + 1].data, n * 4u, {"KYWD"}, false, "keywords")) return error;
        }
        i += 2;
        phase = Phase::items;
        continue;
      }
      if (name == "KWDA") return std::string("existing QUST alias KWDA is missing KSIZ");
      if (name == "COCT") {
        if (phase > Phase::items) return out_of_order;
        if (!four_bytes(members[i])) return std::string("existing QUST alias items cannot be reconstructed");
        const auto count = read_at<std::uint32_t>(members[i].data, 0);
        ++i;
        for (std::uint32_t n = 0; n < count; ++n) {
          if (i >= members.size() || sig(i) != "CNTO" || members[i].data.size() != 8) {
            return std::string("existing QUST alias CNTO entries cannot be reconstructed");
          }
          if (read_at<std::int32_t>(members[i].data, 4) < 1) {
            return std::string("existing QUST alias item count must be at least 1");
          }
          if (auto error = typed_link(members[i].data, 0, {}, true, "items")) return error;
          ++i;
          if (i < members.size() && sig(i) == "COED") {
            if (auto error = item_extra(members[i])) return error;
            ++i;
          }
        }
        phase = Phase::spor;
        continue;
      }
      if (name == "CNTO") return std::string("existing QUST alias CNTO is missing COCT");
      if (name == "COED") return std::string("existing QUST alias COED is missing preceding CNTO");
      const auto unique_link = [&](Phase at_most,
                                   Phase next,
                                   std::initializer_list<std::string_view> accepted,
                                   std::string_view slot) -> std::optional<std::string> {
        if (phase > at_most) return out_of_order;
        if (!four_bytes(members[i])) return alias_message(slot, " cannot be reconstructed");
        if (auto error = typed_link(members[i].data, 0, accepted, false, slot)) return error;
        ++i;
        phase = next;
        return std::nullopt;
      };
      std::optional<std::string> error;
      if (name == "SPOR") {
        error = unique_link(Phase::spor, Phase::ocor, {"FLST"}, "spectatorOverridePackageList");
      } else if (name == "OCOR") {
        error = unique_link(Phase::ocor, Phase::gwor, {"FLST"}, "observeDeadBodyOverridePackageList");
      } else if (name == "GWOR") {
        error = unique_link(Phase::gwor, Phase::ecor, {"FLST"}, "guardWarnOverridePackageList");
      } else if (name == "ECOR") {
        error = unique_link(Phase::ecor, Phase::linked, {"FLST"}, "combatOverridePackageList");
      } else if (name == "ALDN") {
        error = unique_link(Phase::display, Phase::forced_voice, {"MESG"}, "displayName");
      } else if (name == "ALFV") {
        error = unique_link(Phase::forced_voice, Phase::death_item, {"VTYP"}, "forcedVoice");
      } else if (name == "ALDI") {
        error = unique_link(Phase::death_item, Phase::spells, {"LVLI"}, "deathItem");
      } else if (name == "VTCK") {
        error = unique_link(Phase::voice_types, Phase::done, {"VTYP", "FLST", "NPC_", "FACT"}, "voiceTypes");
      } else if (name == "ALSP") {
        error = unique_link(Phase::spells, Phase::spells, {"SPEL"}, "spells");
      } else if (name == "ALFC") {
        error = unique_link(Phase::factions, Phase::factions, {"FACT"}, "factions");
      } else if (name == "ALPC") {
        error = unique_link(Phase::packages, Phase::voice_types, {"PACK"}, "packages");
      } else if (name == "ALLA") {
        if (phase > Phase::linked) return out_of_order;
        if (members[i].data.empty() || members[i].data.size() % 8 != 0) {
          return std::string("existing QUST alias linked aliases cannot be reconstructed");
        }
        for (std::size_t offset = 0; offset < members[i].data.size(); offset += 8) {
          if (auto link_error = typed_link(members[i].data, offset, {"KYWD"}, false, "linkedAliases")) {
            return link_error;
          }
        }
        ++i;
        phase = Phase::display;
      } else {
        return "existing QUST alias has unsupported member " + name;
      }
      if (error) return error;
    }
    return std::nullopt;
  }
};

}

std::optional<std::string> quest_alias_extras_unrepresentable(std::span<const Subrecord> members,
                                                              const Plugin& plugin,
                                                              const ConflictGraph& graph) {
  return Checker{members, graph, plugin_form_id_context(plugin)}.run();
}

}

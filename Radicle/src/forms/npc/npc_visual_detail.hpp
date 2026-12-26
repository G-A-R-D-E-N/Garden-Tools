#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/leveled_instance.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/core/hash.hpp"
#include "fo4/binary/checked.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::forms::detail {

constexpr std::size_t k_max_leveled_depth = 8;
constexpr std::size_t k_max_leveled_nodes = 1024;
constexpr std::size_t k_max_leveled_total_nodes = k_max_leveled_nodes * 64;
constexpr std::size_t k_max_leveled_total_entries = 65536;
constexpr std::uint64_t k_salt_chance_none = 0x9E3779B97F4A7C15ull;
constexpr std::uint64_t k_salt_entry = 0xC2B2AE3D27D4EB4Full;
constexpr std::uint64_t k_salt_pick = 0x165667B19E3779F9ull;
constexpr std::uint64_t k_salt_roll = 0xD6E8FEB86659FD93ull;
constexpr std::uint8_t k_leveled_calc_each = 0x02;

inline void add_stub(std::vector<std::string>* stubs, std::string text) {
  if (stubs == nullptr) return;
  if (std::find(stubs->begin(), stubs->end(), text) == stubs->end()) {
    stubs->push_back(std::move(text));
  }
}

inline std::uint64_t fnv_mix(std::uint64_t hash, std::uint64_t value) {
  hash ^= value;
  hash *= k_fnv64_prime;
  return hash;
}

inline std::uint64_t mix64(std::uint64_t value) {
  value ^= value >> 30;
  value *= 0xBF58476D1CE4E5B9ull;
  value ^= value >> 27;
  value *= 0x94D049BB133111EBull;
  return value ^ (value >> 31);
}

inline std::string ascii_lower(std::string text) {
  for (auto& ch : text) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return text;
}

inline std::uint64_t seed_of(std::uint64_t seed, std::string_view text) {
  std::uint64_t hash = seed;
  for (const char ch : text) {
    hash = fnv_mix(hash, static_cast<std::uint8_t>(static_cast<unsigned char>(ch)));
  }
  return hash;
}

inline std::uint64_t seed_of(std::uint64_t seed, const FormKey& key) {
  return fnv_mix(seed_of(seed, ascii_lower(std::string(key.owner().filename()))),
                 key.local().value());
}

inline const env::RecordRef* winner_of(const env::Environment& env, const FormKey& key) {
  const auto* ref = env.winner(key);
  if (ref == nullptr || ref->record->header.flags.is_deleted() || ref->record->undecodable) {
    return nullptr;
  }
  return ref;
}

inline bool is_limit_reason(LeveledPickReason reason) {
  return reason == LeveledPickReason::budget_exceeded || reason == LeveledPickReason::depth_exceeded;
}

struct LeveledInstanceState {
  const LeveledInstanceOptions* options{nullptr};
  LeveledInstanceFilter path;
  std::vector<LeveledInstanceFilter> picked;
  std::string missing_setting;
  bool engine_default_used{false};
};

class LeveledPathScope {
 public:
  explicit LeveledPathScope(LeveledInstanceState* state) : state_(state) {
    if (state_ != nullptr) saved_ = state_->path;
  }
  ~LeveledPathScope() {
    if (state_ != nullptr) state_->path = std::move(saved_);
  }
  LeveledPathScope(const LeveledPathScope&) = delete;
  LeveledPathScope& operator=(const LeveledPathScope&) = delete;

 private:
  LeveledInstanceState* state_;
  LeveledInstanceFilter saved_;
};

struct LeveledTrace {
  std::optional<LeveledPickReason> reason;
  std::size_t deepest{0};
  std::optional<std::uint8_t> top_flags;
  std::vector<std::uint16_t> counts;
  std::optional<std::int32_t> actor_level_difference;
  std::optional<std::int32_t> item_level_difference;
  LeveledInstanceState* instances{nullptr};
};

inline std::uint64_t roll_seed(std::uint64_t seed, std::uint64_t roll) {
  return roll == 0 ? seed : mix64(mix64(seed ^ k_salt_roll) + roll * k_salt_pick);
}

inline int reason_rank(LeveledPickReason reason) {
  if (reason == LeveledPickReason::budget_exceeded) return 3;
  if (is_limit_reason(reason)) return 2;
  return reason == LeveledPickReason::nothing_live ? 0 : 1;
}

inline void note_reason(LeveledTrace* trace, LeveledPickReason reason) {
  if (trace == nullptr) return;
  if (!trace->reason || reason_rank(reason) > reason_rank(*trace->reason)) trace->reason = reason;
}

std::vector<FormKey> pick_leveled_impls(const env::Environment& env,
                                        const FormKey& list_key,
                                        std::uint16_t level,
                                        std::uint64_t seed,
                                        std::size_t depth,
                                        std::vector<std::string>* stubs,
                                        std::size_t& budget,
                                        bool* seed_dependent = nullptr,
                                        LeveledTrace* trace = nullptr,
                                        std::uint8_t forced_flags = 0,
                                        std::uint8_t* own_flags = nullptr);

inline const Subrecord* first_subrecord(const Record& record, Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}

inline std::uint32_t read_u32(const Subrecord& subrecord, std::size_t offset) {
  return fo4::binary::checked::read_u32(subrecord.data, offset);
}

inline std::uint16_t read_u16(const Subrecord& subrecord, std::size_t offset) {
  return fo4::binary::checked::read_u16(subrecord.data, offset);
}

inline std::string zstring(const Subrecord& subrecord) {
  if (subrecord.data.empty()) return {};
  const auto* begin = reinterpret_cast<const char*>(subrecord.data.data());
  std::size_t size = 0;
  while (size < subrecord.data.size() && begin[size] != '\0') ++size;
  return std::string(begin, size);
}

inline std::optional<std::string> model_of(const Record& record, Signature signature) {
  const auto* subrecord = first_subrecord(record, signature);
  if (subrecord == nullptr) return std::nullopt;
  auto path = zstring(*subrecord);
  if (path.empty()) return std::nullopt;
  return path;
}

inline std::optional<FormKey> link_in(const env::Environment& env,
                                      const env::RecordRef& ref,
                                      const Subrecord& subrecord,
                                      std::size_t offset) {
  const auto key = env.resolve_link(ref, RawFormId{read_u32(subrecord, offset)});
  if (key.owner().empty()) return std::nullopt;
  return key;
}

constexpr std::size_t k_fmrs_size = 28;
constexpr std::size_t k_mrsv_size = 20;

float read_f32_at(const Subrecord& subrecord, std::size_t offset);
std::int16_t read_i16_at(const Subrecord& subrecord, std::size_t offset);
std::optional<ColorForm> resolve_color_form_key(const env::Environment& env,
                                                const std::optional<FormKey>& key,
                                                std::vector<std::string>* stubs);
void collect_head_part_recursive(const env::Environment& env,
                                 const FormKey& key,
                                 std::set<FormKey>& seen,
                                 std::set<std::uint32_t>& present_types,
                                 std::vector<HeadPart>& out,
                                 std::vector<std::string>* stubs);
void collect_race_default_head_parts(const env::Environment& env,
                                     const env::RecordRef& race,
                                     bool female,
                                     std::set<FormKey>& seen,
                                     std::set<std::uint32_t>& present_types,
                                     std::vector<HeadPart>& out,
                                     std::vector<std::string>* stubs);
RaceFaceGen decode_race_facegen_record(const env::Environment& env, const env::RecordRef& race, bool female);

std::uint16_t enter_leveled_list(LeveledInstanceState& state,
                                 const env::Environment& environment,
                                 const env::RecordRef& list_ref,
                                 const LeveledList& list,
                                 std::uint64_t base,
                                 std::uint16_t level,
                                 bool use_all,
                                 std::vector<std::string>* stubs);

LeveledCountedPick pick_leveled_counted_traced(const env::Environment& env,
                                               const FormKey& list,
                                               std::uint16_t level,
                                               std::uint64_t seed,
                                               std::uint32_t count,
                                               std::vector<std::string>* stubs,
                                               std::uint8_t flags_override,
                                               LeveledTrace& trace);

}

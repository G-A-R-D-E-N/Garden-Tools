#include "fo4/environment/load_order_health.hpp"

#include "fo4/plugin/maintenance.hpp"

#include <nlohmann/json.hpp>

#include <memory>
#include <vector>

namespace fo4::env {
namespace {

using nlohmann::json;

constexpr const char* k_read_only_note =
    "read-only: official master, Creation Club or game Data plugin (never written)";

const char* verdict_name(EslVerdict verdict) {
  switch (verdict) {
    case EslVerdict::already_light: return "already_light";
    case EslVerdict::eligible: return "eligible";
    case EslVerdict::needs_compaction: return "needs_compaction";
    case EslVerdict::cannot: return "cannot";
  }
  return "cannot";
}

const char* kind_name(const PluginHealth& health) {
  if (health.light) return "ESL";
  return health.master ? "ESM" : "ESP";
}

}  // namespace

std::string load_order_health_json(const Environment& env, std::span<const bool> writable) {
  const auto count = env.plugins().size();
  if (!writable.empty() && writable.size() != count) throw EnvironmentError("writable needs one flag per plugin");
  std::vector<const Plugin*> order;
  order.reserve(count);
  auto mask = std::make_unique<bool[]>(count);
  for (std::size_t index = 0; index < count; ++index) {
    order.push_back(&env.plugin(index));
    mask[index] = writable.empty() || writable[index];
  }
  const auto health = scan_load_order_health(order, std::span<const bool>(mask.get(), count));

  json rows = json::array();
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
    const bool can_write = mask[index];
    if (can_write) {
      if (item.light) ++light; else ++full;
      switch (item.esl) {
        case EslVerdict::already_light: break;
        case EslVerdict::eligible: ++eligible; break;
        case EslVerdict::needs_compaction: ++compaction; break;
        case EslVerdict::cannot: ++cannot; break;
      }
    }
    json row{
        {"Name", std::string(env.plugins()[index].key.filename())},
        {"LoadOrder", index},
        {"Kind", kind_name(item)},
        {"Light", item.light},
        {"Writable", can_write},
        {"WriteNote", can_write ? "" : k_read_only_note},
        {"EslVerdict", verdict_name(item.esl)},
        {"EslReason", item.esl_reason},
        {"NativeRecords", item.eligibility.native_records},
        {"OutOfRange", item.eligibility.out_of_range},
        {"Capacity", item.eligibility.capacity},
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
  return json{{"Plugins", std::move(rows)},
              {"Totals",
               {{"Plugins", count},
                {"AlreadyLight", light},
                {"Full", full},
                {"Eligible", eligible},
                {"NeedsCompaction", compaction},
                {"Cannot", cannot},
                {"Itm", itm},
                {"Udr", udr},
                {"DeletedNavmeshes", navmeshes}}}}
      .dump(-1, ' ', false, json::error_handler_t::replace);
}

}  // namespace fo4::env

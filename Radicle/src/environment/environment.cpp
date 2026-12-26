#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/plugin/exterior_cell.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/localization/strings.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <exception>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::env {
namespace {

using io::utf8;

bool ascii(std::string_view value) noexcept {
  return std::all_of(value.begin(), value.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x80; });
}

bool stored_text_equals(std::string_view a, std::string_view b) {
  if (ascii(a) && ascii(b)) return text::equals_folded(a, b);
  return text::equals_folded(text::windows1252_to_utf8(a), text::windows1252_to_utf8(b));
}

std::optional<std::string_view> editor_id_view(const Record& record) {
  const auto* edid = find_subrecord(record, sig_edid);
  return edid == nullptr ? std::nullopt : zstring_view(*edid);
}

PluginKind kind_of(const Plugin& plugin) noexcept {
  return classify_plugin_kind(plugin.header.tes4_flags, plugin.key);
}

}

RecordName decode_record_name(const Plugin& owner, const Record& record) noexcept {
  const Subrecord* full = nullptr;
  bool in_template = false;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_obte) in_template = true;
    if (sub.signature == sig_stop) in_template = false;
    if (!in_template && sub.signature == sig_full) {
      full = &sub;
      break;
    }
  }
  if (full == nullptr) return {};
  if (owner.header.tes4_flags.is_localized()) {
    if (full->data.size() != 4) return {NameKind::malformed, {}, 0};
    std::uint32_t id = 0;
    std::memcpy(&id, full->data.data(), 4);
    return {NameKind::string_id, {}, id};
  }
  const auto text = zstring_view(*full);
  if (!text) return {NameKind::malformed, {}, 0};
  return {NameKind::inline_text, *text, 0};
}

RecordName decode_record_short_name(const Plugin& owner, const Record& record) noexcept {
  const auto* shrt = find_subrecord(record, Signature::from_string("SHRT"));
  if (shrt == nullptr) return {};
  if (owner.header.tes4_flags.is_localized()) {
    if (shrt->data.size() != 4) return {NameKind::malformed, {}, 0};
    std::uint32_t id = 0;
    std::memcpy(&id, shrt->data.data(), 4);
    return {NameKind::string_id, {}, id};
  }
  const auto text = zstring_view(*shrt);
  if (!text) return {NameKind::malformed, {}, 0};
  return {NameKind::inline_text, *text, 0};
}

std::optional<ObjectBounds> decode_object_bounds(const Record& record) noexcept {
  const auto* obnd = find_subrecord(record, sig_obnd);
  if (obnd == nullptr || obnd->data.size() != 12) return std::nullopt;
  std::array<std::int16_t, 6> values{};
  std::memcpy(values.data(), obnd->data.data(), 12);
  ObjectBounds bounds;
  bounds.min = {values[0], values[1], values[2]};
  bounds.max = {values[3], values[4], values[5]};
  return bounds;
}

Environment Environment::load(std::span<const std::filesystem::path> ordered_paths) {
  return load(ordered_paths, {});
}

Environment Environment::load(std::span<const std::filesystem::path> ordered_paths,
                              const std::function<bool()>& cancelled) {
  const auto check_cancelled = [&] {
    if (cancelled && cancelled()) throw EnvironmentCancelled();
  };
  std::vector<Plugin> plugins;
  plugins.reserve(ordered_paths.size());
  for (const auto& path : ordered_paths) {
    check_cancelled();
    try {
      plugins.push_back(read_plugin_file(path));
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& error) {
      throw EnvironmentError("failed to load " + utf8(path) + ": " + error.what());
    }
  }
  check_cancelled();
  return from_plugins(std::move(plugins));
}

Environment Environment::from_plugins(std::vector<Plugin> ordered_plugins) {
  Environment env;
  env.loaded_ = std::move(ordered_plugins);
  std::set<PluginKey> seen;
  for (const auto& plugin : env.loaded_) {
    if (plugin.key.empty() || !seen.insert(plugin.key).second) {
      throw EnvironmentError("duplicate or unnamed plugin in load order: " + utf8(plugin.path));
    }
  }

  std::vector<MasterDescriptor> known;
  known.reserve(env.loaded_.size());
  for (const auto& plugin : env.loaded_) known.push_back({plugin.key, kind_of(plugin)});
  for (auto& plugin : env.loaded_) apply_master_kinds(plugin, known);

  env.view_.reserve(env.loaded_.size());
  for (const auto& plugin : env.loaded_) env.view_.push_back(&plugin);
  env.index_plugins();
  return env;
}

Environment Environment::borrow(std::span<const Plugin* const> ordered) {
  Environment env;
  env.view_.reserve(ordered.size());
  std::set<PluginKey> seen;
  for (const auto* plugin : ordered) {
    if (plugin == nullptr) throw EnvironmentError("null plugin in borrowed load order");
    if (plugin->key.empty() || !seen.insert(plugin->key).second) {
      throw EnvironmentError("duplicate or unnamed plugin in load order: " + utf8(plugin->path));
    }
    env.view_.push_back(plugin);
  }
  env.index_plugins();
  return env;
}

void Environment::index_plugins() {
  plugins_.reserve(view_.size());
  plugin_records_.resize(view_.size());
  plugin_signature_records_.resize(view_.size());
  std::set<PluginKey> earlier;
  for (std::size_t index = 0; index < view_.size(); ++index) {
    const auto& plugin = *view_[index];
    PluginInfo info;
    info.key = plugin.key;
    info.path = plugin.path;
    info.kind = kind_of(plugin);
    info.master_flag = is_master_plugin(plugin.header.tes4_flags, plugin.key);
    info.localized = plugin.header.tes4_flags.is_localized();
    for (const auto& master : plugin.header.masters) {
      info.masters.push_back(master.key);
      if (!earlier.contains(master.key)) info.unresolved_masters.push_back(master.key);
    }
    plugins_.push_back(std::move(info));
    earlier.insert(plugin.key);

    contexts_.push_back(plugin_form_id_context(plugin));
    owners_.insert(plugin.key);
    for (const auto& master : plugin.header.masters) owners_.insert(master.key);
    for (const auto& group : plugin.groups) {
      index_group(index, group, RecordRef::k_no_container, RecordRef::k_no_container, RecordRef::k_no_container);
    }
  }

  world_members_.resize(containers_.size());
  cell_members_.resize(containers_.size());
  std::vector<std::unordered_map<FormKey, const RecordRef*>> members_by_plugin(view_.size());
  for (const auto& [key, versions] : versions_) {
    for (const auto& ref : versions) {
      if (ref.cell != RecordRef::k_no_container || ref.world != RecordRef::k_no_container) {
        members_by_plugin[ref.plugin].emplace(key, &ref);
      }
    }
  }
  for (std::size_t index = 0; index < view_.size(); ++index) {
    for (const auto& key : plugin_records_[index]) {
      const auto found = members_by_plugin[index].find(key);
      if (found == members_by_plugin[index].end()) continue;
      const auto* ref = found->second;
      if (ref->cell != RecordRef::k_no_container) {
        cell_members_[ref->cell].push_back(ref);
      } else if (ref->world != RecordRef::k_no_container) {
        world_members_[ref->world].push_back(ref);
      }
    }
  }
}

std::uint32_t Environment::intern_container(std::size_t plugin, const GroupHeader& header) {
  FormKey key;
  try {
    key = resolve_plugin_form_id(RawFormId{header.label_as_u32()}, contexts_[plugin]);
  } catch (const std::exception& error) {
    throw EnvironmentError("unresolvable group label in " + utf8(view_[plugin]->path) + ": " + error.what());
  }
  if (key.owner().empty()) {
    throw EnvironmentError("null group label in " + utf8(view_[plugin]->path));
  }
  const auto [it, inserted] =
      container_index_.try_emplace(key, static_cast<std::uint32_t>(containers_.size()));
  if (inserted) containers_.push_back(key);
  return it->second;
}

std::uint32_t Environment::try_intern_container(std::size_t plugin, const GroupHeader& header) {
  FormKey key;
  try {
    key = resolve_plugin_form_id(RawFormId{header.label_as_u32()}, contexts_[plugin]);
  } catch (const FormIdError&) {
    return RecordRef::k_no_container;
  }
  if (key.owner().empty()) return RecordRef::k_no_container;
  const auto [it, inserted] =
      container_index_.try_emplace(key, static_cast<std::uint32_t>(containers_.size()));
  if (inserted) containers_.push_back(key);
  return it->second;
}

void Environment::index_group(std::size_t plugin,
                              const Group& group,
                              std::uint32_t world,
                              std::uint32_t cell,
                              std::uint32_t topic) {
  const auto type = static_cast<GroupType>(group.header.group_type);
  if (type == GroupType::world_children) world = intern_container(plugin, group.header);
  if (type == GroupType::cell_children) cell = intern_container(plugin, group.header);
  if (type == GroupType::topic_children) topic = try_intern_container(plugin, group.header);
  for (const auto& child : group.children) {
    if (const auto* nested = std::get_if<Group>(&child)) {
      index_group(plugin, *nested, world, cell, topic);
      continue;
    }
    const auto& record = std::get<Record>(child);
    if (record.form_key.owner().empty()) {
      if (record.header.form_id.is_null()) continue;
      throw EnvironmentError(std::format("record {:08X} in {} uses master index {} past its {}-entry master table",
                                         record.header.form_id.value(), utf8(view_[plugin]->path),
                                         record.header.form_id.index_byte(), contexts_[plugin].masters.size()));
    }
    auto& versions = versions_[record.form_key];
    if (!versions.empty() && versions.back().plugin == plugin) {
      const auto old_sig = versions.back().record->header.signature.packed();
      const auto new_sig = record.header.signature.packed();
      if (old_sig != new_sig) {
        auto& old_bucket = plugin_signature_records_[plugin][old_sig];
        for (auto it = old_bucket.rbegin(); it != old_bucket.rend(); ++it) {
          if (plugin_records_[plugin][*it] == record.form_key) {
            const auto rec_index = *it;
            old_bucket.erase(std::next(it).base());
            plugin_signature_records_[plugin][new_sig].push_back(rec_index);
            break;
          }
        }
      }
      versions.back() = {plugin, &record, type, world, cell, topic};
      continue;
    }
    versions.push_back({plugin, &record, type, world, cell, topic});
    plugin_signature_records_[plugin][record.header.signature.packed()].push_back(
        static_cast<std::uint32_t>(plugin_records_[plugin].size()));
    plugin_records_[plugin].push_back(record.form_key);
  }
}

std::optional<std::size_t> Environment::find_plugin(std::string_view filename) const {
  for (std::size_t index = 0; index < plugins_.size(); ++index) {
    if (text::equals_folded(plugins_[index].key.filename(), filename)) return index;
  }
  return std::nullopt;
}

std::span<const RecordRef> Environment::versions(const FormKey& key) const noexcept {
  const auto it = versions_.find(key);
  if (it == versions_.end()) return {};
  return it->second;
}

const RecordRef* Environment::winner(const FormKey& key) const noexcept {
  const auto found = versions(key);
  if (found.empty()) return nullptr;
  for (auto it = found.rbegin(); it + 1 != found.rend(); ++it) {
    if (!is_partial_form(*it->record)) return &*it;
  }
  return &found.front();
}

const RecordRef* Environment::find_by_editor_id(std::string_view editor_id,
                                                std::optional<Signature> signature) const {
  if (editor_id.find_first_not_of(" \t\r\n\v\f") == std::string_view::npos) return nullptr;
  for (std::size_t index = view_.size(); index-- > 0;) {
    for (const auto& key : plugin_records_[index]) {
      for (const auto& ref : versions(key)) {
        if (ref.plugin != index) continue;
        if (signature && ref.record->header.signature != *signature) continue;
        const auto edid = editor_id_view(*ref.record);
        if (edid && stored_text_equals(*edid, editor_id)) return &ref;
      }
    }
  }
  return nullptr;
}

std::vector<const RecordRef*> Environment::winners_of(Signature signature) const {
  std::vector<const RecordRef*> result;
  for (std::size_t index = view_.size(); index-- > 0;) {
    const auto& bySignature = plugin_signature_records_[index];
    const auto found = bySignature.find(signature.packed());
    if (found == bySignature.end()) continue;
    for (const auto position : found->second) {
      const auto* win = winner(plugin_records_[index][position]);
      if (win == nullptr || win->plugin != index) continue;
      if (win->record->header.signature == signature) result.push_back(win);
    }
  }
  return result;
}

std::vector<const RecordRef*> Environment::plugin_records(std::size_t plugin) const {
  std::vector<const RecordRef*> result;
  if (plugin >= plugin_records_.size()) return result;
  result.reserve(plugin_records_[plugin].size());
  for (const auto& key : plugin_records_[plugin]) {
    for (const auto& version : versions(key)) {
      if (version.plugin == plugin) {
        result.push_back(&version);
        break;
      }
    }
  }
  return result;
}

FormKey Environment::resolve_link(const RecordRef& ref, RawFormId raw) const {
  return resolve_plugin_link(raw, contexts_.at(ref.plugin));
}

const PluginKey* Environment::stable_owner(const FormKey& key) const noexcept {
  const auto it = owners_.find(key.owner());
  return it == owners_.end() ? nullptr : &*it;
}

std::optional<FormKey> Environment::world_of(const RecordRef& ref) const {
  if (ref.world == RecordRef::k_no_container) return std::nullopt;
  return containers_.at(ref.world);
}

std::optional<FormKey> Environment::cell_of(const RecordRef& ref) const {
  if (ref.cell == RecordRef::k_no_container) return std::nullopt;
  return containers_.at(ref.cell);
}

std::optional<FormKey> Environment::topic_of(const RecordRef& ref) const {
  if (ref.topic == RecordRef::k_no_container) return std::nullopt;
  return containers_.at(ref.topic);
}

const std::vector<const RecordRef*>* Environment::members(
    const std::vector<std::vector<const RecordRef*>>& table, const FormKey& key) const {
  const auto it = container_index_.find(key);
  return it == container_index_.end() ? nullptr : &table[it->second];
}

const RecordRef* Environment::worldspace_top_cell(const FormKey& world) const {
  const auto* list = members(world_members_, world);
  if (list == nullptr) return nullptr;
  for (auto it = list->rbegin(); it != list->rend(); ++it) {
    const auto* ref = *it;
    if (ref->group == GroupType::world_children && ref->record->header.signature == sig_cell) {
      return ref;
    }
  }
  return nullptr;
}

std::vector<const RecordRef*> Environment::worldspace_cells(const FormKey& world) const {
  std::vector<const RecordRef*> result;
  const auto* list = members(world_members_, world);
  if (list == nullptr) return result;
  std::set<FormKey> seen;
  for (auto it = list->rbegin(); it != list->rend(); ++it) {
    const auto* ref = *it;
    if (ref->group != GroupType::exterior_cell_subblock ||
        ref->record->header.signature != sig_cell) {
      continue;
    }
    if (seen.insert(ref->record->form_key).second) result.push_back(ref);
  }

  std::reverse(result.begin(), result.end());
  return result;
}

std::vector<const RecordRef*> Environment::interior_cells() const {
  std::vector<const RecordRef*> result;
  for (const auto* ref : winners_of(sig_cell)) {
    if (ref->group == GroupType::interior_cell_subblock) result.push_back(ref);
  }
  return result;
}

std::vector<CellChild> Environment::cell_children(const FormKey& cell) const {
  std::vector<CellChild> result;
  const auto* list = members(cell_members_, cell);
  if (list == nullptr) return result;
  std::vector<CellChild> merged;
  std::vector<bool> removed;
  std::unordered_map<FormKey, std::size_t> slots;
  for (const auto* ref : *list) {
    const bool persistent = ref->group == GroupType::cell_persistent_children;
    if (!persistent && ref->group != GroupType::cell_temporary_children) continue;
    const auto [slot, inserted] = slots.try_emplace(ref->record->form_key, merged.size());
    if (inserted) {
      merged.push_back({ref, persistent});
      removed.push_back(false);
    } else {
      merged[slot->second] = {ref, persistent};
    }
    removed[slot->second] = ref->record->header.flags.is_deleted();
  }
  for (std::size_t i = 0; i < merged.size(); ++i) {
    if (removed[i] || versions_.at(merged[i].ref->record->form_key).back().cell != merged[i].ref->cell) continue;
    result.push_back(merged[i]);
  }
  return result;
}

const RecordRef* Environment::cell_landscape(const FormKey& cell) const {
  const auto* list = members(cell_members_, cell);
  if (list == nullptr) return nullptr;
  for (auto it = list->rbegin(); it != list->rend(); ++it) {
    if ((*it)->record->header.signature == sig_land) return *it;
  }
  return nullptr;
}

RecordMetadata Environment::metadata(const RecordRef& ref) const {
  const auto& record = *ref.record;
  const auto& owner = plugin(ref.plugin);
  RecordMetadata meta;
  meta.form_key = record.form_key;
  meta.signature = record.header.signature;
  meta.plugin = ref.plugin;
  meta.flags = record.header.flags;
  meta.deleted = record.header.flags.is_deleted();
  meta.editor_id = editor_id_view(record);
  meta.name = decode_record_name(owner, record);
  meta.model = primary_model_path(ref);
  meta.bounds = decode_object_bounds(record);
  return meta;
}

}

namespace fo4::env {
namespace {

std::optional<FormKey> resolve_record_id(const Environment& env,
                                         std::string_view id,
                                         Signature signature) {
  if (id.empty()) return std::nullopt;
  if (id.find(':') == std::string_view::npos) {
    const auto* ref = env.find_by_editor_id(id, signature);
    if (ref == nullptr) return std::nullopt;
    return ref->record->form_key;
  }
  try {
    const auto key = FormKey::parse(id);
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record->header.signature != signature) return std::nullopt;
    return winner->record->form_key;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

}

std::optional<FormKey> resolve_cell_id(const Environment& env, std::string_view id) {
  return resolve_record_id(env, id, sig_cell);
}

std::optional<FormKey> resolve_worldspace_id(const Environment& env, std::string_view id) {
  return resolve_record_id(env, id, sig_wrld);
}

std::vector<FormKey> find_cells_at_grid(const Environment& env,
                                        const FormKey& world,
                                        std::int32_t x,
                                        std::int32_t y) {
  std::vector<FormKey> keys;
  if (!exterior_cell_lookup::exterior_cell_coordinate_valid(x) ||
      !exterior_cell_lookup::exterior_cell_coordinate_valid(y)) {
    return keys;
  }
  std::vector<FormKey> seen;
  std::vector<const RecordRef*> here;
  for (std::size_t index = env.plugins().size(); index-- > 0;) {
    const auto* cell = exterior_cell_lookup::find_exterior_cell(env.plugin(index), world, x, y);
    if (cell == nullptr || std::find(seen.begin(), seen.end(), cell->form_key) != seen.end()) continue;
    seen.push_back(cell->form_key);
    const auto* winner = env.winner(cell->form_key);
    if (winner == nullptr || winner->record->header.flags.is_deleted()) continue;
    const auto data = decode_cell(env, *winner);
    if (data.grid && data.grid->x == x && data.grid->y == y && data.worldspace == world) {
      here.push_back(winner);
    }
  }
  std::stable_sort(here.begin(), here.end(),
                   [](const RecordRef* a, const RecordRef* b) { return a->plugin > b->plugin; });
  for (const auto* winner : here) keys.push_back(winner->record->form_key);
  return keys;
}

std::optional<FormKey> find_cell_at_grid(const Environment& env,
                                         const FormKey& world,
                                         std::int32_t x,
                                         std::int32_t y) {
  const auto keys = find_cells_at_grid(env, world, x, y);
  if (keys.empty()) return std::nullopt;
  return keys.front();
}

std::optional<CellSummary> describe_cell(const Environment& env, const FormKey& cell) {
  const auto* ref = env.winner(cell);
  if (ref == nullptr || ref->record->header.signature != sig_cell) return std::nullopt;
  const auto meta = env.metadata(*ref);
  const auto data = decode_cell(env, *ref);

  CellSummary summary;
  summary.key = ref->record->form_key;
  summary.editor_id = std::string{meta.editor_id.value_or(std::string_view{})};
  summary.name = meta.name;
  summary.interior = data.flags.has_value() && (*data.flags & 0x1u) != 0;
  summary.grid = data.grid;
  summary.worldspace = data.worldspace;
  summary.winning_plugin = ref->plugin;
  summary.localized = env.plugins()[ref->plugin].localized;
  return summary;
}

}

namespace fo4::env {
namespace {

constexpr auto k_xprm = Signature::from_string("XPRM");
constexpr auto k_xlyr = Signature::from_string("XLYR");
constexpr auto k_xbsd = Signature::from_string("XBSD");
constexpr auto k_xplk = Signature::from_string("XPLK");

using fo4::binary::raw::read_f32;
using fo4::binary::raw::read_u32;

struct BaseTypeName {
  Signature signature;
  std::string_view name;
};

constexpr std::array<BaseTypeName, 10> k_base_type_names{{
    {Signature::from_string("STAT"), "Static"},
    {Signature::from_string("SCOL"), "StaticCollection"},
    {Signature::from_string("ACTI"), "Activator"},
    {Signature::from_string("CONT"), "Container"},
    {Signature::from_string("FURN"), "Furniture"},
    {Signature::from_string("LIGH"), "Light"},
    {Signature::from_string("NPC_"), "Npc"},
    {Signature::from_string("DOOR"), "Door"},
    {Signature::from_string("MSTT"), "MovableStatic"},
    {Signature::from_string("TXST"), "TextureSet"},
}};

std::string_view record_type_of(PlacedReferenceKind kind) {
  if (kind == PlacedReferenceKind::object) return "PlacedObject";
  if (kind == PlacedReferenceKind::npc) return "PlacedNpc";
  return "PlacedTrap";
}

bool is_editor_marker_mesh(std::string model_path) {
  static const std::regex marker{R"((^|/)[a-z_]*marker[a-z0-9_]*\.nif$)"};
  std::ranges::replace(model_path, '\\', '/');
  std::ranges::transform(model_path, model_path.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return model_path.starts_with("markers/") || std::regex_search(model_path, marker);
}

std::optional<Primitive> primitive_of(const RecordRef& ref) {
  if (ref.record == nullptr) return std::nullopt;
  const auto* xprm = find_subrecord(*ref.record, k_xprm);
  if (xprm == nullptr || xprm->data.size() != 32) return std::nullopt;
  const auto& data = xprm->data;
  Primitive primitive;
  primitive.bounds = {read_f32(data, 0), read_f32(data, 4), read_f32(data, 8)};
  primitive.color = {read_f32(data, 12), read_f32(data, 16), read_f32(data, 20), read_f32(data, 24)};
  std::memcpy(&primitive.type, data.data() + 28, sizeof(primitive.type));
  return primitive;
}

std::optional<Spline> spline_of(const RecordRef& ref) {
  if (ref.record == nullptr) return std::nullopt;
  const auto* xbsd = find_subrecord(*ref.record, k_xbsd);
  if (xbsd == nullptr || xbsd->data.size() < 20) return std::nullopt;
  const auto& data = xbsd->data;
  Spline spline;
  spline.slack = read_f32(data, 0);
  spline.thickness = read_f32(data, 4);
  spline.half_extents = {read_f32(data, 8), read_f32(data, 12), read_f32(data, 16)};
  const auto flag = spline_flag_offset(ref.record->header.form_version);
  if (data.size() > flag) spline.wind_detached_end = data[flag] != std::byte{0};
  return spline;
}

std::vector<FormKey> spline_connections_of(const Environment& env, const RecordRef& ref) {
  std::vector<FormKey> out;
  if (ref.record == nullptr) return out;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != k_xplk || sub.data.size() < 4) continue;
    const RawFormId raw{read_u32(sub.data, 0)};
    if (raw.value() == 0) continue;
    out.push_back(env.resolve_link(ref, raw));
  }
  return out;
}

std::optional<FormKey> layer_of(const Environment& env, const RecordRef& ref) {
  if (ref.record == nullptr) return std::nullopt;
  const auto* xlyr = find_subrecord(*ref.record, k_xlyr);
  if (xlyr == nullptr || xlyr->data.size() != 4) return std::nullopt;
  const RawFormId raw{read_u32(xlyr->data, 0)};
  if (raw.value() == 0) return std::nullopt;
  return env.resolve_link(ref, raw);
}

std::optional<DecalInfo> texture_set_decal(const Record& record) {
  const auto* diffuse_subrecord = find_subrecord(record, sig_tx00);
  if (diffuse_subrecord == nullptr) return std::nullopt;
  const auto diffuse = zstring_view(*diffuse_subrecord);
  if (!diffuse || diffuse->empty()) return std::nullopt;

  DecalInfo decal;
  decal.diffuse = std::string{*diffuse};
  if (const auto bounds = decode_object_bounds(record)) {
    const float width =
        std::fabs(static_cast<float>(bounds->max[0]) - static_cast<float>(bounds->min[0]));
    const float height =
        std::fabs(static_cast<float>(bounds->max[1]) - static_cast<float>(bounds->min[1]));
    if (width > 0.01f && height > 0.01f) {
      decal.width = width;
      decal.height = height;
      return decal;
    }
  }
  const auto* dodt = find_subrecord(record, sig_dodt);
  if (dodt != nullptr && dodt->data.size() >= 12) {
    decal.width = read_f32(dodt->data, 0);
    decal.height = read_f32(dodt->data, 8);
  }
  return decal;
}

std::vector<ScolPart> scol_parts_of(const Environment& env, const RecordRef& ref) {
  std::vector<ScolPart> parts;
  for (auto& part : placed_decode::decode_static_collection_parts(env.plugin(ref.plugin), *ref.record)) {
    const auto* static_ref = env.winner(part.static_record);
    if (static_ref == nullptr || part.placements.empty()) continue;
    const auto model = primary_model_path(*static_ref);
    if (!model || model->empty()) continue;
    parts.push_back(ScolPart{std::string{*model}, std::move(part.placements)});
  }
  return parts;
}

}

std::string base_type_name(Signature signature) {
  for (const auto& entry : k_base_type_names) {
    if (entry.signature == signature) return std::string{entry.name};
  }
  return signature.to_string();
}

std::optional<BaseObjectInfo> describe_base_object(const Environment& env, const FormKey& key) {
  const auto* ref = env.winner(key);
  if (ref == nullptr) return std::nullopt;
  const auto& record = *ref->record;
  const auto meta = env.metadata(*ref);

  BaseObjectInfo info;
  info.key = record.form_key;
  info.signature = record.header.signature;
  info.editor_id = std::string{meta.editor_id.value_or(std::string_view{})};
  info.type_name = base_type_name(info.signature);
  if (const auto model = primary_model_path(*ref)) info.model_path = std::string{*model};
  info.editor_marker = !info.model_path.empty() && is_editor_marker_mesh(info.model_path);
  if (info.signature == sig_txst) info.decal = texture_set_decal(record);
  if (info.signature == sig_scol) info.scol_parts = scol_parts_of(env, *ref);
  return info;
}

CellReferences list_cell_references(const Environment& env, const FormKey& cell) {
  auto summary = describe_cell(env, cell);
  if (!summary) throw CellViewError("unknown cell " + cell.to_string());

  CellReferences result;
  std::map<FormKey, std::optional<BaseObjectInfo>> bases;
  for (const auto& child : env.cell_children(summary->key)) {
    const auto& ref = *child.ref;
    const auto placed =
        placed_decode::decode_placed_reference(env.plugin(ref.plugin), *ref.record, child.persistent);
    if (!placed) continue;

    CellReferenceListing listing;
    listing.key = ref.record->form_key;
    listing.kind = placed->kind;
    listing.record_type = std::string{record_type_of(placed->kind)};
    listing.editor_id = placed->editor_id;
    listing.base = placed->base;
    if (placed->base) {
      auto cached = bases.find(*placed->base);
      if (cached == bases.end()) {
        cached = bases.emplace(*placed->base, describe_base_object(env, *placed->base)).first;
      }
      listing.base_info = cached->second;
    }
    listing.transform = placed->transform;
    listing.scale = placed->scale;
    listing.persistent = placed->persistent;
    listing.initially_disabled = ref.record->header.flags.test(RecordFlags::initially_disabled);
    listing.primitive = primitive_of(ref);
    listing.spline = spline_of(ref);
    listing.spline_connections = spline_connections_of(env, ref);
    listing.layer = layer_of(env, ref);
    listing.winning_plugin = ref.plugin;
    if (listing.base_info && !listing.base_info->model_path.empty()) ++result.with_model_count;
    result.references.push_back(std::move(listing));
  }
  std::sort(result.references.begin(), result.references.end(),
            [](const CellReferenceListing& a, const CellReferenceListing& b) {
              return a.key < b.key;
            });
  result.cell = std::move(*summary);
  return result;
}

}

namespace fo4::env {
namespace {

using io::utf8;

localization::StringTableKind table_kind(StringSource source) noexcept {
  switch (source) {
    case StringSource::dl:
      return localization::StringTableKind::dlstrings;
    case StringSource::il:
      return localization::StringTableKind::ilstrings;
    case StringSource::normal:
      break;
  }
  return localization::StringTableKind::strings;
}

void validate_language(std::string_view language) {
  const bool valid = !language.empty() && std::all_of(language.begin(), language.end(), [](unsigned char c) {
    return std::isalnum(c) != 0;
  });
  if (!valid) throw EnvironmentError("string table language must be a non-empty alphanumeric token");
}

using FileIndex = std::unordered_map<std::string, std::vector<std::filesystem::path>>;

FileIndex list_directory(const std::filesystem::path& dir) {
  FileIndex files;
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) {
    if (ec && ec != std::errc::no_such_file_or_directory)
      throw EnvironmentError("could not inspect strings directory: " + utf8(dir));
    std::error_code exists_ec;
    if (std::filesystem::exists(dir, exists_ec) && !exists_ec)
      throw EnvironmentError("strings path is not a directory: " + utf8(dir));
    return files;
  }
  std::filesystem::directory_iterator it(dir, ec);
  if (ec) throw EnvironmentError("could not list strings directory: " + utf8(dir));
  for (const auto& entry : it) {
    if (!entry.is_regular_file(ec)) continue;
    files[text::fold(utf8(entry.path().filename()))].push_back(entry.path());
  }
  return files;
}

std::string plugin_stem(std::string_view filename) {
  const auto dot = filename.rfind('.');
  return std::string(dot == std::string_view::npos ? filename : filename.substr(0, dot));
}

std::vector<PluginStringTableSnapshot> resolve_plugin_tables(const std::vector<FileIndex>& dirs,
                                                     const Plugin& plugin,
                                                     std::string_view language,
                                                     const archive::AssetResolver* archives,
                                                     bool resolver_loose) {
  std::vector<PluginStringTableSnapshot> tables;
  if (!plugin.header.tes4_flags.is_localized()) return tables;
  const auto prefix = plugin_stem(plugin.key.filename()) + "_" + std::string(language) + ".";
  for (const auto source : {StringSource::normal, StringSource::dl, StringSource::il}) {
    const auto name = prefix + std::string(string_source_extension(source));
    PluginStringTable found{source, {}, {}, {}};
    std::vector<std::byte> bytes;
    bool loose = false;
    for (const auto& files : dirs) {
      const auto it = files.find(text::fold(name));
      if (it == files.end()) continue;
      if (it->second.size() > 1) {
        throw EnvironmentError("string table name matches several files differing only by case: " +
                               utf8(it->second.front()));
      }
      found.path = it->second.front();
      loose = true;
      break;
    }
    if (!loose && resolver_loose && archives != nullptr) {
      if (auto path = archives->locate_loose("strings/" + name)) {
        found.path = std::move(*path);
        loose = true;
      }
    }
    if (!loose) {
      if (archives == nullptr) continue;
      const auto location = archives->locate_in_archives("strings/" + name);
      if (!location) continue;
      const auto& reader = archives->archives()[location->archive];
      auto entry_path = reader.entries()[location->entry].path;
      std::replace(entry_path.begin(), entry_path.end(), '\\', '/');
      found.path = reader.path() / entry_path;
      found.archive = utf8(reader.path().filename());
      bytes = archives->read(*location);
    }
    try {
      if (loose) {
        std::ifstream stream(found.path, std::ios::binary | std::ios::ate);
        if (!stream) throw localization::StringTableError("could not open localized string file");
        const auto end = static_cast<std::streamoff>(stream.tellg());
        if (end < 0 || static_cast<std::uintmax_t>(end) > static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
            static_cast<std::uintmax_t>(end) > static_cast<std::uintmax_t>(std::numeric_limits<std::streamsize>::max())) {
          throw localization::StringTableError("localized string file has invalid size");
        }
        bytes.resize(static_cast<std::size_t>(end));
        stream.seekg(0);
        if (!bytes.empty() && !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
          throw localization::StringTableError("could not read localized string file");
        }
      }
      found.table = localization::read_string_table(bytes, table_kind(source));
    } catch (const localization::StringTableError& error) {
      throw EnvironmentError("malformed string table " + utf8(found.path) + ": " + error.what());
    }
    tables.push_back({std::move(found), std::move(bytes)});
  }
  return tables;
}

}

std::vector<PluginStringTable> load_plugin_string_tables(std::span<const std::filesystem::path> strings_dirs,
                                                         const Plugin& plugin,
                                                         std::string_view language,
                                                         const archive::AssetResolver* archives) {
  auto snapshots = load_plugin_string_table_snapshots(strings_dirs, plugin, language, archives);
  std::vector<PluginStringTable> tables;
  tables.reserve(snapshots.size());
  for (auto& snapshot : snapshots) tables.push_back(std::move(snapshot.resolved));
  return tables;
}

std::vector<PluginStringTableSnapshot> load_plugin_string_table_snapshots(
    std::span<const std::filesystem::path> strings_dirs, const Plugin& plugin,
    std::string_view language, const archive::AssetResolver* archives) {
  validate_language(language);
  std::vector<FileIndex> dirs;
  dirs.reserve(strings_dirs.size());
  for (const auto& dir : strings_dirs) dirs.push_back(list_directory(dir));
  return resolve_plugin_tables(dirs, plugin, language, archives, false);
}

StringSource string_source(Signature record, Signature subrecord) noexcept {
  if (record != sig("LSCR") && subrecord == sig("DESC")) return StringSource::dl;
  if ((record == sig("QUST") || record == sig("BOOK")) && subrecord == sig("CNAM")) return StringSource::dl;
  if (record == sig("INFO") && subrecord != sig("RNAM")) return StringSource::il;
  return StringSource::normal;
}

std::string_view string_source_extension(StringSource source) noexcept {
  switch (source) {
    case StringSource::dl:
      return "DLSTRINGS";
    case StringSource::il:
      return "ILSTRINGS";
    case StringSource::normal:
      break;
  }
  return "STRINGS";
}

StringTables StringTables::load(const Environment& env,
                                const std::filesystem::path& strings_dir,
                                std::string_view language,
                                const archive::AssetResolver* archives) {
  return load_tables(env, &strings_dir, language, archives);
}

StringTables StringTables::load_from_assets(const Environment& env,
                                            std::string_view language,
                                            const archive::AssetResolver& assets) {
  return load_tables(env, nullptr, language, &assets);
}

StringTables StringTables::load_tables(const Environment& env,
                                       const std::filesystem::path* strings_dir,
                                       std::string_view language,
                                       const archive::AssetResolver* archives) {
  validate_language(language);
  StringTables result;
  result.language_ = std::string(language);
  result.tables_.resize(env.plugins().size());
  std::vector<FileIndex> dirs;
  if (strings_dir != nullptr) dirs.push_back(list_directory(*strings_dir));
  const bool resolver_loose = strings_dir == nullptr;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    for (auto& snapshot : resolve_plugin_tables(dirs, env.plugin(plugin), result.language_, archives, resolver_loose)) {
      auto& found = snapshot.resolved;
      Table table;
      table.path = std::move(found.path);
      table.strings.reserve(found.table.entries.size());
      for (auto& entry : found.table.entries) {
        const auto* text = reinterpret_cast<const char*>(entry.text.data());
        table.strings.emplace(entry.id, std::string(text, entry.text.size()));
      }
      result.tables_[plugin][static_cast<std::size_t>(found.source)] = std::move(table);
    }
  }
  return result;
}

const std::filesystem::path* StringTables::table_path(std::size_t plugin, StringSource source) const noexcept {
  if (plugin >= tables_.size()) return nullptr;
  const auto& table = tables_[plugin][static_cast<std::size_t>(source)];
  return table ? &table->path : nullptr;
}

std::optional<std::string_view> StringTables::lookup_field(std::size_t plugin,
                                                           Signature record,
                                                           Signature subrecord,
                                                           std::uint32_t id) const noexcept {
  return lookup(plugin, string_source(record, subrecord), id);
}

std::optional<std::string_view> StringTables::lookup(std::size_t plugin,
                                                     StringSource source,
                                                     std::uint32_t id) const noexcept {
  if (plugin >= tables_.size()) return std::nullopt;
  const auto& table = tables_[plugin][static_cast<std::size_t>(source)];
  if (!table) return std::nullopt;
  const auto it = table->strings.find(id);
  if (it == table->strings.end()) return std::nullopt;
  return std::string_view{it->second};
}

std::optional<std::string_view> StringTables::resolve_name(const Environment& env, const RecordRef& ref) const {
  if (ref.record == nullptr) return std::nullopt;
  const auto name = decode_record_name(env.plugin(ref.plugin), *ref.record);
  switch (name.kind) {
    case NameKind::inline_text:
      return name.text;
    case NameKind::string_id:
      return lookup(ref.plugin, StringSource::normal, name.string_id);
    case NameKind::absent:
    case NameKind::malformed:
      break;
  }
  return std::nullopt;
}

}

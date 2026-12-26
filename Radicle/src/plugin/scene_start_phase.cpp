#include "scene_writer_internal.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/scalar.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace fo4::detail {
namespace {

bool resolves_to_scene(std::uint32_t raw, const PluginFormIdContext& context, const FormKey& scene) {
  try {
    return resolve_plugin_form_id(RawFormId{raw}, context) == scene;
  } catch (const FormIdError&) {
    return false;
  }
}

}  // namespace

std::optional<std::uint32_t> read_u32(const Record& record, std::size_t at) {
  const auto& data = record.subrecords[at].data;
  if (data.size() != 4) return std::nullopt;
  return fo4::binary::checked::read_u32(data);
}

static bool names_scene(const Record& record, const PluginFormIdContext& context, const FormKey& scene) {
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature != sig("LCEP")) continue;
    const auto raw = read_u32(record, at);
    if (raw && resolves_to_scene(*raw, context, scene)) return true;
  }
  return false;
}

void remap_scene_phase_vmad(Plugin& plugin, const Record& record,
                            const std::vector<std::uint32_t>& old_to_new) {
  static_cast<void>(remap_scene_phase_indices(plugin, record.form_key, old_to_new));
}

std::vector<StartScenePhaseEdit> start_scene_phase_edits(Plugin& plugin,
                                                         const FormKey& scene,
                                                         const std::vector<std::uint32_t>& old_to_new) {
  std::vector<StartScenePhaseEdit> edits;
  const auto context = plugin_form_id_context(plugin);
  visit_records(plugin, [&](Record& record) {
    if (record.header.signature != sig("SCEN")) return;
    env::detail::SceneLayout layout;
    try {
      layout = checked_scene_layout(record);
    } catch (const schema::ScalarError&) {
      if (record.form_key == scene || names_scene(record, context, scene)) throw;
      return;
    }
    for (const auto& action : layout.actions) {
      const auto& type = record.subrecords[action.open].data;
      if (type.size() != 2 || type[0] != std::byte{4} || type[1] != std::byte{0}) continue;
      bool targets_scene = false;
      for (std::size_t at = action.header_end; at < action.close; ++at) {
        const auto& sub = record.subrecords[at];
        if (sub.signature == sig("LCEP") || sub.signature == sig("HTID")) {
          const auto raw = sub.signature == sig("LCEP") ? read_u32(record, at) : std::nullopt;
          targets_scene = raw && resolves_to_scene(*raw, context, scene);
        } else if (targets_scene && sub.signature == sig("INTT") && sub.data.size() == 2) {
          const auto value = static_cast<std::uint16_t>(std::to_integer<std::uint8_t>(sub.data[0]) |
                                                        std::to_integer<std::uint8_t>(sub.data[1]) << 8);
          if (value < old_to_new.size() && old_to_new[value] != value) {
            if (old_to_new[value] > 0xFFFFu) {
              throw schema::ScalarError("a Start Scene target would move past the 16-bit phase index range");
            }
            edits.push_back(StartScenePhaseEdit{&record, at, static_cast<std::uint16_t>(old_to_new[value])});
          }
        }
      }
    }
  });
  return edits;
}

void apply_start_scene_phase_edits(Plugin& plugin, const std::vector<StartScenePhaseEdit>& edits) {
  for (const auto& edit : edits) {
    auto& data = edit.record->subrecords[edit.subrecord].data;
    data[0] = std::byte{static_cast<std::uint8_t>(edit.value & 0xFFu)};
    data[1] = std::byte{static_cast<std::uint8_t>(edit.value >> 8)};
    mark_record_modified(plugin, *edit.record);
  }
}

}  // namespace fo4::detail

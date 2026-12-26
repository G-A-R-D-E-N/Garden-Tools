#include "fo4/forms/npc_visual.hpp"

#include "fo4/binary/checked.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fo4::forms {

ColorForm decode_color_form(const env::RecordRef& ref, bool* has_cnam) {
  if (ref.record == nullptr || ref.record->header.signature != sig_clfm) {
    throw NpcVisualError("record is not a CLFM");
  }
  ColorForm out;
  if (has_cnam != nullptr) *has_cnam = false;
  out.form_key = ref.record->form_key;
  if (const auto* edid = find_subrecord(*ref.record, sig_edid)) out.editor_id = zstring_lossy(edid->data);
  if (const auto* fnam = find_subrecord(*ref.record, sig_fnam); fnam != nullptr && fnam->data.size() >= 4) {
    out.flags = fo4::binary::checked::read_u32(fnam->data, 0);
  }
  if (const auto* cnam = find_subrecord(*ref.record, sig_cnam); cnam != nullptr) {
    if (cnam->data.size() < 4) throw NpcVisualError("CLFM CNAM is shorter than 4 bytes");
    out.raw_color = fo4::binary::checked::read_u32(cnam->data, 0);
    if (has_cnam != nullptr) *has_cnam = true;
    if (out.is_remapping_index()) {
      std::memcpy(&out.remapping_index, cnam->data.data(), sizeof(float));
    } else {
      for (std::size_t i = 0; i < 4; ++i) out.rgba[i] = static_cast<std::uint8_t>(cnam->data[i]);
    }
  }
  return out;
}

}  // namespace fo4::forms

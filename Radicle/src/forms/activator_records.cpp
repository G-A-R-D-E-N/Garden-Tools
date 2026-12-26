#include "fo4/forms/definition_records.hpp"
#include "typed_record_io.hpp"

namespace fo4::forms {
namespace {

void codec_moveable_static(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_raw("VMAD", v.script_data)
      .bounds(v.bounds)
      .opt_link("PTRN", v.preview_transform)
      .opt_localized("FULL", v.full_name)
      .model(v.model)
      .destructible(v.destructible)
      .keywords(v.keywords)
      .properties(v.properties)
      .req_u8("DATA", v.on_local_map)
      .opt_link("SNAM", v.looping_sound);
}

void codec_talking_activator(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .opt_raw("VMAD", v.script_data)
      .bounds(v.bounds)
      .opt_localized("FULL", v.full_name)
      .model(v.model)
      .destructible(v.destructible)
      .keywords(v.keywords)
      .req_raw("PNAM", v.unknown_pnam)
      .opt_link("SNAM", v.looping_sound)
      .req_raw("FNAM", v.unknown_fnam)
      .opt_link("VNAM", v.voice_type);
}

}  // namespace

MoveableStatic decode_moveable_static(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<MoveableStatic>(plugin, key, "MSTT", [](auto& io, auto& v) { codec_moveable_static(io, v); });
}
std::vector<Subrecord> encode_moveable_static(const Plugin& plugin, const MoveableStatic& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_moveable_static(io, v); });
}

TalkingActivator decode_talking_activator(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<TalkingActivator>(plugin, key, "TACT", [](auto& io, auto& v) { codec_talking_activator(io, v); });
}
std::vector<Subrecord> encode_talking_activator(const Plugin& plugin, const TalkingActivator& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_talking_activator(io, v); });
}

}  // namespace fo4::forms

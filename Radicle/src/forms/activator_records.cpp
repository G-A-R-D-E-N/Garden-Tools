#include "fo4/forms/activator_records.hpp"

#include "typed_record_io.hpp"

namespace fo4::forms {

MoveableStatic decode_moveable_static(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "MSTT"};
  MoveableStatic out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("VMAD")) out.script_data = p.raw(*sub);
  out.bounds = tio::take_bounds(p);
  if (const auto* sub = p.take_if("PTRN")) out.preview_transform = p.link(*sub);
  if (const auto* sub = p.take_if("FULL")) out.full_name = p.localized(*sub);
  out.model = tio::take_model(p);
  out.destructible = tio::take_destructible(p);
  out.keywords = tio::take_keywords(p);
  out.properties = tio::take_properties(p);
  out.on_local_map = p.u8(p.require("DATA"));
  if (const auto* sub = p.take_if("SNAM")) out.looping_sound = p.link(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_moveable_static(const Plugin& plugin, const MoveableStatic& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.script_data) b.add("VMAD", *value.script_data);
  tio::put_bounds(b, value.bounds);
  if (value.preview_transform) b.add_link("PTRN", *value.preview_transform);
  b.add_localized("FULL", value.full_name);
  tio::put_model(b, value.model);
  tio::put_destructible(b, value.destructible);
  tio::put_keywords(b, value.keywords);
  tio::put_properties(b, value.properties);
  b.add("DATA", tio::Out{}.u8(value.on_local_map).take());
  if (value.looping_sound) b.add_link("SNAM", *value.looping_sound);
  return b.take();
}

TalkingActivator decode_talking_activator(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "TACT"};
  TalkingActivator out;
  out.editor_id = p.editor_id();
  if (const auto* sub = p.take_if("VMAD")) out.script_data = p.raw(*sub);
  out.bounds = tio::take_bounds(p);
  if (const auto* sub = p.take_if("FULL")) out.full_name = p.localized(*sub);
  out.model = tio::take_model(p);
  out.destructible = tio::take_destructible(p);
  out.keywords = tio::take_keywords(p);
  out.unknown_pnam = p.raw(p.require("PNAM"));
  if (const auto* sub = p.take_if("SNAM")) out.looping_sound = p.link(*sub);
  out.unknown_fnam = p.raw(p.require("FNAM"));
  if (const auto* sub = p.take_if("VNAM")) out.voice_type = p.link(*sub);
  p.finish();
  return out;
}

std::vector<Subrecord> encode_talking_activator(const Plugin& plugin, const TalkingActivator& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  if (value.script_data) b.add("VMAD", *value.script_data);
  tio::put_bounds(b, value.bounds);
  b.add_localized("FULL", value.full_name);
  tio::put_model(b, value.model);
  tio::put_destructible(b, value.destructible);
  tio::put_keywords(b, value.keywords);
  b.add("PNAM", value.unknown_pnam);
  if (value.looping_sound) b.add_link("SNAM", *value.looping_sound);
  b.add("FNAM", value.unknown_fnam);
  if (value.voice_type) b.add_link("VNAM", *value.voice_type);
  return b.take();
}

}  // namespace fo4::forms

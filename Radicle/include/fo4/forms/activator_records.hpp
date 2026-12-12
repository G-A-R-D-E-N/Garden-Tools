#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <vector>

namespace fo4::forms {

struct MoveableStatic {
  std::string editor_id;
  std::optional<RawBytes> script_data;
  std::optional<RecordBounds> bounds;
  std::optional<FormKey> preview_transform;
  std::optional<schema::LocalizedString> full_name;
  std::optional<ModelBlock> model;
  std::optional<Destructible> destructible;
  std::optional<std::vector<FormKey>> keywords;
  std::optional<std::vector<ObjectProperty>> properties;
  std::uint8_t on_local_map{1};
  std::optional<FormKey> looping_sound;
};

struct TalkingActivator {
  std::string editor_id;
  std::optional<RawBytes> script_data;
  std::optional<RecordBounds> bounds;
  std::optional<schema::LocalizedString> full_name;
  std::optional<ModelBlock> model;
  std::optional<Destructible> destructible;
  std::optional<std::vector<FormKey>> keywords;
  RawBytes unknown_pnam;
  std::optional<FormKey> looping_sound;
  RawBytes unknown_fnam;
  std::optional<FormKey> voice_type;
};

MoveableStatic decode_moveable_static(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_moveable_static(const Plugin& plugin, const MoveableStatic& value);

TalkingActivator decode_talking_activator(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_talking_activator(const Plugin& plugin, const TalkingActivator& value);

}  // namespace fo4::forms

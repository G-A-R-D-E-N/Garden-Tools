#pragma once

#include "fo4/binary/checked.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/typed_record_common.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <cstring>
#include <span>
#include <string>
#include <string_view>

namespace fo4::forms::tio {

class Out {
public:
  Out& u8(std::uint8_t value) {
    bytes_.push_back(std::byte{value});
    return *this;
  }
  Out& u16(std::uint16_t value) { return u8(static_cast<std::uint8_t>(value)).u8(static_cast<std::uint8_t>(value >> 8)); }
  Out& u32(std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) u8(static_cast<std::uint8_t>(value >> shift));
    return *this;
  }
  Out& i16(std::int16_t value) { return u16(static_cast<std::uint16_t>(value)); }
  Out& i32(std::int32_t value) { return u32(static_cast<std::uint32_t>(value)); }
  Out& f32(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return u32(bits);
  }
  Out& raw(std::span<const std::byte> data) {
    bytes_.insert(bytes_.end(), data.begin(), data.end());
    return *this;
  }
  Out& text(std::string_view value) {
    for (const char ch : value) u8(static_cast<std::uint8_t>(ch));
    return u8(0);
  }
  RawBytes take() { return std::move(bytes_); }

private:
  RawBytes bytes_;
};

inline const Record& require_record(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw TypedRecordError("no such record: " + key.to_string());
  return *record;
}

inline std::uint8_t byte_at(std::span<const std::byte> data, std::size_t offset) {
  return std::to_integer<std::uint8_t>(data[offset]);
}

class Parser {
public:
  Parser(const Plugin& plugin, const Record& record, std::string_view expected)
      : plugin_(plugin), record_(record), context_(plugin_form_id_context(plugin)) {
    if (record.header.signature != fo4::sig(expected)) {
      fail("is not a " + std::string{expected});
    }
    try {
      require_decodable(record);
    } catch (const std::invalid_argument& error) {
      fail(error.what());
    }
    for (const auto& subrecord : record.subrecords) subs_.push_back(&subrecord);
  }

  const PluginFormIdContext& context() const { return context_; }

  [[noreturn]] void fail(std::string_view what) const {
    throw TypedRecordError(record_.header.signature.to_string() + " " + record_.form_key.to_string() +
                           ": " + std::string{what});
  }

  bool more() const { return pos_ < subs_.size(); }
  bool at(std::string_view signature) const { return more() && subs_[pos_]->signature == fo4::sig(signature); }
  const Subrecord& take() { return *subs_[pos_++]; }
  const Subrecord* take_if(std::string_view signature) { return at(signature) ? subs_[pos_++] : nullptr; }
  const Subrecord& require(std::string_view signature) {
    if (!at(signature)) fail("expected " + std::string{signature});
    return take();
  }
  void finish() const {
    if (more()) fail("unexpected subrecord " + subs_[pos_]->signature.to_string());
  }

  std::span<const std::byte> sized(const Subrecord& sub, std::size_t size) const {
    if (sub.data.size() != size) {
      fail(sub.signature.to_string() + " is " + std::to_string(sub.data.size()) + " bytes, expected " +
           std::to_string(size));
    }
    return sub.data;
  }

  std::span<const std::byte> multiple(const Subrecord& sub, std::size_t stride) const {
    if (sub.data.size() % stride != 0) {
      fail(sub.signature.to_string() + " is " + std::to_string(sub.data.size()) +
           " bytes, not a multiple of " + std::to_string(stride));
    }
    return sub.data;
  }

  std::uint8_t u8(const Subrecord& sub) const { return byte_at(sized(sub, 1), 0); }
  std::uint16_t u16(const Subrecord& sub) const { return fo4::binary::checked::read_u16(sized(sub, 2)); }
  std::uint32_t u32(const Subrecord& sub) const { return fo4::binary::checked::read_u32(sized(sub, 4)); }
  std::int32_t i32(const Subrecord& sub) const { return fo4::binary::checked::read_i32(sized(sub, 4)); }
  float f32(const Subrecord& sub) const { return fo4::binary::checked::read_f32(sized(sub, 4)); }

  FormKey link_at(std::span<const std::byte> data, std::size_t offset) const {
    const RawFormId raw{fo4::binary::checked::read_u32(data, offset)};
    try {
      return resolve_plugin_form_id(raw, context_);
    } catch (const FormIdError& error) {
      fail(error.what());
    }
  }
  FormKey link(const Subrecord& sub) const { return link_at(sized(sub, 4), 0); }

  std::string text(const Subrecord& sub) const {
    const auto view = zstring_view(sub);
    if (!view) fail(sub.signature.to_string() + " must be one NUL-terminated string");
    return std::string{*view};
  }

  schema::LocalizedString localized(const Subrecord& sub) const {
    try {
      return schema::read_localized_string(plugin_, record_.header.signature, sub.signature, sub);
    } catch (const std::exception& error) {
      fail(sub.signature.to_string() + ": " + error.what());
    }
  }

  std::string editor_id() {
    const auto* sub = take_if("EDID");
    return sub == nullptr ? std::string{} : text(*sub);
  }

  RawBytes raw(const Subrecord& sub) const { return RawBytes{sub.data.begin(), sub.data.end()}; }

private:
  const Plugin& plugin_;
  const Record& record_;
  PluginFormIdContext context_;
  std::vector<const Subrecord*> subs_;
  std::size_t pos_{0};
};

class Builder {
public:
  explicit Builder(const Plugin& plugin) : context_(plugin_form_id_context(plugin)) {}

  std::uint32_t id(const FormKey& key) const { return encode_plugin_form_id(key, context_).value(); }

  void add(std::string_view signature, RawBytes data) {
    subs_.push_back(make_subrecord(fo4::sig(signature), std::move(data)));
  }
  void add_text(std::string_view signature, std::string_view value) { add(signature, Out{}.text(value).take()); }
  void add_link(std::string_view signature, const FormKey& key) { add(signature, Out{}.u32(id(key)).take()); }
  void add_u32(std::string_view signature, std::uint32_t value) { add(signature, Out{}.u32(value).take()); }
  void add_f32(std::string_view signature, float value) { add(signature, Out{}.f32(value).take()); }
  void add_editor_id(const std::string& value) {
    if (!value.empty()) add_text("EDID", value);
  }
  void add_localized(std::string_view signature, const std::optional<schema::LocalizedString>& value) {
    if (value) add(signature, schema::write_localized_string(*value));
  }

  std::vector<Subrecord> take() { return std::move(subs_); }

private:
  PluginFormIdContext context_;
  std::vector<Subrecord> subs_;
};

inline LooseLink loose_link_at(const Parser& p, std::span<const std::byte> data, std::size_t offset) {
  const auto raw = fo4::binary::checked::read_u32(data, offset);
  LooseLink out;
  try {
    out.key = resolve_plugin_form_id(RawFormId{raw}, p.context());
  } catch (const FormIdError&) {
    out.unresolved = raw;
  }
  return out;
}

inline std::uint32_t loose_link_id(const Builder& b, const LooseLink& link) {
  return link.unresolved ? *link.unresolved : b.id(link.key);
}

inline std::optional<RecordBounds> take_bounds(Parser& p) {
  const auto* sub = p.take_if("OBND");
  if (sub == nullptr) return std::nullopt;
  const auto data = p.sized(*sub, 12);
  RecordBounds bounds;
  for (std::size_t i = 0; i < 6; ++i) bounds.values[i] = fo4::binary::checked::read_i16(data, i * 2);
  return bounds;
}

inline void put_bounds(Builder& b, const std::optional<RecordBounds>& bounds) {
  if (!bounds) return;
  Out out;
  for (const auto value : bounds->values) out.i16(value);
  b.add("OBND", out.take());
}

inline std::optional<std::vector<FormKey>> take_keywords(Parser& p) {
  const auto* ksiz = p.take_if("KSIZ");
  if (ksiz == nullptr) return std::nullopt;
  const auto count = p.u32(*ksiz);
  std::vector<FormKey> keys;
  if (const auto* kwda = p.take_if("KWDA")) {
    const auto data = p.multiple(*kwda, 4);
    for (std::size_t offset = 0; offset < data.size(); offset += 4) keys.push_back(p.link_at(data, offset));
  }
  if (keys.size() != count) p.fail("KSIZ does not match the KWDA count");
  return keys;
}

inline void put_keywords(Builder& b, const std::optional<std::vector<FormKey>>& keywords) {
  if (!keywords) return;
  b.add_u32("KSIZ", static_cast<std::uint32_t>(keywords->size()));
  if (keywords->empty()) return;
  Out out;
  for (const auto& key : *keywords) out.u32(b.id(key));
  b.add("KWDA", out.take());
}

inline std::optional<std::vector<ObjectProperty>> take_properties(Parser& p) {
  const auto* prps = p.take_if("PRPS");
  if (prps == nullptr) return std::nullopt;
  const auto data = p.multiple(*prps, 8);
  std::vector<ObjectProperty> out;
  for (std::size_t offset = 0; offset < data.size(); offset += 8) {
    out.push_back({p.link_at(data, offset), fo4::binary::checked::read_f32(data, offset + 4)});
  }
  return out;
}

inline void put_properties(Builder& b, const std::optional<std::vector<ObjectProperty>>& properties) {
  if (!properties) return;
  Out out;
  for (const auto& property : *properties) out.u32(b.id(property.actor_value)).f32(property.value);
  b.add("PRPS", out.take());
}

inline std::optional<ModelBlock> take_model(Parser& p) {
  const auto* modl = p.take_if("MODL");
  if (modl == nullptr) return std::nullopt;
  ModelBlock model;
  model.path = p.text(*modl);
  if (const auto* sub = p.take_if("MODT")) model.texture_data = p.raw(*sub);
  if (const auto* sub = p.take_if("MODC")) model.color_remapping = p.f32(*sub);
  if (const auto* sub = p.take_if("MODS")) model.material_swap = p.link(*sub);
  if (const auto* sub = p.take_if("MODF")) model.flags = p.u8(*sub);
  return model;
}

inline void put_model(Builder& b, const std::optional<ModelBlock>& model) {
  if (!model) return;
  b.add_text("MODL", model->path);
  if (model->texture_data) b.add("MODT", *model->texture_data);
  if (model->color_remapping) b.add_f32("MODC", *model->color_remapping);
  if (model->material_swap) b.add_link("MODS", *model->material_swap);
  if (model->flags) b.add("MODF", Out{}.u8(*model->flags).take());
}

inline std::optional<Destructible> take_destructible(Parser& p) {
  const auto* dest = p.take_if("DEST");
  if (dest == nullptr) return std::nullopt;
  const auto header = p.sized(*dest, 8);
  Destructible out;
  out.health = fo4::binary::checked::read_i32(header, 0);
  out.stage_count = byte_at(header, 4);
  out.flags = byte_at(header, 5);
  out.reserved = {byte_at(header, 6), byte_at(header, 7)};
  if (const auto* damc = p.take_if("DAMC")) {
    const auto data = p.multiple(*damc, 8);
    std::vector<DestructionResistance> resistances;
    for (std::size_t offset = 0; offset < data.size(); offset += 8) {
      resistances.push_back({p.link_at(data, offset), fo4::binary::checked::read_u32(data, offset + 4)});
    }
    out.resistances = std::move(resistances);
  }
  while (p.at("DSTD")) {
    const auto data = p.sized(p.take(), 20);
    DestructionStage stage;
    stage.data.health_percent = byte_at(data, 0);
    stage.data.index = byte_at(data, 1);
    stage.data.model_damage_stage = byte_at(data, 2);
    stage.data.flags = byte_at(data, 3);
    stage.data.self_damage_per_second = fo4::binary::checked::read_i32(data, 4);
    stage.data.explosion = p.link_at(data, 8);
    stage.data.debris = p.link_at(data, 12);
    stage.data.debris_count = fo4::binary::checked::read_i32(data, 16);
    if (const auto* dsta = p.take_if("DSTA")) stage.sequence_name = p.text(*dsta);
    if (const auto* dmdl = p.take_if("DMDL")) {
      DestructionStageModel model;
      model.path = p.text(*dmdl);
      if (const auto* sub = p.take_if("DMDT")) model.texture_data = p.raw(*sub);
      if (const auto* sub = p.take_if("DMDC")) model.color_remapping = p.f32(*sub);
      if (const auto* sub = p.take_if("DMDS")) model.material_swap = p.link(*sub);
      stage.model = std::move(model);
    }
    p.sized(p.require("DSTF"), 0);
    out.stages.push_back(std::move(stage));
  }
  return out;
}

inline void put_destructible(Builder& b, const std::optional<Destructible>& destructible) {
  if (!destructible) return;
  b.add("DEST", Out{}
                    .i32(destructible->health)
                    .u8(destructible->stage_count)
                    .u8(destructible->flags)
                    .u8(destructible->reserved[0])
                    .u8(destructible->reserved[1])
                    .take());
  if (destructible->resistances) {
    Out out;
    for (const auto& resistance : *destructible->resistances) {
      out.u32(b.id(resistance.damage_type)).u32(resistance.value);
    }
    b.add("DAMC", out.take());
  }
  for (const auto& stage : destructible->stages) {
    const auto& d = stage.data;
    b.add("DSTD", Out{}
                      .u8(d.health_percent)
                      .u8(d.index)
                      .u8(d.model_damage_stage)
                      .u8(d.flags)
                      .i32(d.self_damage_per_second)
                      .u32(b.id(d.explosion))
                      .u32(b.id(d.debris))
                      .i32(d.debris_count)
                      .take());
    if (stage.sequence_name) b.add_text("DSTA", *stage.sequence_name);
    if (stage.model) {
      b.add_text("DMDL", stage.model->path);
      if (stage.model->texture_data) b.add("DMDT", *stage.model->texture_data);
      if (stage.model->color_remapping) b.add_f32("DMDC", *stage.model->color_remapping);
      if (stage.model->material_swap) b.add_link("DMDS", *stage.model->material_swap);
    }
    b.add("DSTF", RawBytes{});
  }
}

}  // namespace fo4::forms::tio

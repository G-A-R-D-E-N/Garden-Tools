#pragma once

#include "fo4/binary/checked.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/typed_record_common.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <array>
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
  Out& i8(std::int8_t value) { return u8(static_cast<std::uint8_t>(value)); }
  Out& i16(std::int16_t value) { return u16(static_cast<std::uint16_t>(value)); }
  Out& i32(std::int32_t value) { return u32(static_cast<std::uint32_t>(value)); }
  Out& u64(std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) u8(static_cast<std::uint8_t>(value >> shift));
    return *this;
  }
  Out& i64(std::int64_t value) { return u64(static_cast<std::uint64_t>(value)); }
  Out& f32(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return u32(bits);
  }
  Out& zero(std::size_t count) {
    bytes_.insert(bytes_.end(), count, std::byte{0});
    return *this;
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
  const Record& record() const { return record_; }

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
  std::int16_t i16(const Subrecord& sub) const { return static_cast<std::int16_t>(u16(sub)); }
  std::uint32_t u32(const Subrecord& sub) const { return fo4::binary::checked::read_u32(sized(sub, 4)); }
  std::int32_t i32(const Subrecord& sub) const { return fo4::binary::checked::read_i32(sized(sub, 4)); }
  float f32(const Subrecord& sub) const { return fo4::binary::checked::read_f32(sized(sub, 4)); }

  FormKey link_at(std::span<const std::byte> data, std::size_t offset) const {
    const RawFormId raw{fo4::binary::checked::read_u32(data, offset)};
    try {
      return resolve_record_link(raw, context_);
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

  const PluginFormIdContext& context() const { return context_; }
  std::uint32_t id(const FormKey& key) const { return encode_plugin_link(key, context_).value(); }

  void add(std::string_view signature, RawBytes data) {
    subs_.push_back(make_subrecord(fo4::sig(signature), std::move(data)));
  }
  void add_text(std::string_view signature, std::string_view value) { add(signature, Out{}.text(value).take()); }
  void add_link(std::string_view signature, const FormKey& key) { add(signature, Out{}.u32(id(key)).take()); }
  void add_u8(std::string_view signature, std::uint8_t value) { add(signature, Out{}.u8(value).take()); }
  void add_u16(std::string_view signature, std::uint16_t value) { add(signature, Out{}.u16(value).take()); }
  void add_i16(std::string_view signature, std::int16_t value) { add(signature, Out{}.i16(value).take()); }
  void add_u32(std::string_view signature, std::uint32_t value) { add(signature, Out{}.u32(value).take()); }
  void add_i32(std::string_view signature, std::int32_t value) { add(signature, Out{}.i32(value).take()); }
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

inline LooseLink loose_link_at(const PluginFormIdContext& ctx, std::span<const std::byte> data, std::size_t offset) {
  const auto raw = fo4::binary::checked::read_u32(data, offset);
  LooseLink out;
  try {
    out.key = resolve_record_link(RawFormId{raw}, ctx);
  } catch (const FormIdError&) {
    out.unresolved = raw;
  }
  return out;
}

inline LooseLink loose_link_at(const Parser& p, std::span<const std::byte> data, std::size_t offset) {
  return loose_link_at(p.context(), data, offset);
}

inline std::uint32_t loose_link_id(const PluginFormIdContext& ctx, const LooseLink& link) {
  return link.unresolved ? *link.unresolved : encode_plugin_link(link.key, ctx).value();
}

inline std::uint32_t loose_link_id(const Builder& b, const LooseLink& link) {
  return loose_link_id(b.context(), link);
}

class BinIn {
public:
  BinIn(const Parser& p, std::span<const std::byte> data) : p_(&p), ctx_(p.context()), data_(data) {}
  BinIn(const PluginFormIdContext& ctx, std::span<const std::byte> data) : ctx_(ctx), data_(data) {}

  bool has_more() const { return pos_ < data_.size(); }
  std::size_t remaining() const { return pos_ < data_.size() ? data_.size() - pos_ : 0; }
  BinIn& skip(std::size_t n) { pos_ += n; return *this; }
  BinIn& u8(std::uint8_t& v) { v = byte_at(data_, pos_); pos_ += 1; return *this; }
  BinIn& i8(std::int8_t& v) { v = static_cast<std::int8_t>(byte_at(data_, pos_)); pos_ += 1; return *this; }
  BinIn& u16(std::uint16_t& v) { v = fo4::binary::checked::read_u16(data_, pos_); pos_ += 2; return *this; }
  BinIn& i16(std::int16_t& v) { v = fo4::binary::checked::read_i16(data_, pos_); pos_ += 2; return *this; }
  BinIn& u32(std::uint32_t& v) { v = fo4::binary::checked::read_u32(data_, pos_); pos_ += 4; return *this; }
  BinIn& i32(std::int32_t& v) { v = fo4::binary::checked::read_i32(data_, pos_); pos_ += 4; return *this; }
  BinIn& u64(std::uint64_t& v) {
    const std::uint64_t lo = fo4::binary::checked::read_u32(data_, pos_);
    const std::uint64_t hi = fo4::binary::checked::read_u32(data_, pos_ + 4);
    v = lo | (hi << 32);
    pos_ += 8;
    return *this;
  }
  BinIn& i64(std::int64_t& v) { std::uint64_t u = 0; u64(u); v = static_cast<std::int64_t>(u); return *this; }
  BinIn& f32(float& v) { v = fo4::binary::checked::read_f32(data_, pos_); pos_ += 4; return *this; }
  BinIn& link(FormKey& v) {
    v = p_ != nullptr ? p_->link_at(data_, pos_)
                      : resolve_record_link(RawFormId{fo4::binary::checked::read_u32(data_, pos_)}, ctx_);
    pos_ += 4;
    return *this;
  }
  BinIn& slot(FormKey& v) {
    const auto raw = RawFormId{fo4::binary::checked::read_u32(data_, pos_)};
    pos_ += 4;
    v = raw.is_null() ? FormKey{} : resolve_record_link(raw, ctx_);
    return *this;
  }
  BinIn& loose_link(LooseLink& v) { v = loose_link_at(ctx_, data_, pos_); pos_ += 4; return *this; }
  template <std::size_t N>
  BinIn& bytes(std::array<std::uint8_t, N>& arr) { for (auto& x : arr) u8(x); return *this; }
  template <std::size_t N>
  BinIn& raw_bytes(std::array<std::byte, N>& arr) {
    for (auto& x : arr) {
      x = data_[pos_++];
    }
    return *this;
  }
  template <std::size_t N>
  BinIn& floats(std::array<float, N>& arr) { for (auto& x : arr) f32(x); return *this; }
  template <std::size_t N>
  BinIn& i16s(std::array<std::int16_t, N>& arr) { for (auto& x : arr) i16(x); return *this; }

private:
  const Parser* p_{nullptr};
  const PluginFormIdContext& ctx_;
  std::span<const std::byte> data_;
  std::size_t pos_{0};
};

class BinOut {
public:
  explicit BinOut(const Builder& b) : ctx_(b.context()) {}
  explicit BinOut(const PluginFormIdContext& ctx) : ctx_(ctx) {}

  bool has_more() const { return true; }
  BinOut& skip(std::size_t n) { out_.zero(n); return *this; }
  BinOut& u8(std::uint8_t v) { out_.u8(v); return *this; }
  BinOut& i8(std::int8_t v) { out_.i8(v); return *this; }
  BinOut& u16(std::uint16_t v) { out_.u16(v); return *this; }
  BinOut& i16(std::int16_t v) { out_.i16(v); return *this; }
  BinOut& u32(std::uint32_t v) { out_.u32(v); return *this; }
  BinOut& i32(std::int32_t v) { out_.i32(v); return *this; }
  BinOut& u64(std::uint64_t v) { out_.u64(v); return *this; }
  BinOut& i64(std::int64_t v) { out_.i64(v); return *this; }
  BinOut& f32(float v) { out_.f32(v); return *this; }
  BinOut& link(const FormKey& v) { out_.u32(encode_plugin_link(v, ctx_).value()); return *this; }
  BinOut& slot(const FormKey& v) { out_.u32(v.owner().empty() ? 0u : encode_plugin_link(v, ctx_).value()); return *this; }
  BinOut& loose_link(const LooseLink& v) { out_.u32(loose_link_id(ctx_, v)); return *this; }
  template <std::size_t N>
  BinOut& bytes(const std::array<std::uint8_t, N>& arr) { for (auto x : arr) u8(x); return *this; }
  template <std::size_t N>
  BinOut& raw_bytes(const std::array<std::byte, N>& arr) {
    for (auto x : arr) {
      out_.u8(std::to_integer<std::uint8_t>(x));
    }
    return *this;
  }
  template <std::size_t N>
  BinOut& floats(const std::array<float, N>& arr) { for (auto x : arr) f32(x); return *this; }
  template <std::size_t N>
  BinOut& i16s(const std::array<std::int16_t, N>& arr) { for (auto x : arr) i16(x); return *this; }
  RawBytes take() { return out_.take(); }

private:
  const PluginFormIdContext& ctx_;
  Out out_;
};

inline std::optional<RecordBounds> take_bounds(Parser& p) {
  const auto* sub = p.take_if("OBND");
  if (sub == nullptr) return std::nullopt;
  RecordBounds bounds;
  BinIn{p, p.sized(*sub, 12)}.i16s(bounds.values);
  return bounds;
}

inline void put_bounds(Builder& b, const std::optional<RecordBounds>& bounds) {
  if (!bounds) return;
  BinOut out{b};
  out.i16s(bounds->values);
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
  if (model->flags) b.add_u8("MODF", *model->flags);
}

inline void visit_dest_header(auto& io, auto& d) {
  io.i32(d.health).u8(d.stage_count).u8(d.flags).bytes(d.reserved);
}

inline void visit_dest_stage(auto& io, auto& d) {
  io.u8(d.health_percent)
      .u8(d.index)
      .u8(d.model_damage_stage)
      .u8(d.flags)
      .i32(d.self_damage_per_second)
      .link(d.explosion)
      .link(d.debris)
      .i32(d.debris_count);
}

inline std::optional<Destructible> take_destructible(Parser& p) {
  const auto* dest = p.take_if("DEST");
  if (dest == nullptr) return std::nullopt;
  Destructible out;
  BinIn header_in{p, p.sized(*dest, 8)};
  visit_dest_header(header_in, out);
  if (const auto* damc = p.take_if("DAMC")) {
    const auto data = p.multiple(*damc, 8);
    std::vector<DestructionResistance> resistances;
    for (std::size_t offset = 0; offset < data.size(); offset += 8) {
      resistances.push_back({p.link_at(data, offset), fo4::binary::checked::read_u32(data, offset + 4)});
    }
    out.resistances = std::move(resistances);
  }
  while (p.at("DSTD")) {
    DestructionStage stage;
    BinIn stage_in{p, p.sized(p.take(), 20)};
    visit_dest_stage(stage_in, stage.data);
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
  BinOut header_out{b};
  visit_dest_header(header_out, *destructible);
  b.add("DEST", header_out.take());
  if (destructible->resistances) {
    Out out;
    for (const auto& resistance : *destructible->resistances) {
      out.u32(b.id(resistance.damage_type)).u32(resistance.value);
    }
    b.add("DAMC", out.take());
  }
  for (const auto& stage : destructible->stages) {
    BinOut stage_out{b};
    visit_dest_stage(stage_out, stage.data);
    b.add("DSTD", stage_out.take());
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

class Reader {
public:
  explicit Reader(Parser& p) : p_(p) {}

  Reader& editor_id(std::string& v) { v = p_.editor_id(); return *this; }
  Reader& bounds(std::optional<RecordBounds>& v) { v = take_bounds(p_); return *this; }
  Reader& keywords(std::optional<std::vector<FormKey>>& v) { v = take_keywords(p_); return *this; }
  Reader& properties(std::optional<std::vector<ObjectProperty>>& v) { v = take_properties(p_); return *this; }
  Reader& model(std::optional<ModelBlock>& v) { v = take_model(p_); return *this; }
  Reader& destructible(std::optional<Destructible>& v) { v = take_destructible(p_); return *this; }

  Reader& opt_raw(std::string_view sig, std::optional<RawBytes>& v) { if (const auto* s = p_.take_if(sig)) v = p_.raw(*s); return *this; }
  Reader& opt_text(std::string_view sig, std::optional<std::string>& v) { if (const auto* s = p_.take_if(sig)) v = p_.text(*s); return *this; }
  Reader& opt_localized(std::string_view sig, std::optional<schema::LocalizedString>& v) { if (const auto* s = p_.take_if(sig)) v = p_.localized(*s); return *this; }
  Reader& opt_link(std::string_view sig, std::optional<FormKey>& v) { if (const auto* s = p_.take_if(sig)) v = p_.link(*s); return *this; }
  Reader& opt_loose_link(std::string_view sig, std::optional<LooseLink>& v) { if (const auto* s = p_.take_if(sig)) v = loose_link_at(p_, p_.sized(*s, 4), 0); return *this; }
  Reader& opt_u8(std::string_view sig, std::optional<std::uint8_t>& v) { if (const auto* s = p_.take_if(sig)) v = p_.u8(*s); return *this; }
  Reader& opt_u16(std::string_view sig, std::optional<std::uint16_t>& v) { if (const auto* s = p_.take_if(sig)) v = p_.u16(*s); return *this; }
  Reader& opt_i16(std::string_view sig, std::optional<std::int16_t>& v) { if (const auto* s = p_.take_if(sig)) v = p_.i16(*s); return *this; }
  Reader& opt_u32(std::string_view sig, std::optional<std::uint32_t>& v) { if (const auto* s = p_.take_if(sig)) v = p_.u32(*s); return *this; }
  Reader& opt_i32(std::string_view sig, std::optional<std::int32_t>& v) { if (const auto* s = p_.take_if(sig)) v = p_.i32(*s); return *this; }
  Reader& opt_f32(std::string_view sig, std::optional<float>& v) { if (const auto* s = p_.take_if(sig)) v = p_.f32(*s); return *this; }
  template <std::size_t N>
  Reader& opt_bytes(std::string_view sig, std::optional<std::array<std::uint8_t, N>>& v) {
    if (const auto* s = p_.take_if(sig)) { std::array<std::uint8_t, N> a{}; BinIn{p_, p_.sized(*s, N)}.bytes(a); v = a; }
    return *this;
  }
  Reader& opt_links(std::string_view sig, std::optional<std::vector<FormKey>>& v) {
    if (const auto* s = p_.take_if(sig)) {
      const auto data = p_.multiple(*s, 4);
      std::vector<FormKey> keys;
      for (std::size_t o = 0; o < data.size(); o += 4) keys.push_back(p_.link_at(data, o));
      v = std::move(keys);
    }
    return *this;
  }
  template <typename T, typename Fn>
  Reader& opt_bin(std::string_view sig, std::size_t size, std::optional<T>& v, Fn&& fn) {
    if (const auto* s = p_.take_if(sig)) { T val{}; BinIn in{p_, p_.sized(*s, size)}; fn(in, val); v = std::move(val); }
    return *this;
  }

  Reader& req_raw(std::string_view sig, RawBytes& v) { v = p_.raw(p_.require(sig)); return *this; }
  Reader& req_text(std::string_view sig, std::string& v) { v = p_.text(p_.require(sig)); return *this; }
  Reader& req_link(std::string_view sig, FormKey& v) { v = p_.link(p_.require(sig)); return *this; }
  Reader& req_u8(std::string_view sig, std::uint8_t& v) { v = p_.u8(p_.require(sig)); return *this; }
  Reader& req_u32(std::string_view sig, std::uint32_t& v) { v = p_.u32(p_.require(sig)); return *this; }
  template <std::size_t N>
  Reader& req_bytes(std::string_view sig, std::array<std::uint8_t, N>& v) { BinIn{p_, p_.sized(p_.require(sig), N)}.bytes(v); return *this; }
  template <typename T, typename Fn>
  Reader& req_bin(std::string_view sig, std::size_t size, T& v, Fn&& fn) { BinIn in{p_, p_.sized(p_.require(sig), size)}; fn(in, v); return *this; }

  Reader& many_raw(std::string_view sig, std::vector<RawBytes>& v) { while (p_.at(sig)) v.push_back(p_.raw(p_.take())); return *this; }
  Reader& many_link(std::string_view sig, std::vector<FormKey>& v) { while (p_.at(sig)) v.push_back(p_.link(p_.take())); return *this; }
  template <typename T, typename Fn>
  Reader& many_bin(std::string_view sig, std::size_t size, std::vector<T>& v, Fn&& fn) {
    while (p_.at(sig)) { T item{}; BinIn in{p_, p_.sized(p_.take(), size)}; fn(in, item); v.push_back(std::move(item)); }
    return *this;
  }

  template <typename T, typename ReadFn, typename WriteFn>
  Reader& custom(T& v, ReadFn&& read_fn, WriteFn&&) { read_fn(p_, v); return *this; }

private:
  Parser& p_;
};

class Writer {
public:
  explicit Writer(Builder& b) : b_(b) {}

  Writer& editor_id(const std::string& v) { b_.add_editor_id(v); return *this; }
  Writer& bounds(const std::optional<RecordBounds>& v) { put_bounds(b_, v); return *this; }
  Writer& keywords(const std::optional<std::vector<FormKey>>& v) { put_keywords(b_, v); return *this; }
  Writer& properties(const std::optional<std::vector<ObjectProperty>>& v) { put_properties(b_, v); return *this; }
  Writer& model(const std::optional<ModelBlock>& v) { put_model(b_, v); return *this; }
  Writer& destructible(const std::optional<Destructible>& v) { put_destructible(b_, v); return *this; }

  Writer& opt_raw(std::string_view sig, const std::optional<RawBytes>& v) { if (v) b_.add(sig, *v); return *this; }
  Writer& opt_text(std::string_view sig, const std::optional<std::string>& v) { if (v) b_.add_text(sig, *v); return *this; }
  Writer& opt_localized(std::string_view sig, const std::optional<schema::LocalizedString>& v) { b_.add_localized(sig, v); return *this; }
  Writer& opt_link(std::string_view sig, const std::optional<FormKey>& v) { if (v) b_.add_link(sig, *v); return *this; }
  Writer& opt_loose_link(std::string_view sig, const std::optional<LooseLink>& v) { if (v) b_.add_u32(sig, loose_link_id(b_, *v)); return *this; }
  Writer& opt_u8(std::string_view sig, const std::optional<std::uint8_t>& v) { if (v) b_.add_u8(sig, *v); return *this; }
  Writer& opt_u16(std::string_view sig, const std::optional<std::uint16_t>& v) { if (v) b_.add_u16(sig, *v); return *this; }
  Writer& opt_i16(std::string_view sig, const std::optional<std::int16_t>& v) { if (v) b_.add_i16(sig, *v); return *this; }
  Writer& opt_u32(std::string_view sig, const std::optional<std::uint32_t>& v) { if (v) b_.add_u32(sig, *v); return *this; }
  Writer& opt_i32(std::string_view sig, const std::optional<std::int32_t>& v) { if (v) b_.add_i32(sig, *v); return *this; }
  Writer& opt_f32(std::string_view sig, const std::optional<float>& v) { if (v) b_.add_f32(sig, *v); return *this; }
  template <std::size_t N>
  Writer& opt_bytes(std::string_view sig, const std::optional<std::array<std::uint8_t, N>>& v) {
    if (v) { BinOut out{b_}; out.bytes(*v); b_.add(sig, out.take()); }
    return *this;
  }
  Writer& opt_links(std::string_view sig, const std::optional<std::vector<FormKey>>& v) {
    if (v) { Out out; for (const auto& k : *v) out.u32(b_.id(k)); b_.add(sig, out.take()); }
    return *this;
  }
  template <typename T, typename Fn>
  Writer& opt_bin(std::string_view sig, std::size_t, const std::optional<T>& v, Fn&& fn) {
    if (v) { BinOut out{b_}; fn(out, *v); b_.add(sig, out.take()); }
    return *this;
  }

  Writer& req_raw(std::string_view sig, const RawBytes& v) { b_.add(sig, v); return *this; }
  Writer& req_text(std::string_view sig, const std::string& v) { b_.add_text(sig, v); return *this; }
  Writer& req_link(std::string_view sig, const FormKey& v) { b_.add_link(sig, v); return *this; }
  Writer& req_u8(std::string_view sig, std::uint8_t v) { b_.add_u8(sig, v); return *this; }
  Writer& req_u32(std::string_view sig, std::uint32_t v) { b_.add_u32(sig, v); return *this; }
  template <std::size_t N>
  Writer& req_bytes(std::string_view sig, const std::array<std::uint8_t, N>& v) { BinOut out{b_}; out.bytes(v); b_.add(sig, out.take()); return *this; }
  template <typename T, typename Fn>
  Writer& req_bin(std::string_view sig, std::size_t, const T& v, Fn&& fn) { BinOut out{b_}; fn(out, v); b_.add(sig, out.take()); return *this; }

  Writer& many_raw(std::string_view sig, const std::vector<RawBytes>& v) { for (const auto& item : v) b_.add(sig, item); return *this; }
  Writer& many_link(std::string_view sig, const std::vector<FormKey>& v) { for (const auto& item : v) b_.add_link(sig, item); return *this; }
  template <typename T, typename Fn>
  Writer& many_bin(std::string_view sig, std::size_t, const std::vector<T>& v, Fn&& fn) {
    for (const auto& item : v) { BinOut out{b_}; fn(out, item); b_.add(sig, out.take()); }
    return *this;
  }

  template <typename T, typename ReadFn, typename WriteFn>
  Writer& custom(const T& v, ReadFn&&, WriteFn&& write_fn) { write_fn(b_, v); return *this; }

private:
  Builder& b_;
};

template <typename T, typename Codec>
T decode_record(const Plugin& plugin, const FormKey& key, std::string_view expected, Codec&& codec) {
  Parser p{plugin, require_record(plugin, key), expected};
  T out{};
  Reader r{p};
  codec(r, out);
  p.finish();
  return out;
}

template <typename T, typename Codec>
std::vector<Subrecord> encode_record(const Plugin& plugin, const T& value, Codec&& codec) {
  Builder b{plugin};
  Writer w{b};
  codec(w, value);
  return b.take();
}

}  // namespace fo4::forms::tio

#include "ordered_record_io.hpp"

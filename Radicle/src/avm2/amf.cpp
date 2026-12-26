#include <fo4/avm2/value.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "interpreter_internal.hpp"
#include <deque>
#include <unordered_set>

namespace fo4::avm2 {

namespace {

constexpr std::size_t kMaxDepth = 64;
constexpr std::int64_t kIntMin = -268435456;
constexpr std::int64_t kIntMax = 268435455;

class Writer {
 public:
  void byte(std::uint8_t value) { bytes_.push_back(value); }
  void u29(std::uint32_t value) {
    value &= 0x1FFFFFFFu;
    if (value < 0x80u) {
      byte(static_cast<std::uint8_t>(value));
      return;
    }
    byte(static_cast<std::uint8_t>((value >> 22u) | 0x80u));
    byte(static_cast<std::uint8_t>(((value >> 15u) & 0x7Fu) | 0x80u));
    byte(static_cast<std::uint8_t>(((value >> 8u) & 0x7Fu) | 0x80u));
    byte(static_cast<std::uint8_t>(value & 0xFFu));
  }
  void double_bits(double value) {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    for (int shift = 56; shift >= 0; shift -= 8) {
      byte(static_cast<std::uint8_t>((bits >> static_cast<unsigned>(shift)) & 0xFFu));
    }
  }
  void string(std::string_view value) {
    u29(static_cast<std::uint32_t>(value.size() << 1u));
    for (const char character : value) {
      byte(static_cast<std::uint8_t>(character));
    }
  }
  std::vector<std::uint8_t>& bytes() noexcept { return bytes_; }

 private:
  std::vector<std::uint8_t> bytes_;
};

class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

  bool ok() const noexcept { return ok_; }
  void fail() noexcept { ok_ = false; }
  bool done() const noexcept { return position_ >= bytes_.size(); }

  std::uint8_t byte() {
    if (position_ >= bytes_.size()) {
      ok_ = false;
      return 0;
    }
    return bytes_[position_++];
  }
  std::uint32_t u29() {
    std::uint32_t value = 0;
    for (int index = 0; index < 3; ++index) {
      const std::uint8_t part = byte();
      if (!ok_) return 0;
      value = (value << 7u) | (part & 0x7Fu);
      if ((part & 0x80u) == 0) return value;
    }
    const std::uint8_t last = byte();
    if (!ok_) return 0;
    return (value << 8u) | last;
  }
  double double_bits() {
    std::uint64_t bits = 0;
    for (int index = 0; index < 8; ++index) {
      bits = (bits << 8u) | byte();
    }
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
  }
  std::string string() {
    const std::uint32_t header = u29();
    if (!ok_ || (header & 1u) != 0) {
      return {};
    }
    const std::size_t size = header >> 1u;
    if (size > bytes_.size() - position_) {
      ok_ = false;
      return {};
    }
    std::string text(reinterpret_cast<const char*>(bytes_.data() + position_), size);
    position_ += size;
    return text;
  }

 private:
  std::span<const std::uint8_t> bytes_;
  std::size_t position_{0};
  bool ok_{true};
};

Value decode_value(Reader& reader, std::size_t depth) {
  if (depth > kMaxDepth) {
    reader.fail();
    return Value::null();
  }
  const std::uint8_t marker = reader.byte();
  switch (marker) {
    case 0x00:
      return Value::undefined();
    case 0x01:
      return Value::null();
    case 0x02:
      return Value::boolean(false);
    case 0x03:
      return Value::boolean(true);
    case 0x04: {
      const std::uint32_t raw = reader.u29();
      const std::int32_t value = (raw & 0x10000000u) != 0
                                     ? static_cast<std::int32_t>(raw | 0xE0000000u)
                                     : static_cast<std::int32_t>(raw);
      return Value::int32(value);
    }
    case 0x05:
      return Value::number(reader.double_bits());
    case 0x06:
      return Value::string(reader.string());
    case 0x09: {
      const std::uint32_t header = reader.u29();
      if (!reader.ok()) return Value::null();
      if ((header & 1u) != 0) {
        const std::uint32_t associative = header >> 1u;
        if (associative != 0) {
          reader.fail();
          return Value::null();
        }
      }
      const std::uint32_t count = header & 1u ? reader.u29() : header >> 1u;
      auto array = std::make_shared<ArrayObject>();
      for (std::uint32_t index = 0; index < count && reader.ok(); ++index) {
        array->elements().push_back(decode_value(reader, depth + 1));
      }
      return Value::object(std::move(array));
    }
    case 0x0A: {
      const std::uint32_t header = reader.u29();
      if (!reader.ok() || (header & 1u) == 0) {
        return Value::null();
      }
      const std::uint32_t traits = reader.u29();
      if (!reader.ok() || traits != 0) {
        reader.fail();
        return Value::null();
      }
      auto object = std::make_shared<Object>(ObjectKind::Object);
      while (reader.ok()) {
        const std::string key = reader.string();
        if (!reader.ok() || key.empty()) break;
        Multiname multiname;
        multiname.name = key;
        multiname.namespaces.push_back(Namespace{});
        object->write_value(multiname, decode_value(reader, depth + 1));
      }
      return Value::object(std::move(object));
    }
    default:
      reader.fail();
      return Value::null();
  }
}

void encode_value(Writer& writer, const Value& value, std::size_t depth) {
  if (depth > kMaxDepth || value.is_undefined()) {
    writer.byte(0x00);
    return;
  }
  if (value.is_null()) {
    writer.byte(0x01);
    return;
  }
  if (value.is_boolean()) {
    writer.byte(value.as_boolean() ? 0x03 : 0x02);
    return;
  }
  if (value.is_int32() || value.is_uint32()) {
    const std::int64_t integer = value.is_int32() ? value.as_int32()
                                                  : static_cast<std::int64_t>(value.as_uint32());
    if (integer >= kIntMin && integer <= kIntMax) {
      writer.byte(0x04);
      writer.u29(static_cast<std::uint32_t>(integer) & 0x1FFFFFFFu);
      return;
    }
    writer.byte(0x05);
    writer.double_bits(static_cast<double>(integer));
    return;
  }
  if (value.is_number_like()) {
    writer.byte(0x05);
    writer.double_bits(value.as_number());
    return;
  }
  if (value.is_string()) {
    writer.byte(0x06);
    writer.string(value.as_string());
    return;
  }
  if (!value.is_object()) {
    writer.byte(0x01);
    return;
  }
  const Object& object = *value.as_object();
  if (object.kind() == ObjectKind::Array) {
    const auto& array = static_cast<const ArrayObject&>(object);
    writer.byte(0x09);
    writer.u29(static_cast<std::uint32_t>(array.elements().size() << 1u));
    for (const Value& element : array.elements()) {
      encode_value(writer, element, depth + 1);
    }
    return;
  }
  writer.byte(0x0A);
  writer.u29(1u);
  writer.u29(0u);
  std::vector<std::pair<std::string, Value>> entries;
  for (const auto& [key, property] : object.own_properties()) {
    if (property.kind != PropertyKind::Value) continue;
    entries.emplace_back(key.name, property.value);
  }
  std::sort(entries.begin(), entries.end(),
            [](const auto& left, const auto& right) { return left.first < right.first; });
  for (const auto& [name, property] : entries) {
    if (name.empty()) continue;
    writer.string(name);
    encode_value(writer, property, depth + 1);
  }
  writer.string(std::string_view{});
}

}  // namespace

std::vector<std::uint8_t> encode_amf3(const Value& value) {
  Writer writer;
  encode_value(writer, value, 0);
  return std::move(writer.bytes());
}

bool decode_amf3(std::span<const std::uint8_t> bytes, Value& out) {
  out = Value::undefined();
  if (bytes.empty()) return false;
  Reader reader(bytes);
  out = decode_value(reader, 0);
  return reader.ok() && reader.done();
}

bool shared_object_name_ok(std::string_view name) {
  if (name.empty() || name.size() > 255) return false;
  for (const char character : name) {
    if (character == '\0' || character == '/' || character == '\\') return false;
  }
  return true;
}

}  // namespace fo4::avm2

// --- Merged from object.cpp ---
namespace fo4::avm2 {

namespace {

const Trait* find_accessor_counterpart(const std::vector<Trait>& traits, const Trait& trait,
                                       bool getter) {
  const TraitKind wanted = getter ? TraitKind::Getter : TraitKind::Setter;
  for (const Trait& candidate : traits) {
    if (candidate.kind != wanted) {
      continue;
    }
    if (candidate.multiname.name == trait.multiname.name &&
        candidate.multiname.namespaces == trait.multiname.namespaces) {
      return &candidate;
    }
  }
  return nullptr;
}

}  // namespace

/* Requires a linked chain; a matching trait must fill result from class or instance traits. */
bool lookup_class_traits(Class* start, bool static_traits, const Multiname& multiname,
                         const std::vector<Value>* slots, PropertyLookup& result) {
  for (Class* klass = start; klass != nullptr; klass = klass->super) {
    const std::vector<Trait>& traits = static_traits ? klass->class_traits : klass->instance_traits;
    for (const Trait& trait : traits) {
      if (!trait_matches(trait, multiname)) {
        continue;
      }
      result.owner = klass;
      result.trait = &trait;
      if (trait.is_slot_like()) {
        result.kind = LookupKind::Slot;
        result.slot = trait.slot_id;
        if (slots != nullptr && trait.slot_id < slots->size()) {
          result.value = (*slots)[trait.slot_id];
        }
        return true;
      }
      if (trait.kind == TraitKind::Method) {
        result.kind = LookupKind::Method;
        return true;
      }
      if (trait.kind == TraitKind::Getter || trait.kind == TraitKind::Setter) {
        result.kind = LookupKind::Accessor;
        const Trait* getter = trait.kind == TraitKind::Getter
                                  ? &trait
                                  : find_accessor_counterpart(traits, trait, true);
        const Trait* setter = trait.kind == TraitKind::Setter
                                  ? &trait
                                  : find_accessor_counterpart(traits, trait, false);
        if (getter != nullptr) {
          result.getter = getter->function;
        }
        if (setter != nullptr) {
          result.setter = setter->function;
        }
        return true;
      }
      if (trait.kind == TraitKind::Class || trait.kind == TraitKind::Function) {
        result.kind = LookupKind::Slot;
        result.slot = trait.slot_id;
        if (trait.nested_class != nullptr) {
          result.value = Value::object(trait.nested_class);
        } else if (trait.function != nullptr) {
          result.value = Value::object(trait.function);
        }
        return true;
      }
    }
  }
  return false;
}

const char* object_kind_name(ObjectKind kind) noexcept {
  switch (kind) {
    case ObjectKind::Object:
      return "object";
    case ObjectKind::Function:
      return "function";
    case ObjectKind::Class:
      return "class";
    case ObjectKind::Array:
      return "array";
    case ObjectKind::Error:
      return "error";
    case ObjectKind::Namespace:
      return "namespace";
    case ObjectKind::Display:
      return "display";
    case ObjectKind::Event:
      return "event";
    case ObjectKind::ByteArray:
      return "bytearray";
    case ObjectKind::Xml:
      return "xml";
  }
  return "unknown";
}


Object::Object(ObjectKind kind) : kind_(kind) {}

void Object::set_primitive(Value value) {
  primitive_ = std::move(value);
  has_primitive_ = true;
}

void Object::set_prototype(std::shared_ptr<Object> prototype) {
  prototype_ = std::move(prototype);
}

void Object::resize_slots(std::size_t count) { slots_.resize(count); }

const Property* Object::find_own_property(const Key& key) const {
  const auto found = properties_.find(key);
  return found == properties_.end() ? nullptr : &found->second;
}

Property* Object::find_own_property(const Key& key) {
  const auto found = properties_.find(key);
  return found == properties_.end() ? nullptr : &found->second;
}

Property& Object::define_own_property(const Key& key) { return properties_[key]; }

bool Object::erase_own_property(const Key& key) { return properties_.erase(key) != 0; }

PropertyLookup Object::lookup(const Multiname& multiname) const {
  PropertyLookup result;
  for (const Object* current = this; current != nullptr; current = current->prototype_.get()) {
    for (const auto& [key, property] : current->properties_) {
      if (!key_matches(multiname, key)) {
        continue;
      }
      result.property = &property;
      if (property.kind == PropertyKind::Accessor) {
        result.kind = LookupKind::Accessor;
        result.getter = property.getter;
        result.setter = property.setter;
      } else {
        result.kind = LookupKind::Dynamic;
        result.value = property.value;
      }
      return result;
    }
    if (current->instance_class_ != nullptr) {
      if (lookup_class_traits(current->instance_class_, false, multiname, &current->slots_,
                              result)) {
        return result;
      }
    } else if (current->class_scope_ != nullptr) {
      if (lookup_class_traits(current->class_scope_, true, multiname, &current->slots_, result)) {
        return result;
      }
    }
  }
  return result;
}

bool Object::has_property(const Multiname& multiname) const { return lookup(multiname).found(); }

bool Object::read_value(const Multiname& multiname, Value& out) const {
  const PropertyLookup result = lookup(multiname);
  if (result.kind == LookupKind::Dynamic || result.kind == LookupKind::Slot) {
    out = result.value;
    return true;
  }
  return false;
}

bool Object::write_value(const Multiname& multiname, const Value& value) {
  for (Object* current = this; current != nullptr; current = current->prototype_.get()) {
    for (auto& [key, property] : current->properties_) {
      if (!key_matches(multiname, key)) {
        continue;
      }
      if (property.kind != PropertyKind::Value) {
        return false;
      }
      property.value = value;
      return true;
    }
  }
  const PropertyLookup result = lookup(multiname);
  if (result.kind == LookupKind::Slot) {
    if (result.trait != nullptr && result.trait->kind == TraitKind::Const) {
      return false;
    }
    if (result.slot < slots_.size()) {
      slots_[result.slot] = value;
      return true;
    }
    return false;
  }
  if (result.kind == LookupKind::Accessor || result.kind == LookupKind::Method) {
    return false;
  }
  if (!is_dynamic() || !multiname.has_fixed_name()) {
    return false;
  }
  Property& property = define_own_property(primary_key(multiname));
  property.kind = PropertyKind::Value;
  property.value = value;
  return true;
}

bool Object::delete_property(const Multiname& multiname) {
  const PropertyLookup result = lookup(multiname);
  if (result.kind == LookupKind::Dynamic && result.property != nullptr) {
    for (auto entry = properties_.begin(); entry != properties_.end(); ++entry) {
      if (&entry->second == result.property) {
        properties_.erase(entry);
        return true;
      }
    }
    return false;
  }
  if (result.kind == LookupKind::Missing) {
    return true;
  }
  return false;
}

FunctionObject::FunctionObject(std::string name, const abc::AbcFile* file,
                               std::uint32_t method_index)
    : Object(ObjectKind::Function), name_(std::move(name)), file_(file), method_index_(method_index) {
  set_dynamic(true);
}

const abc::AbcMethodBody* FunctionObject::body() const {
  if (file_ == nullptr || method_index_ == kNoMethod) {
    return nullptr;
  }
  return file_->body_for(method_index_);
}

const abc::AbcMethodInfo* FunctionObject::method_info() const {
  if (file_ == nullptr || method_index_ >= file_->methods.size()) {
    return nullptr;
  }
  return &file_->methods[method_index_];
}

std::uint32_t FunctionObject::param_count() const {
  const abc::AbcMethodInfo* info = method_info();
  return info == nullptr ? 0 : info->param_count;
}

std::string FunctionObject::return_type_name() const {
  const abc::AbcMethodInfo* info = method_info();
  if (info == nullptr || file_ == nullptr) {
    return {};
  }
  return file_->multiname_at(info->return_type);
}

ClassObject::ClassObject(Class* represented_class)
    : Object(ObjectKind::Class), represented_class_(represented_class) {
  set_dynamic(true);
  set_class_scope(represented_class);
}

ArrayObject::ArrayObject() : Object(ObjectKind::Array) { set_dynamic(true); }

ErrorObject::ErrorObject(std::string error_name, std::string message)
    : Object(ObjectKind::Error), error_name_(std::move(error_name)), message_(std::move(message)) {
  set_dynamic(true);
}

}  // namespace fo4::avm2

// --- Merged from class.cpp ---
namespace fo4::avm2 {

const char* trait_kind_name(TraitKind kind) noexcept {
  switch (kind) {
    case TraitKind::Slot:
      return "slot";
    case TraitKind::Method:
      return "method";
    case TraitKind::Getter:
      return "getter";
    case TraitKind::Setter:
      return "setter";
    case TraitKind::Class:
      return "class";
    case TraitKind::Function:
      return "function";
    case TraitKind::Const:
      return "const";
  }
  return "unknown";
}

bool trait_matches(const Trait& trait, const Multiname& access) noexcept {
  if (access.has_fixed_name() && trait.multiname.has_fixed_name() &&
      access.name != trait.multiname.name) {
    return false;
  }
  if (!access.has_fixed_namespace()) {
    return true;
  }
  if (trait.multiname.namespaces.empty()) {
    for (const Namespace& candidate : access.namespaces) {
      if (candidate == Namespace{}) {
        return true;
      }
    }
    return false;
  }
  for (const Namespace& candidate : access.namespaces) {
    for (const Namespace& declared : trait.multiname.namespaces) {
      if (candidate == declared) {
        return true;
      }
    }
  }
  return false;
}

const Trait* Class::find_own_instance_trait(const Multiname& multiname) const {
  for (const Trait& trait : instance_traits) {
    if (trait_matches(trait, multiname)) {
      return &trait;
    }
  }
  return nullptr;
}

const Trait* Class::find_own_class_trait(const Multiname& multiname) const {
  for (const Trait& trait : class_traits) {
    if (trait_matches(trait, multiname)) {
      return &trait;
    }
  }
  return nullptr;
}

const Trait* Class::resolve_instance_trait(const Multiname& multiname) const {
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    if (const Trait* trait = klass->find_own_instance_trait(multiname)) {
      return trait;
    }
  }
  return nullptr;
}

const Trait* Class::resolve_class_trait(const Multiname& multiname) const {
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    if (const Trait* trait = klass->find_own_class_trait(multiname)) {
      return trait;
    }
  }
  return nullptr;
}

const Trait* Class::resolve_dispatch_trait(std::uint32_t dispatch_id) const {
  if (dispatch_id == 0) {
    return nullptr;
  }
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    if (klass->external || klass->file == nullptr) {
      continue;
    }
    for (const Trait& trait : klass->instance_traits) {
      if (trait.kind == TraitKind::Method && trait.dispatch_id == dispatch_id) {
        return &trait;
      }
    }
  }
  return nullptr;
}

const Trait* Class::find_slot_trait(std::uint32_t slot_id) const {
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    for (const Trait& trait : klass->instance_traits) {
      if (trait.is_slot_like() && trait.slot_id == slot_id) {
        return &trait;
      }
    }
  }
  return nullptr;
}

std::size_t Class::compute_slot_count() const {
  std::size_t count = 0;
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    for (const Trait& trait : klass->instance_traits) {
      if (trait.is_slot_like()) {
        count = std::max<std::size_t>(count, static_cast<std::size_t>(trait.slot_id) + 1);
      }
    }
  }
  return count;
}

bool Class::is_subclass_of(const Class* other) const {
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    if (klass == other) {
      return true;
    }
  }
  return false;
}

bool Class::implements_interface(const Class* other) const {
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    std::deque<const Class*> pending(klass->interfaces.begin(), klass->interfaces.end());
    std::unordered_set<const Class*> seen;
    while (!pending.empty()) {
      const Class* candidate = pending.front();
      pending.pop_front();
      if (candidate == nullptr || !seen.insert(candidate).second) {
        continue;
      }
      if (candidate == other) {
        return true;
      }
      pending.insert(pending.end(), candidate->interfaces.begin(), candidate->interfaces.end());
      if (candidate->super != nullptr) {
        pending.push_back(candidate->super);
      }
    }
  }
  return false;
}

std::uint32_t Class::method_index_for(const Trait& trait) const { return trait.method_index; }

std::size_t Class::compute_class_slot_count() const {
  std::size_t count = 0;
  for (const Trait& trait : class_traits) {
    if (trait.is_slot_like()) {
      count = std::max<std::size_t>(count, static_cast<std::size_t>(trait.slot_id) + 1);
    }
  }
  return count;
}

void Class::apply_class_slot_defaults(Object& target) const {
  target.resize_slots(class_slot_count);
  for (const Trait& trait : class_traits) {
    if (trait.is_slot_like() && trait.has_default && trait.slot_id < class_slot_count) {
      target.slots()[trait.slot_id] = trait.default_value;
    }
  }
}

void Class::apply_slot_defaults(Object& instance) const {
  instance.resize_slots(slot_count);
  std::vector<const Class*> chain;
  for (const Class* klass = this; klass != nullptr; klass = klass->super) {
    chain.push_back(klass);
  }
  for (auto klass = chain.rbegin(); klass != chain.rend(); ++klass) {
    for (const Trait& trait : (*klass)->instance_traits) {
      if (trait.is_slot_like() && trait.has_default && trait.slot_id < slot_count) {
        instance.slots()[trait.slot_id] = trait.default_value;
      }
    }
  }
}

}  // namespace fo4::avm2

#include <fo4/avm1/avm1.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <variant>
#include <vector>
#include <cstdio>

namespace fo4::avm1 {

namespace {

using Bytes = std::vector<std::byte>;

constexpr std::size_t kFieldMax = 0xFFFFu;

struct Encoding {
  Bytes out;
  std::map<std::size_t, std::size_t> starts;
  std::vector<std::pair<std::size_t, std::size_t>> branches;
  std::size_t source_end{0};
  Avm1Status status{Avm1Status::Ok};
};

void note(Encoding& enc, Avm1Status status) {
  if (enc.status == Avm1Status::Ok) {
    enc.status = status;
  }
}

void put8(Bytes& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}

void put16(Bytes& out, std::uint16_t value) {
  put8(out, static_cast<std::uint8_t>(value & 0xFFu));
  put8(out, static_cast<std::uint8_t>(value >> 8));
}

void put32(Bytes& out, std::uint32_t value) {
  put16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  put16(out, static_cast<std::uint16_t>(value >> 16));
}

void patch16(Bytes& out, std::size_t at, std::uint16_t value) {
  out[at] = static_cast<std::byte>(value & 0xFFu);
  out[at + 1] = static_cast<std::byte>(value >> 8);
}

void put_string(Bytes& out, const std::string& text) {
  for (const char ch : text) {
    put8(out, static_cast<std::uint8_t>(ch));
  }
  put8(out, 0);
}

void write_value(Bytes& out, const Avm1Value& value) {
  put8(out, static_cast<std::uint8_t>(value.type));
  switch (value.type) {
    case Avm1ValueType::String:
      put_string(out, value.text);
      return;
    case Avm1ValueType::Float:
      put32(out, value.float_bits);
      return;
    case Avm1ValueType::Null:
    case Avm1ValueType::Undefined:
      return;
    case Avm1ValueType::Register:
    case Avm1ValueType::Constant8:
      put8(out, static_cast<std::uint8_t>(value.index));
      return;
    case Avm1ValueType::Boolean:
      put8(out, value.boolean ? 1 : 0);
      return;
    case Avm1ValueType::Double:
      put32(out, static_cast<std::uint32_t>(value.double_bits >> 32));
      put32(out, static_cast<std::uint32_t>(value.double_bits & 0xFFFFFFFFu));
      return;
    case Avm1ValueType::Integer:
      put32(out, static_cast<std::uint32_t>(value.integer));
      return;
    case Avm1ValueType::Constant16:
      put16(out, value.index);
      return;
  }
}

void write_payload(Bytes&, std::monostate) {}

void write_payload(Bytes& out, const Avm1Raw& value) {
  out.insert(out.end(), value.bytes.begin(), value.bytes.end());
}

void write_payload(Bytes& out, const Avm1Byte& value) {
  put8(out, value.value);
}

void write_payload(Bytes& out, const Avm1Frame& value) {
  put16(out, value.frame);
}

void write_payload(Bytes& out, const Avm1WaitForFrame& value) {
  put16(out, value.frame);
  put8(out, value.skip);
}

void write_payload(Bytes& out, const Avm1Text& value) {
  put_string(out, value.text);
}

void write_payload(Bytes& out, const Avm1GetUrl& value) {
  put_string(out, value.url);
  put_string(out, value.target);
}

void write_payload(Bytes& out, const Avm1GotoFrame2& value) {
  put8(out, value.flags);
  if (value.scene_bias) {
    put16(out, *value.scene_bias);
  }
}

void write_payload(Bytes& out, const Avm1ConstantPool& value) {
  put16(out, static_cast<std::uint16_t>(value.strings.size()));
  for (const std::string& text : value.strings) {
    put_string(out, text);
  }
}

void write_payload(Bytes& out, const Avm1Push& value) {
  for (const Avm1Value& item : value.values) {
    write_value(out, item);
  }
}

void write_payload(Bytes& out, const Avm1Branch& value) {
  put16(out, static_cast<std::uint16_t>(value.offset));
}

void write_payload(Bytes& out, const Avm1Function& value) {
  put_string(out, value.name);
  put16(out, static_cast<std::uint16_t>(value.parameters.size()));
  if (value.version2) {
    put8(out, value.register_count);
    put16(out, value.flags);
  }
  for (const Avm1Parameter& parameter : value.parameters) {
    if (value.version2) {
      put8(out, parameter.register_index);
    }
    put_string(out, parameter.name);
  }
  put16(out, value.body_size);
}

void write_payload(Bytes& out, const Avm1With& value) {
  put16(out, value.body_size);
}

void write_payload(Bytes& out, const Avm1Try& value) {
  put8(out, value.flags);
  put16(out, value.try_size);
  put16(out, value.catch_size);
  put16(out, value.finally_size);
  if ((value.flags & 4) != 0) {
    put8(out, value.catch_register);
  } else {
    put_string(out, value.catch_name);
  }
}

std::size_t write_range(Encoding& enc, const std::vector<Avm1Action>& actions, std::size_t index,
                        std::size_t end);

std::size_t write_body(Encoding& enc, const std::vector<Avm1Action>& actions, std::size_t first,
                       std::size_t end, std::size_t size_at, std::size_t records) {
  if (records > end - first) {
    note(enc, Avm1Status::BodyRecordsPastEnd);
  }
  const std::size_t body_end = std::min(end, first + records);
  const std::size_t body_start = enc.out.size();
  write_range(enc, actions, first, body_end);
  const std::size_t size = enc.out.size() - body_start;
  if (size > kFieldMax) {
    note(enc, Avm1Status::SizeTooLarge);
  }
  patch16(enc.out, size_at, static_cast<std::uint16_t>(size));
  return body_end;
}

std::size_t write_record(Encoding& enc, const std::vector<Avm1Action>& actions, std::size_t index,
                         std::size_t end) {
  const Avm1Action& action = actions[index];
  const std::size_t start = enc.out.size();
  if (action.offset != kNewRecordOffset) {
    enc.starts.emplace(action.offset, start);
    enc.source_end = std::max(enc.source_end, action.offset + action.length);
  }
  put8(enc.out, action.code);
  if (action.code < 0x80) {
    return index + 1;
  }
  put16(enc.out, 0);
  const std::size_t payload = enc.out.size();
  std::visit([&enc](const auto& value) { write_payload(enc.out, value); }, action.payload);
  const std::size_t length = enc.out.size() - payload;
  if (length > kFieldMax) {
    note(enc, Avm1Status::SizeTooLarge);
  }
  patch16(enc.out, start + 1, static_cast<std::uint16_t>(length));
  if (const auto* branch = std::get_if<Avm1Branch>(&action.payload)) {
    enc.branches.emplace_back(payload, branch->target);
  }
  const std::size_t next = index + 1;
  if (std::holds_alternative<Avm1Function>(action.payload) ||
      std::holds_alternative<Avm1With>(action.payload)) {
    return write_body(enc, actions, next, end, enc.out.size() - 2, action.body_records[0]);
  }
  const auto* try_block = std::get_if<Avm1Try>(&action.payload);
  if (try_block == nullptr) {
    return next;
  }
  std::size_t body = 0;
  std::size_t cursor =
      write_body(enc, actions, next, end, payload + 1, action.body_records[body++]);
  if ((try_block->flags & 1) != 0) {
    cursor = write_body(enc, actions, cursor, end, payload + 3, action.body_records[body++]);
  }
  if ((try_block->flags & 2) != 0) {
    cursor = write_body(enc, actions, cursor, end, payload + 5, action.body_records[body++]);
  }
  return cursor;
}

std::size_t write_range(Encoding& enc, const std::vector<Avm1Action>& actions, std::size_t index,
                        std::size_t end) {
  while (index < end) {
    index = write_record(enc, actions, index, end);
  }
  return index;
}

Encoding layout(const Avm1Stream& stream) {
  Encoding enc;
  write_range(enc, stream.actions, 0, stream.actions.size());
  enc.out.insert(enc.out.end(), stream.trailing.begin(), stream.trailing.end());
  const std::size_t stream_end = enc.out.size();
  const std::size_t original_end = stream.original_end != kNewRecordOffset
                                       ? stream.original_end
                                       : enc.source_end + stream.trailing.size();
  for (const auto& [at, target] : enc.branches) {
    const auto found = enc.starts.lower_bound(target);
    const std::size_t dest = found == enc.starts.end() ? stream_end : found->second;
    const auto delta = static_cast<std::ptrdiff_t>(dest) - static_cast<std::ptrdiff_t>(at + 2);
    const auto narrow = static_cast<std::int16_t>(delta);
    if (narrow != delta) {
      note(enc, Avm1Status::BranchDeltaOutOfRange);
    }
    if (enc.starts.count(target) == 0 && target != original_end) {
      note(enc, Avm1Status::BranchUnresolved);
    }
    patch16(enc.out, at, static_cast<std::uint16_t>(narrow));
  }
  return enc;
}

}  // namespace

std::vector<std::byte> encode_actions(const Avm1Stream& stream) {
  return layout(stream).out;
}

std::vector<std::byte> encode_actions_checked(const Avm1Stream& stream, Avm1Status& status) {
  Encoding enc = layout(stream);
  status = stream.status != Avm1Status::Ok ? stream.status : enc.status;
  if (status != Avm1Status::Ok) {
    return {};
  }
  return std::move(enc.out);
}

Avm1Status validate_actions(const Avm1Stream& stream) {
  return stream.status != Avm1Status::Ok ? stream.status : layout(stream).status;
}

}  // namespace fo4::avm1


// --- merged from disassembly.cpp ---
namespace fo4::avm1 {

namespace {

std::string hex(std::uint64_t value, int digits) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%0*llX", digits, static_cast<unsigned long long>(value));
  return buffer;
}

std::string quote(const std::string& text) {
  std::string out = "\"";
  for (const char ch : text) {
    const auto byte = static_cast<unsigned char>(ch);
    if (ch == '"' || ch == '\\') {
      out += '\\';
      out += ch;
    } else if (byte < 0x20 || byte == 0x7F) {
      out += "\\x" + hex(byte, 2);
    } else {
      out += ch;
    }
  }
  return out + "\"";
}

std::string describe_value(const Avm1Value& value) {
  switch (value.type) {
    case Avm1ValueType::String:
      return quote(value.text);
    case Avm1ValueType::Float:
      return "float 0x" + hex(value.float_bits, 8);
    case Avm1ValueType::Null:
      return "null";
    case Avm1ValueType::Undefined:
      return "undefined";
    case Avm1ValueType::Register:
      return "register " + std::to_string(value.index);
    case Avm1ValueType::Boolean:
      return value.boolean ? "true" : "false";
    case Avm1ValueType::Double:
      return "double 0x" + hex(value.double_bits, 16);
    case Avm1ValueType::Integer:
      return "int " + std::to_string(value.integer);
    case Avm1ValueType::Constant8:
      return "const8 " + std::to_string(value.index);
    case Avm1ValueType::Constant16:
      return "const16 " + std::to_string(value.index);
  }
  return "?";
}

void describe_payload(std::string&, std::monostate) {}

void describe_payload(std::string& text, const Avm1Raw& value) {
  text += " " + std::to_string(value.bytes.size()) + " raw bytes";
}

void describe_payload(std::string& text, const Avm1Byte& value) {
  text += " " + std::to_string(value.value);
}

void describe_payload(std::string& text, const Avm1Frame& value) {
  text += " " + std::to_string(value.frame);
}

void describe_payload(std::string& text, const Avm1WaitForFrame& value) {
  text += " " + std::to_string(value.frame) + " skip " + std::to_string(value.skip);
}

void describe_payload(std::string& text, const Avm1Text& value) {
  text += " " + quote(value.text);
}

void describe_payload(std::string& text, const Avm1GetUrl& value) {
  text += " " + quote(value.url) + " " + quote(value.target);
}

void describe_payload(std::string& text, const Avm1GotoFrame2& value) {
  text += " flags " + std::to_string(value.flags);
  if (value.scene_bias) {
    text += " bias " + std::to_string(*value.scene_bias);
  }
}

void describe_payload(std::string& text, const Avm1ConstantPool& value) {
  for (const std::string& item : value.strings) {
    text += " " + quote(item);
  }
}

void describe_payload(std::string& text, const Avm1Push& value) {
  for (std::size_t index = 0; index < value.values.size(); ++index) {
    text += index == 0 ? " " : ", ";
    text += describe_value(value.values[index]);
  }
}

void describe_payload(std::string& text, const Avm1Branch& value) {
  text += " -> " + hex(value.target, 4);
}

void describe_payload(std::string& text, const Avm1Function& value) {
  text += " " + quote(value.name) + "(";
  for (std::size_t index = 0; index < value.parameters.size(); ++index) {
    text += index == 0 ? "" : ", ";
    text += value.parameters[index].name;
  }
  text += ")";
  if (value.version2) {
    text += " registers " + std::to_string(value.register_count) + " flags " +
            std::to_string(value.flags);
  }
  text += " body " + std::to_string(value.body_size);
}

void describe_payload(std::string& text, const Avm1With& value) {
  text += " body " + std::to_string(value.body_size);
}

void describe_payload(std::string& text, const Avm1Try& value) {
  text += " try " + std::to_string(value.try_size) + " catch " + std::to_string(value.catch_size) +
          " finally " + std::to_string(value.finally_size);
  if ((value.flags & 4) != 0) {
    text += " catch register " + std::to_string(value.catch_register);
  } else {
    text += " catch " + quote(value.catch_name);
  }
}

std::string describe_action(const Avm1Action& action) {
  const char* name = action_mnemonic(action.code);
  std::string text = hex(action.offset, 4) + "  ";
  text += name == nullptr ? "unknown 0x" + hex(action.code, 2) : std::string(name);
  std::visit([&text](const auto& payload) { describe_payload(text, payload); }, action.payload);
  text += "\n";
  return text;
}

}  // namespace

std::string disassemble_actions(const Avm1Stream& stream) {
  std::string text;
  for (const Avm1Action& action : stream.actions) {
    text += describe_action(action);
  }
  if (!stream.trailing.empty()) {
    text += "trailing " + std::to_string(stream.trailing.size()) + " bytes\n";
  }
  return text;
}

}  // namespace fo4::avm1


// --- merged from edit.cpp ---
namespace fo4::avm1 {

namespace {

std::size_t body_count(const Avm1Action& action) {
  if (std::holds_alternative<Avm1Function>(action.payload) ||
      std::holds_alternative<Avm1With>(action.payload)) {
    return 1;
  }
  const auto* try_block = std::get_if<Avm1Try>(&action.payload);
  if (try_block == nullptr) {
    return 0;
  }
  std::size_t count = 1;
  if ((try_block->flags & 1) != 0) {
    ++count;
  }
  if ((try_block->flags & 2) != 0) {
    ++count;
  }
  return count;
}

std::size_t record_span(const Avm1Action& action) {
  std::size_t total = 1;
  for (std::size_t slot = 0; slot < body_count(action); ++slot) {
    total += action.body_records[slot];
  }
  return total;
}

std::size_t body_start(const std::vector<Avm1Action>& actions, std::size_t container,
                       std::size_t slot) {
  std::size_t first = container + 1;
  for (std::size_t earlier = 0; earlier < slot; ++earlier) {
    first += actions[container].body_records[earlier];
  }
  return first;
}

void resize_enclosing(std::vector<Avm1Action>& actions, std::size_t from, std::size_t index,
                      std::size_t records, bool grow) {
  for (std::size_t owner = from; owner < index; ++owner) {
    std::size_t first = owner + 1;
    for (std::size_t slot = 0; slot < body_count(actions[owner]); ++slot) {
      const std::size_t count = actions[owner].body_records[slot];
      if (first <= index && index < first + count) {
        actions[owner].body_records[slot] =
            grow ? count + records : count - std::min(count, records);
      }
      first += count;
    }
  }
}

}  // namespace

bool insert_action(std::vector<Avm1Action>& actions, std::size_t index, Avm1Action action) {
  if (index > actions.size()) {
    return false;
  }
  resize_enclosing(actions, 0, index, 1, true);
  actions.insert(actions.begin() + static_cast<std::ptrdiff_t>(index), std::move(action));
  return true;
}

bool insert_action_into_body(std::vector<Avm1Action>& actions, std::size_t container_index,
                             std::size_t slot, std::size_t index, Avm1Action action) {
  if (container_index >= actions.size() || slot >= body_count(actions[container_index]) ||
      index > actions.size()) {
    return false;
  }
  const std::size_t first = body_start(actions, container_index, slot);
  const std::size_t count = actions[container_index].body_records[slot];
  if (index < first || index > first + count) {
    return false;
  }
  resize_enclosing(actions, 0, container_index, 1, true);
  actions[container_index].body_records[slot] += 1;
  resize_enclosing(actions, container_index + 1, index, 1, true);
  actions.insert(actions.begin() + static_cast<std::ptrdiff_t>(index), std::move(action));
  return true;
}

bool erase_action(std::vector<Avm1Action>& actions, std::size_t index) {
  if (index >= actions.size()) {
    return false;
  }
  const std::size_t count = std::min(record_span(actions[index]), actions.size() - index);
  resize_enclosing(actions, 0, index, count, false);
  const auto first = actions.begin() + static_cast<std::ptrdiff_t>(index);
  actions.erase(first, first + static_cast<std::ptrdiff_t>(count));
  return true;
}

}  // namespace fo4::avm1


// --- merged from opcodes.cpp ---
namespace fo4::avm1 {

namespace {

struct ActionName {
  std::uint8_t code;
  const char* name;
};

constexpr ActionName kNames[] = {
    {0x00, "End"},          {0x04, "NextFrame"},     {0x05, "PreviousFrame"},
    {0x06, "Play"},         {0x07, "Stop"},          {0x08, "ToggleQuality"},
    {0x09, "StopSounds"},   {0x0A, "Add"},           {0x0B, "Subtract"},
    {0x0C, "Multiply"},     {0x0D, "Divide"},        {0x0E, "Equals"},
    {0x0F, "Less"},         {0x10, "And"},           {0x11, "Or"},
    {0x12, "Not"},          {0x13, "StringEquals"},  {0x14, "StringLength"},
    {0x15, "StringExtract"}, {0x17, "Pop"},          {0x18, "ToInteger"},
    {0x1C, "GetVariable"},  {0x1D, "SetVariable"},   {0x20, "SetTarget2"},
    {0x21, "StringAdd"},    {0x22, "GetProperty"},   {0x23, "SetProperty"},
    {0x24, "CloneSprite"},  {0x25, "RemoveSprite"},  {0x26, "Trace"},
    {0x27, "StartDrag"},    {0x28, "EndDrag"},       {0x29, "StringLess"},
    {0x2A, "Throw"},        {0x2B, "CastOp"},        {0x2C, "ImplementsOp"},
    {0x30, "RandomNumber"}, {0x31, "MBStringLength"}, {0x32, "CharToAscii"},
    {0x33, "AsciiToChar"},  {0x34, "GetTime"},       {0x35, "MBStringExtract"},
    {0x36, "MBCharToAscii"}, {0x37, "MBAsciiToChar"}, {0x3A, "Delete"},
    {0x3B, "Delete2"},      {0x3C, "DefineLocal"},   {0x3D, "CallFunction"},
    {0x3E, "Return"},       {0x3F, "Modulo"},        {0x40, "NewObject"},
    {0x41, "DefineLocal2"}, {0x42, "InitArray"},     {0x43, "InitObject"},
    {0x44, "TypeOf"},       {0x45, "TargetPath"},    {0x46, "Enumerate"},
    {0x47, "Add2"},         {0x48, "Less2"},         {0x49, "Equals2"},
    {0x4A, "ToNumber"},     {0x4B, "ToString"},      {0x4C, "PushDuplicate"},
    {0x4D, "StackSwap"},    {0x4E, "GetMember"},     {0x4F, "SetMember"},
    {0x50, "Increment"},    {0x51, "Decrement"},     {0x52, "CallMethod"},
    {0x53, "NewMethod"},    {0x54, "InstanceOf"},    {0x55, "Enumerate2"},
    {0x60, "BitAnd"},       {0x61, "BitOr"},         {0x62, "BitXor"},
    {0x63, "ShiftLeft"},    {0x64, "ShiftRight"},    {0x65, "ShiftUnsigned"},
    {0x66, "StrictEquals"}, {0x67, "Greater"},       {0x68, "StringGreater"},
    {0x69, "Extends"},      {0x81, "GotoFrame"},     {0x83, "GetURL"},
    {0x87, "StoreRegister"}, {0x88, "ConstantPool"}, {0x89, "StrictMode"},
    {0x8A, "WaitForFrame"}, {0x8B, "SetTarget"},     {0x8C, "GoToLabel"},
    {0x8D, "WaitForFrame2"}, {0x8E, "DefineFunction2"}, {0x8F, "Try"},
    {0x94, "With"},         {0x96, "Push"},          {0x99, "Jump"},
    {0x9A, "GetURL2"},      {0x9B, "DefineFunction"}, {0x9D, "If"},
    {0x9E, "Call"},         {0x9F, "GotoFrame2"},
};

}

const char* action_mnemonic(std::uint8_t code) noexcept {
  for (const ActionName& entry : kNames) {
    if (entry.code == code) {
      return entry.name;
    }
  }
  return nullptr;
}

}  // namespace fo4::avm1


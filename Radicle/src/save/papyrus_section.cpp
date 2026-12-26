#include "fo4/save/papyrus_section.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/text/encoding.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::save {

namespace {

std::string read_wstring(binary::Cursor& in) {
  const auto length = in.read_u16();
  const auto bytes = in.read_bytes(length);
  return text::windows1252_to_utf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

std::uint32_t read_string_index(binary::Cursor& in, std::uint16_t header_version) {
  if (header_version == 1U) {
    return in.read_u16();
  }
  return in.read_u32();
}

std::string resolve_string(const std::vector<std::string>& table, std::uint32_t index, std::size_t offset) {
  if (index >= table.size()) {
    throw parse_error(offset, "Papyrus string table index out of range: " + std::to_string(index));
  }
  return table[index];
}

void write_u8(std::vector<std::byte>& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}

void write_u16(std::vector<std::byte>& out, std::uint16_t value) {
  write_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
  write_u8(out, static_cast<std::uint8_t>((value >> 8) & 0xFFU));
}

void write_u32(std::vector<std::byte>& out, std::uint32_t value) {
  write_u16(out, static_cast<std::uint16_t>(value & 0xFFFFU));
  write_u16(out, static_cast<std::uint16_t>((value >> 16) & 0xFFFFU));
}

void write_string_index(std::vector<std::byte>& out,
                        std::uint16_t header_version,
                        std::uint32_t index,
                        std::size_t table_size,
                        const char* field_name) {
  if (index >= table_size) {
    throw parse_error(out.size(), std::string("Papyrus ") + field_name + " string index out of range");
  }
  if (header_version == 1U) {
    if (index > 0xFFFFU) {
      throw parse_error(out.size(), std::string("Papyrus ") + field_name + " index exceeds v1 uint16 limit");
    }
    write_u16(out, static_cast<std::uint16_t>(index));
  } else {
    write_u32(out, index);
  }
}

void write_wstring(std::vector<std::byte>& out, const std::string& utf8_text) {
  const auto encoded = text::utf8_to_windows1252(utf8_text);
  const std::string& raw = encoded.has_value() ? *encoded : utf8_text;
  if (raw.size() > 0xFFFFU) {
    throw parse_error(out.size(), "Papyrus wstring exceeds uint16 length limit");
  }
  write_u16(out, static_cast<std::uint16_t>(raw.size()));
  for (const char ch : raw) {
    write_u8(out, static_cast<std::uint8_t>(static_cast<unsigned char>(ch)));
  }
}

std::uint32_t checked_id(std::uint64_t id) {
  if (id > 0xFFFFFFFFULL) {
    throw parse_error(0, "Papyrus identifier exceeds the 32-bit form of section versions 1 and 2");
  }
  return static_cast<std::uint32_t>(id);
}

void read_string_header(binary::Cursor& in, const std::vector<std::string>& table, std::uint32_t& index,
                        std::string& text) {
  const auto offset = in.absolute_offset();
  index = in.read_u32();
  text = resolve_string(table, index, offset);
}

void read_v3_scripts_and_structs(binary::Cursor& in, PapyrusSection& out) {
  const std::uint32_t script_count = in.read_u32();
  const std::uint32_t struct_count = in.read_u32();
  if (static_cast<std::uint64_t>(script_count) * 12U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus script count exceeds remaining section size");
  }
  out.scripts.reserve(script_count);
  for (std::uint32_t i = 0; i < script_count; ++i) {
    PapyrusScriptDefHeader def;
    read_string_header(in, out.strings, def.name_index, def.name);
    read_string_header(in, out.strings, def.type_index, def.type);
    def.member_count = in.read_u32();
    if (static_cast<std::uint64_t>(def.member_count) * 8U > in.remaining()) {
      throw parse_error(in.absolute_offset(), "Papyrus script member count exceeds remaining section size");
    }
    def.members.reserve(def.member_count);
    for (std::uint32_t m = 0; m < def.member_count; ++m) {
      PapyrusScriptMember member;
      read_string_header(in, out.strings, member.name_index, member.name);
      read_string_header(in, out.strings, member.type_index, member.type);
      def.members.push_back(std::move(member));
    }
    out.scripts.push_back(std::move(def));
  }

  if (static_cast<std::uint64_t>(struct_count) * 8U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus struct count exceeds remaining section size");
  }
  for (std::uint32_t i = 0; i < struct_count; ++i) {
    const auto name_offset = in.absolute_offset();
    (void)resolve_string(out.strings, in.read_u32(), name_offset);
    const std::uint32_t member_count = in.read_u32();
    if (static_cast<std::uint64_t>(member_count) * 8U > in.remaining()) {
      throw parse_error(in.absolute_offset(), "Papyrus struct member count exceeds remaining section size");
    }
    in.read_bytes(static_cast<std::size_t>(member_count) * 8U);
  }
}

void read_v3_instances(binary::Cursor& in, PapyrusSection& out) {
  if (in.at_end()) {
    throw parse_error(in.absolute_offset(), "Papyrus section version 3 ends before the instance table");
  }
  out.has_instances_table = true;
  const std::uint32_t instance_count = in.read_u32();
  if (static_cast<std::uint64_t>(instance_count) * 20U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus instance count exceeds remaining section size");
  }
  out.instances.reserve(instance_count);
  for (std::uint32_t i = 0; i < instance_count; ++i) {
    PapyrusScriptInstanceHeader inst;
    inst.id = in.read_u64();
    read_string_header(in, out.strings, inst.script_name_index, inst.script_name);
    inst.unknown_flags = in.read_u16();
    inst.unknown_flag_bits = in.read_u16();
    inst.ref_id[0] = in.read_u8();
    inst.ref_id[1] = in.read_u8();
    inst.ref_id[2] = in.read_u8();
    inst.used = in.read_u8();
    if ((inst.unknown_flags & 0x03U) == 0x03U) {
      (void)in.read_u8();
    }
    out.instances.push_back(std::move(inst));
  }
}

void read_v3_references_and_structs(binary::Cursor& in, PapyrusSection& out) {
  if (in.at_end()) {
    throw parse_error(in.absolute_offset(), "Papyrus section version 3 ends before the reference table");
  }
  out.has_extended_tables = true;
  const std::uint32_t reference_count = in.read_u32();
  if (static_cast<std::uint64_t>(reference_count) * 12U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus reference count exceeds remaining section size");
  }
  out.references.reserve(reference_count);
  for (std::uint32_t i = 0; i < reference_count; ++i) {
    PapyrusReference ref;
    ref.id = in.read_u64();
    read_string_header(in, out.strings, ref.type_name_index, ref.type_name);
    out.references.push_back(std::move(ref));
  }

  const std::uint32_t struct_instance_count = in.read_u32();
  if (static_cast<std::uint64_t>(struct_instance_count) * 12U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus struct instance count exceeds remaining section size");
  }
  in.read_bytes(static_cast<std::size_t>(struct_instance_count) * 12U);
}

void read_v3_arrays_and_threads(binary::Cursor& in, PapyrusSection& out) {
  const std::uint32_t array_count = in.read_u32();
  if (static_cast<std::uint64_t>(array_count) * 13U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus array count exceeds remaining section size");
  }
  out.arrays.reserve(array_count);
  for (std::uint32_t i = 0; i < array_count; ++i) {
    PapyrusArrayInfo arr;
    arr.id = in.read_u64();
    arr.element_type = in.read_u8();
    if (arr.has_ref_type()) {
      read_string_header(in, out.strings, arr.ref_type_index, arr.ref_type_name);
    }
    arr.length = in.read_u32();
    out.arrays.push_back(std::move(arr));
  }

  out.next_runtime_id = in.read_u32();

  const std::uint32_t thread_count = in.read_u32();
  if (static_cast<std::uint64_t>(thread_count) * 5U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus active thread count exceeds remaining section size");
  }
  out.active_threads.reserve(thread_count);
  for (std::uint32_t i = 0; i < thread_count; ++i) {
    PapyrusActiveThread thread;
    thread.thread_id = in.read_u32();
    thread.stack_flags = in.read_u8();
    out.active_threads.push_back(std::move(thread));
  }

  if (!in.at_end()) {
    const auto rest = in.read_bytes(in.remaining());
    out.trailing_data.assign(rest.begin(), rest.end());
  }
}

void read_v3_tables(binary::Cursor& in, PapyrusSection& out) {
  read_v3_scripts_and_structs(in, out);
  read_v3_instances(in, out);
  read_v3_references_and_structs(in, out);
  read_v3_arrays_and_threads(in, out);
}

void read_legacy_scripts(binary::Cursor& in, std::size_t index_bytes, PapyrusSection& out) {
  const std::uint32_t script_count = in.read_u32();
  const std::size_t min_script_entry = index_bytes * 2U + 4U;
  if (static_cast<std::uint64_t>(script_count) * min_script_entry > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus script count exceeds remaining section size");
  }
  out.scripts.reserve(script_count);
  for (std::uint32_t i = 0; i < script_count; ++i) {
    PapyrusScriptDefHeader def;
    const auto name_offset = in.absolute_offset();
    def.name_index = read_string_index(in, out.header_version);
    def.name = resolve_string(out.strings, def.name_index, name_offset);

    const auto type_offset = in.absolute_offset();
    def.type_index = read_string_index(in, out.header_version);
    def.type = resolve_string(out.strings, def.type_index, type_offset);

    def.member_count = in.read_u32();
    const std::uint64_t member_bytes = static_cast<std::uint64_t>(def.member_count) * (index_bytes * 2U);
    if (member_bytes > in.remaining()) {
      throw parse_error(in.absolute_offset(), "Papyrus script member count exceeds remaining section size");
    }
    def.members.reserve(def.member_count);
    for (std::uint32_t m = 0; m < def.member_count; ++m) {
      PapyrusScriptMember member;
      const auto m_name_offset = in.absolute_offset();
      member.name_index = read_string_index(in, out.header_version);
      member.name = resolve_string(out.strings, member.name_index, m_name_offset);

      const auto m_type_offset = in.absolute_offset();
      member.type_index = read_string_index(in, out.header_version);
      member.type = resolve_string(out.strings, member.type_index, m_type_offset);
      def.members.push_back(std::move(member));
    }
    out.scripts.push_back(std::move(def));
  }
}

void read_legacy_instances(binary::Cursor& in, std::size_t index_bytes, PapyrusSection& out) {
  out.has_instances_table = true;
  const std::uint32_t instance_count = in.read_u32();
  const std::size_t min_instance_entry = 4U + index_bytes + 2U + 2U + 3U + 1U;
  if (static_cast<std::uint64_t>(instance_count) * min_instance_entry > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus instance count exceeds remaining section size");
  }
  out.instances.reserve(instance_count);
  for (std::uint32_t i = 0; i < instance_count; ++i) {
    PapyrusScriptInstanceHeader inst;
    inst.id = in.read_u32();
    const auto name_offset = in.absolute_offset();
    inst.script_name_index = read_string_index(in, out.header_version);
    inst.script_name = resolve_string(out.strings, inst.script_name_index, name_offset);
    inst.unknown_flags = in.read_u16();
    inst.unknown_flag_bits = in.read_u16();
    inst.ref_id[0] = in.read_u8();
    inst.ref_id[1] = in.read_u8();
    inst.ref_id[2] = in.read_u8();
    inst.used = in.read_u8();
    out.instances.push_back(std::move(inst));
  }
}

void read_legacy_references_and_arrays(binary::Cursor& in, std::size_t index_bytes, PapyrusSection& out) {
  out.has_extended_tables = true;
  const std::uint32_t ref_count = in.read_u32();
  const std::size_t min_ref_entry = 4U + index_bytes + 2U + 2U + 3U + 1U;
  if (static_cast<std::uint64_t>(ref_count) * min_ref_entry > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus reference count exceeds remaining section size");
  }
  out.references.reserve(ref_count);
  for (std::uint32_t i = 0; i < ref_count; ++i) {
    PapyrusReference ref;
    ref.id = in.read_u32();
    const auto type_offset = in.absolute_offset();
    ref.type_name_index = read_string_index(in, out.header_version);
    ref.type_name = resolve_string(out.strings, ref.type_name_index, type_offset);
    ref.unknown_flags = in.read_u16();
    ref.unknown_flag_bits = in.read_u16();
    ref.ref_id[0] = in.read_u8();
    ref.ref_id[1] = in.read_u8();
    ref.ref_id[2] = in.read_u8();
    ref.used = in.read_u8();
    out.references.push_back(std::move(ref));
  }

  const std::uint32_t array_count = in.read_u32();
  const std::size_t min_array_entry = 4U + 1U + 4U;
  if (static_cast<std::uint64_t>(array_count) * min_array_entry > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus array count exceeds remaining section size");
  }
  out.arrays.reserve(array_count);
  for (std::uint32_t i = 0; i < array_count; ++i) {
    PapyrusArrayInfo arr;
    arr.id = in.read_u32();
    arr.element_type = in.read_u8();
    if (arr.has_ref_type()) {
      const auto type_offset = in.absolute_offset();
      arr.ref_type_index = read_string_index(in, out.header_version);
      arr.ref_type_name = resolve_string(out.strings, arr.ref_type_index, type_offset);
    }
    arr.length = in.read_u32();
    out.arrays.push_back(std::move(arr));
  }
}

void read_legacy_threads(binary::Cursor& in, std::size_t index_bytes, PapyrusSection& out) {
  out.next_runtime_id = in.read_u32();

  const std::uint32_t thread_count = in.read_u32();
  const std::size_t min_thread_entry = 4U + 1U;
  if (static_cast<std::uint64_t>(thread_count) * min_thread_entry > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus active thread count exceeds remaining section size");
  }
  out.active_threads.reserve(thread_count);
  const std::size_t min_frame_size = 4U + 1U + 1U + index_bytes * 3U + 4U + 4U;
  for (std::uint32_t i = 0; i < thread_count; ++i) {
    PapyrusActiveThread thread;
    thread.thread_id = in.read_u32();
    thread.has_stack = in.read_u8();
    if (thread.has_stack != 0U) {
      thread.stack_flags = in.read_u8();
      const std::uint32_t frame_count = in.read_u32();
      if (static_cast<std::uint64_t>(frame_count) * min_frame_size > in.remaining()) {
        throw parse_error(in.absolute_offset(), "Papyrus stack frame count exceeds remaining section size");
      }
      thread.frames.reserve(frame_count);
      for (std::uint32_t f = 0; f < frame_count; ++f) {
        PapyrusStackFrame frame;
        frame.variable_count = in.read_u32();
        frame.flag = in.read_u8();
        frame.function_type = in.read_u8();
        const auto script_offset = in.absolute_offset();
        frame.script_name_index = read_string_index(in, out.header_version);
        frame.script_name = resolve_string(out.strings, frame.script_name_index, script_offset);
        const auto base_offset = in.absolute_offset();
        frame.base_name_index = read_string_index(in, out.header_version);
        frame.base_name = resolve_string(out.strings, frame.base_name_index, base_offset);
        const auto state_offset = in.absolute_offset();
        frame.state_name_index = read_string_index(in, out.header_version);
        frame.state_name = resolve_string(out.strings, frame.state_name_index, state_offset);
        frame.instruction_pointer = in.read_u32();
        frame.owner_instance_id = in.read_u32();
        thread.frames.push_back(std::move(frame));
      }
    }
    out.active_threads.push_back(std::move(thread));
  }

  if (!in.at_end()) {
    const auto rest = in.read_bytes(in.remaining());
    out.trailing_data.assign(rest.begin(), rest.end());
  }
}

void read_legacy_tables(binary::Cursor& in, std::size_t index_bytes, PapyrusSection& out) {
  read_legacy_scripts(in, index_bytes, out);
  if (!in.at_end()) {
    read_legacy_instances(in, index_bytes, out);
  }
  if (!in.at_end()) {
    read_legacy_references_and_arrays(in, index_bytes, out);
    read_legacy_threads(in, index_bytes, out);
  }
}

PapyrusSection read_full_papyrus_section(std::span<const std::byte> bytes) {
  if (bytes.empty()) {
    throw parse_error(0, "Papyrus section is empty");
  }
  binary::Cursor in(bytes);
  PapyrusSection out;
  out.section_size = bytes.size();
  out.header_version = in.read_u16();
  if (out.header_version != 1U && out.header_version != 2U && out.header_version != 3U) {
    throw parse_error(0, "unsupported Papyrus section version " + std::to_string(out.header_version));
  }

  const std::size_t index_bytes = (out.header_version == 1U) ? 2U : 4U;

  const std::uint32_t string_count =
      (out.header_version == 1U) ? static_cast<std::uint32_t>(in.read_u16()) : in.read_u32();
  if (static_cast<std::uint64_t>(string_count) * 2U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "Papyrus string count exceeds remaining section size");
  }
  out.strings.reserve(string_count);
  for (std::uint32_t i = 0; i < string_count; ++i) {
    out.strings.push_back(read_wstring(in));
  }

  if (out.header_version == 3U) {
    read_v3_tables(in, out);
  } else {
    read_legacy_tables(in, index_bytes, out);
  }

  out.parsed_bytes = in.position();
  return out;
}

std::vector<std::byte> write_full_papyrus_section(const PapyrusSection& section) {
  if (section.header_version != 1U && section.header_version != 2U) {
    throw parse_error(0, "unsupported Papyrus section version " + std::to_string(section.header_version));
  }
  if (section.header_version == 1U && section.strings.size() > 0xFFFFU) {
    throw parse_error(0, "Papyrus v1 string table exceeds uint16 count limit");
  }

  std::vector<std::byte> out;
  write_u16(out, section.header_version);
  if (section.header_version == 1U) {
    write_u16(out, static_cast<std::uint16_t>(section.strings.size()));
  } else {
    write_u32(out, static_cast<std::uint32_t>(section.strings.size()));
  }
  for (const auto& str : section.strings) {
    write_wstring(out, str);
  }

  write_u32(out, static_cast<std::uint32_t>(section.scripts.size()));
  for (const auto& def : section.scripts) {
    write_string_index(out, section.header_version, def.name_index, section.strings.size(), "script name");
    write_string_index(out, section.header_version, def.type_index, section.strings.size(), "script type");
    const std::uint32_t member_count =
        def.members.empty() ? def.member_count : static_cast<std::uint32_t>(def.members.size());
    if (member_count != def.members.size()) {
      throw parse_error(out.size(), "Papyrus script member vector size does not match member_count");
    }
    write_u32(out, member_count);
    for (const auto& member : def.members) {
      write_string_index(out, section.header_version, member.name_index, section.strings.size(), "member name");
      write_string_index(out, section.header_version, member.type_index, section.strings.size(), "member type");
    }
  }

  const bool write_extended = section.has_extended_tables || !section.references.empty() ||
                              !section.arrays.empty() || !section.active_threads.empty() ||
                              !section.trailing_data.empty();
  const bool write_instances = section.has_instances_table || !section.instances.empty() || write_extended;

  if (write_instances) {
    write_u32(out, static_cast<std::uint32_t>(section.instances.size()));
    for (const auto& inst : section.instances) {
      write_u32(out, checked_id(inst.id));
      write_string_index(out, section.header_version, inst.script_name_index, section.strings.size(), "instance script");
      write_u16(out, inst.unknown_flags);
      write_u16(out, inst.unknown_flag_bits);
      write_u8(out, inst.ref_id[0]);
      write_u8(out, inst.ref_id[1]);
      write_u8(out, inst.ref_id[2]);
      write_u8(out, inst.used);
    }
  }

  if (write_extended) {
    write_u32(out, static_cast<std::uint32_t>(section.references.size()));
    for (const auto& ref : section.references) {
      write_u32(out, checked_id(ref.id));
      write_string_index(out, section.header_version, ref.type_name_index, section.strings.size(), "reference type");
      write_u16(out, ref.unknown_flags);
      write_u16(out, ref.unknown_flag_bits);
      write_u8(out, ref.ref_id[0]);
      write_u8(out, ref.ref_id[1]);
      write_u8(out, ref.ref_id[2]);
      write_u8(out, ref.used);
    }

    write_u32(out, static_cast<std::uint32_t>(section.arrays.size()));
    for (const auto& arr : section.arrays) {
      write_u32(out, checked_id(arr.id));
      write_u8(out, arr.element_type);
      if (arr.has_ref_type()) {
        write_string_index(out, section.header_version, arr.ref_type_index, section.strings.size(), "array ref type");
      }
      write_u32(out, arr.length);
    }

    write_u32(out, section.next_runtime_id);

    write_u32(out, static_cast<std::uint32_t>(section.active_threads.size()));
    for (const auto& thread : section.active_threads) {
      write_u32(out, thread.thread_id);
      const std::uint8_t has_stack = (thread.has_stack != 0U || !thread.frames.empty()) ? 1U : 0U;
      write_u8(out, has_stack);
      if (has_stack != 0U) {
        write_u8(out, thread.stack_flags);
        write_u32(out, static_cast<std::uint32_t>(thread.frames.size()));
        for (const auto& frame : thread.frames) {
          write_u32(out, frame.variable_count);
          write_u8(out, frame.flag);
          write_u8(out, frame.function_type);
          write_string_index(out, section.header_version, frame.script_name_index, section.strings.size(), "frame script");
          write_string_index(out, section.header_version, frame.base_name_index, section.strings.size(), "frame function");
          write_string_index(out, section.header_version, frame.state_name_index, section.strings.size(), "frame state");
          write_u32(out, frame.instruction_pointer);
          write_u32(out, frame.owner_instance_id);
        }
      }
    }

    if (!section.trailing_data.empty()) {
      out.insert(out.end(), section.trailing_data.begin(), section.trailing_data.end());
    }
  }

  return out;
}

}  // namespace

bool is_ref_id_zero(const std::array<std::uint8_t, 3>& ref_id) noexcept {
  return ref_id[0] == 0U && ref_id[1] == 0U && ref_id[2] == 0U;
}

std::uint32_t resolve_ref_id(const std::array<std::uint8_t, 3>& ref_id,
                             std::span<const std::uint32_t> form_id_array) noexcept {
  const auto type = static_cast<std::uint8_t>((ref_id[0] >> 6) & 0x03U);
  const std::uint32_t value = (static_cast<std::uint32_t>(ref_id[0] & 0x3FU) << 16) |
                              (static_cast<std::uint32_t>(ref_id[1]) << 8) |
                              static_cast<std::uint32_t>(ref_id[2]);
  switch (type) {
    case 0U:
      if (value == 0U || value > form_id_array.size()) {
        return 0U;
      }
      return form_id_array[value - 1U];
    case 1U:
      return value;
    case 2U:
      return 0xFF000000U | value;
    default:
      return 0U;
  }
}

bool is_unattached_instance(const PapyrusScriptInstanceHeader& instance,
                            std::span<const std::uint32_t> form_id_array) noexcept {
  if (is_ref_id_zero(instance.ref_id)) {
    return true;
  }
  const auto type = static_cast<std::uint8_t>((instance.ref_id[0] >> 6) & 0x03U);
  if (type == 3U) {
    return true;
  }
  if (type == 0U) {
    return resolve_ref_id(instance.ref_id, form_id_array) == 0U;
  }
  return false;
}

bool is_undefined_script_name(std::string_view name) noexcept {
  if (name.empty()) {
    return true;
  }
  return text::equals_folded(name, "<undefined>") ||
         text::equals_folded(name, "undefined") ||
         text::equals_folded(name, "none");
}

bool parse_papyrus_section(std::span<const std::byte> section_bytes,
                           PapyrusSection& out,
                           std::string& error) {
  try {
    PapyrusSection parsed = read_full_papyrus_section(section_bytes);
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

bool parse_papyrus_section_header(std::span<const std::byte> section_bytes,
                                  PapyrusSectionHeader& out,
                                  std::string& error) {
  PapyrusSection full;
  if (!parse_papyrus_section(section_bytes, full, error)) {
    return false;
  }
  PapyrusSectionHeader header;
  header.header_version = full.header_version;
  header.string_count = static_cast<std::uint32_t>(full.strings.size());
  header.strings = std::move(full.strings);
  header.script_count = static_cast<std::uint32_t>(full.scripts.size());
  header.scripts = std::move(full.scripts);
  header.instance_count = static_cast<std::uint32_t>(full.instances.size());
  header.instances = std::move(full.instances);
  header.parsed_bytes = full.parsed_bytes;
  header.section_size = full.section_size;
  out = std::move(header);
  return true;
}

bool serialize_papyrus_section(const PapyrusSection& section,
                               std::vector<std::byte>& out,
                               std::string& error) {
  try {
    std::vector<std::byte> encoded = write_full_papyrus_section(section);
    out = std::move(encoded);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

}  // namespace fo4::save

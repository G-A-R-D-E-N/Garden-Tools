#include "fo4/plugin/semantic_fields.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <charconv>
#include <cstring>
#include <exception>
#include <iomanip>
#include <sstream>

namespace fo4 {
namespace {

std::string indexed_path(std::string_view path, const schema::FieldAddress& address, std::size_t index) {
  if (!address.repeated && address.stride == 0) return std::string(path);
  return std::string(path) + "[" + std::to_string(index) + "]";
}

bool creatable(const Record& record, Signature subrecord) {
  return schema::optional_authoring_member(record.header.signature, subrecord) &&
         std::none_of(record.subrecords.begin(), record.subrecords.end(),
                      [&](const auto& present) { return present.signature == subrecord; });
}

SemanticFieldCell count_cell(std::string_view path, std::size_t count) {
  return SemanticFieldCell{std::string(path) + "\\Count", std::to_string(count), true, false, false};
}

void add_name_cell(const Plugin& plugin, const Record& record, std::vector<SemanticFieldCell>& cells) {
  const auto name = record_full_name(plugin, record);
  const auto path = record.header.signature.to_string() + "\\Full";
  if (name.state == RecordNameState::absent) {
    cells.push_back(SemanticFieldCell{path, {}, true, false});
  } else if (name.state == RecordNameState::opaque) {
    cells.push_back(SemanticFieldCell{path, "<opaque>", false, false, false});
  } else if (name.state == RecordNameState::present) {
    if (name.value.text.has_value()) {
      cells.push_back(SemanticFieldCell{path, text::bytes_to_utf8(*name.value.text), true, false});
    } else {
      cells.push_back(SemanticFieldCell{path, "<opaque/localized>", false, false, false});
    }
  }
}

SemanticFieldCell scalar_cell(const Plugin& plugin, const Record& record, const schema::ScalarFieldDescriptor& field,
                              const schema::FieldSlots& resolved, std::size_t index) {
  const auto& scalar = field.scalar;
  SemanticFieldCell cell{indexed_path(field.path, scalar.address, index), {}, false, false};
  const bool valid = index < resolved.slots.size() && resolved.slots[index].valid;
  const bool localized = scalar.storage == schema::ScalarStorage::zstring && plugin.header.tes4_flags.is_localized() &&
                         (schema::is_localized_field(field.record, scalar.subrecord) || (scalar.localized && valid));
  if (localized) {
    cell.value = "<opaque/localized>";
  } else if (valid) {
    const auto& slot = resolved.slots[index];
    try {
      cell.value = schema::decode_scalar(
          schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, scalar), scalar);
      if (scalar.storage == schema::ScalarStorage::zstring || scalar.storage == schema::ScalarStorage::fixed_string) {
        cell.value = scalar_text_to_utf8(field, cell.value);
      }
      cell.available = true;
    } catch (const schema::ScalarError&) {
      cell.value = "<opaque>";
    }
  }
  if (!cell.available) cell.writable = cell.value.empty() && creatable(record, scalar.subrecord);
  return cell;
}

std::optional<SemanticFieldError> add_scalar_cells(const Plugin& plugin, const Record& record,
                                                   const schema::ScalarFieldDescriptor& field,
                                                   std::vector<SemanticFieldCell>& cells) {
  try {
    static_cast<void>(record_field_count(plugin, record.form_key, field));
  } catch (const schema::ScalarError& error) {
    return SemanticFieldError{"ScalarReadFailed", error.what()};
  }
  const auto& scalar = field.scalar;
  if (scalar.payload_size != 0 &&
      std::any_of(record.subrecords.begin(), record.subrecords.end(), [&](const auto& subrecord) {
        return subrecord.signature == scalar.subrecord && subrecord.data.size() != scalar.payload_size;
      })) {
    cells.push_back(SemanticFieldCell{std::string(field.path), "<opaque>", false, false, false});
    return std::nullopt;
  }
  const auto resolved = schema::resolve_field_slots(record, schema::scalar_field_shape(scalar), scalar.address);
  if (resolved.misaligned) {
    return SemanticFieldError{"ScalarReadFailed",
                              record.form_key.to_string() + ": invalid " + std::string(field.path) + " storage"};
  }
  const bool repeated = scalar.address.repeated || scalar.address.stride != 0;
  const auto count = repeated ? resolved.slots.size() : std::max(std::size_t{1}, resolved.slots.size());
  if (repeated) cells.push_back(count_cell(field.path, count));
  for (std::size_t index = 0; index < count; ++index) {
    cells.push_back(scalar_cell(plugin, record, field, resolved, index));
  }
  return std::nullopt;
}

bool short_entry(const Record& record, const schema::FormLinkFieldDescriptor& field, const schema::FieldSlot& slot) {
  return slot.misfit && field.payload_sizes[1] != 0 &&
         record.subrecords[slot.subrecord].data.size() == field.payload_sizes[1];
}

SemanticFieldCell formlink_cell(const Plugin& plugin, const Record& record,
                                const schema::FormLinkFieldDescriptor& field, const schema::FieldSlots& resolved,
                                std::size_t index) {
  SemanticFieldCell cell{indexed_path(field.path, field.address, index), {}, false, true};
  if (index < resolved.slots.size() &&
      (resolved.slots[index].valid || short_entry(record, field, resolved.slots[index]))) {
    const auto& slot = resolved.slots[index];
    std::uint32_t raw = 0;
    if (slot.valid) std::memcpy(&raw, record.subrecords[slot.subrecord].data.data() + slot.offset, sizeof(raw));
    try {
      cell.value = resolve_plugin_form_id(RawFormId{raw}, plugin_form_id_context(plugin)).to_string();
      cell.available = true;
    } catch (const FormIdError&) {
      cell.value = "<opaque>";
    }
  }
  if (!cell.available) cell.writable = cell.value.empty() && creatable(record, field.subrecord);
  return cell;
}

std::optional<SemanticFieldError> add_formlink_cells(const Plugin& plugin, const Record& record,
                                                     const schema::FormLinkFieldDescriptor& field,
                                                     std::vector<SemanticFieldCell>& cells) {
  try {
    static_cast<void>(record_field_count(plugin, record.form_key, field));
  } catch (const schema::FormLinkFieldError&) {
    cells.push_back(SemanticFieldCell{std::string(field.path), "<opaque>", false, true, false});
    return std::nullopt;
  }
  const schema::FieldShape shape{.subrecord = field.subrecord,
                                 .offset = field.offset,
                                 .width = sizeof(std::uint32_t),
                                 .min_form_version = field.min_form_version,
                                 .max_form_version = field.max_form_version};
  const auto resolved = schema::resolve_field_slots(record, shape, field.address);
  if (resolved.misaligned) {
    return SemanticFieldError{"FormLinkReadFailed",
                              record.form_key.to_string() + ": invalid " + std::string(field.path) + " storage"};
  }
  if (std::any_of(resolved.slots.begin(), resolved.slots.end(),
                  [&](const auto& slot) { return slot.misfit && !short_entry(record, field, slot); })) {
    return SemanticFieldError{
        "FormLinkReadFailed",
        record.form_key.to_string() + ": " + std::string(field.path) + " does not fit in the subrecord payload"};
  }
  const bool repeated = field.address.repeated || field.address.stride != 0;
  const auto count = repeated ? resolved.slots.size() : std::max(std::size_t{1}, resolved.slots.size());
  if (repeated) cells.push_back(count_cell(field.path, count));
  for (std::size_t index = 0; index < count; ++index) {
    cells.push_back(formlink_cell(plugin, record, field, resolved, index));
  }
  return std::nullopt;
}

std::optional<SemanticFieldError> add_list_cells(const Plugin& plugin, const Record& record,
                                                 const schema::FormLinkListDescriptor& descriptor,
                                                 std::vector<SemanticFieldCell>& cells) {
  try {
    const auto values = schema::record_formlink_list_values(plugin, record.form_key, descriptor);
    if (!values) return std::nullopt;
    cells.push_back(count_cell(descriptor.path, values->size()));
    for (std::size_t index = 0; index < values->size(); ++index) {
      cells.push_back(SemanticFieldCell{std::string(descriptor.path) + "[" + std::to_string(index) + "]",
                                        (*values)[index].to_string(), true, true});
    }
  } catch (const schema::FormLinkListError& error) {
    if (descriptor.segment_count == 0) return SemanticFieldError{"FormLinkReadFailed", error.what()};
    cells.push_back(SemanticFieldCell{std::string(descriptor.path), "<opaque>", false, true, false});
  } catch (const std::exception& error) {
    return SemanticFieldError{"FormLinkReadFailed", error.what()};
  }
  return std::nullopt;
}

std::string format_vec3(const std::array<float, 3>& v) {
  std::ostringstream oss;
  oss << std::setprecision(6) << "(" << v[0] << ", " << v[1] << ", " << v[2] << ")";
  return oss.str();
}

SemanticFieldCell nvnm_cell(const std::string& name, std::string value) {
  return SemanticFieldCell{"STAT\\NVNM\\" + name, std::move(value), true, false, false};
}

void add_nvnm_mesh_cells(const RawNvnmGeometry& parsed, std::vector<SemanticFieldCell>& cells) {
  cells.push_back(nvnm_cell("Version", std::to_string(parsed.version)));
  cells.push_back(nvnm_cell("Vertices\\Count", std::to_string(parsed.vertices.size())));
  for (std::size_t i = 0; i < parsed.vertices.size(); ++i) {
    cells.push_back(nvnm_cell("Vertices[" + std::to_string(i) + "]", format_vec3(parsed.vertices[i])));
  }
  cells.push_back(nvnm_cell("Triangles\\Count", std::to_string(parsed.triangles.size())));
  for (std::size_t i = 0; i < parsed.triangles.size(); ++i) {
    const auto& t = parsed.triangles[i];
    std::ostringstream oss;
    oss << "v=(" << t.vertices[0] << "," << t.vertices[1] << "," << t.vertices[2] << ")"
        << " edges=(" << t.edges[0] << "," << t.edges[1] << "," << t.edges[2] << ")"
        << " height=" << std::setprecision(6) << t.clearance
        << " traversal=0x" << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
        << static_cast<unsigned>(t.traversal)
        << " flags=0x" << std::setw(8) << t.flags;
    cells.push_back(nvnm_cell("Triangles[" + std::to_string(i) + "]", oss.str()));
  }
}

void add_nvnm_grid_cells(const RawNvnmGeometry& parsed, std::vector<SemanticFieldCell>& cells) {
  std::size_t grid_refs = 0;
  for (const auto& cell : parsed.grid.cells) grid_refs += cell.size();
  std::ostringstream bounds;
  bounds << "min=" << format_vec3(parsed.grid.min) << " max=" << format_vec3(parsed.grid.max)
         << " dist=(" << std::setprecision(6) << parsed.grid.max_x_distance << ", " << parsed.grid.max_y_distance
         << ")";
  cells.push_back(nvnm_cell("Grid\\Divisor", std::to_string(parsed.grid.divisor)));
  cells.push_back(nvnm_cell("Grid\\Cells", std::to_string(parsed.grid.cells.size())));
  cells.push_back(nvnm_cell("Grid\\TriangleRefs", std::to_string(grid_refs)));
  cells.push_back(nvnm_cell("Grid\\Bounds", bounds.str()));
}

void add_nvnm_cells(const Record& record, std::vector<SemanticFieldCell>& cells) {
  const auto found = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) {
    return sub.signature == Signature::from_string("NVNM");
  });
  if (found == record.subrecords.end()) return;
  std::string error;
  const auto parsed = parse_raw_nvnm(found->data, &error);
  if (!parsed) {
    cells.push_back(SemanticFieldCell{"STAT\\NVNM\\Error", error, false, false, false});
    return;
  }
  add_nvnm_mesh_cells(*parsed, cells);
  add_nvnm_grid_cells(*parsed, cells);
}

void add_authoring_cells(const Record& record, std::vector<SemanticFieldCell>& cells) {
  const auto constraint = schema::record_authoring_constraint(record.header.signature);
  if (!constraint) return;
  for (const auto& rule : schema::authoring_subrecords(*constraint)) {
    const auto count = static_cast<std::size_t>(std::count_if(
        record.subrecords.begin(), record.subrecords.end(),
        [&](const auto& subrecord) { return subrecord.signature == rule.signature; }));
    const auto path = "Authoring\\" + rule.signature.to_string();
    cells.push_back(SemanticFieldCell{path, std::to_string(count), true, false, false});
    for (std::size_t index = 0; index < count; ++index) {
      cells.push_back(SemanticFieldCell{path + "[" + std::to_string(index) + "]", "present", true, false, false});
    }
  }
}

}

std::optional<SemanticFieldAddress> semantic_field_address(std::string_view path) {
  if (schema::scalar_field_descriptor(path) || schema::formlink_field_descriptor(path)) {
    return SemanticFieldAddress{path, 0};
  }
  if (path.empty() || path.back() != ']') return std::nullopt;
  const auto open = path.rfind('[');
  if (open == std::string_view::npos) return std::nullopt;
  const auto base = path.substr(0, open);
  const auto scalar = schema::scalar_field_descriptor(base);
  const auto link = schema::formlink_field_descriptor(base);
  if (!scalar && !link) return std::nullopt;
  const auto& address = scalar ? scalar->scalar.address : link->address;
  if (!address.repeated && address.stride == 0) return std::nullopt;
  const auto digits = path.substr(open + 1, path.size() - open - 2);
  std::size_t index = 0;
  const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), index);
  if (error != std::errc{} || end != digits.data() + digits.size()) return std::nullopt;
  return SemanticFieldAddress{base, index};
}

std::expected<std::vector<SemanticFieldCell>, SemanticFieldError> semantic_field_cells(
    const Plugin& plugin, const Record& record) {
  std::vector<SemanticFieldCell> cells;
  if (record.header.signature != Signature::from_string("EYES")) add_name_cell(plugin, record, cells);
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    if (auto error = add_scalar_cells(plugin, record, field, cells)) return std::unexpected(std::move(*error));
  }
  for (const auto& field : schema::formlink_fields(record.header.signature)) {
    if (auto error = add_formlink_cells(plugin, record, field, cells)) return std::unexpected(std::move(*error));
  }
  for (const auto& descriptor : schema::generated_formlink_lists()) {
    if (descriptor.record != record.header.signature) continue;
    if (auto error = add_list_cells(plugin, record, descriptor, cells)) return std::unexpected(std::move(*error));
  }
  if (record.header.signature == Signature::from_string("STAT")) add_nvnm_cells(record, cells);
  add_authoring_cells(record, cells);
  return cells;
}

}

#include "fo4/core/constants.hpp"
#include "nif_internal.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/forms/object_bounds.hpp"
#include "fo4/nif/structure.hpp"

#include <algorithm>
#include <cctype>
#include <array>
#include <limits>
#include <map>
#include <new>
#include <system_error>

// --- nif.cpp ---
namespace fo4::nif {
namespace {

constexpr std::size_t k_max_file_size = std::size_t{512} * 1024 * 1024;
constexpr std::size_t k_max_header_line = 1024;
constexpr std::size_t k_max_blocks = 1'000'000;
constexpr std::size_t k_max_strings = 100'000;
constexpr std::string_view k_banner = "Gamebryo File Format";
constexpr std::array<std::string_view, 15> k_node_types{
    "NiNode",        "BSFadeNode",     "BSMultiBoundNode", "BSOrderedNode",  "BSLeafAnimNode",
    "BSTreeNode",    "NiBillboardNode", "NiSwitchNode",    "NiLODNode",      "BSValueNode",
    "BSRangeNode",   "BSDebrisNode",   "BSBlastNode",      "BSDamageStage",  "NiSortAdjustNode"};

std::vector<std::uint32_t> read_children(binary::Cursor& cursor, std::size_t block_count) {
  const auto count = cursor.read_u32();
  if (static_cast<std::size_t>(count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "child list runs past the end of its block");
  }
  std::vector<std::uint32_t> children;
  children.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const auto child = cursor.read_i32();
    if (child < 0) continue;
    if (static_cast<std::size_t>(child) >= block_count) {
      throw parse_error(cursor.absolute_offset(), "child reference is out of range");
    }
    children.push_back(static_cast<std::uint32_t>(child));
  }
  return children;
}

Transform compose(const Transform& outer, const Transform& inner) {
  Transform out;
  for (std::size_t i = 0; i < 3; ++i) {
    float offset = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) offset += outer.r[i * 3 + k] * inner.t[k];
    out.t[i] = outer.s * offset + outer.t[i];
  }
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) {
      float value = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) value += outer.r[i * 3 + k] * inner.r[k * 3 + j];
      out.r[i * 3 + j] = value;
    }
  }
  out.s = outer.s * inner.s;
  return out;
}

bool is_root(const NifFile& nif, std::uint32_t block) {
  return std::find(nif.roots().begin(), nif.roots().end(), block) != nif.roots().end();
}

}  // namespace

bool is_node_type(std::string_view type) {
  return std::find(k_node_types.begin(), k_node_types.end(), type) != k_node_types.end();
}

namespace detail {

std::string read_sized_string(binary::Cursor& cursor) {
  const auto length = cursor.read_u32();
  if (length > k_nif_max_string_length) {
    throw parse_error(cursor.absolute_offset(), "string exceeds 1 MiB");
  }
  const auto text = cursor.read_bytes(length);
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

binary::Cursor block_cursor(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  return binary::Cursor(std::span<const std::byte>(nif.bytes()).subspan(info.offset, info.size), info.offset);
}

std::string read_string_ref(binary::Cursor& cursor, const NifFile& nif) {
  const auto index = cursor.read_i32();
  if (index == -1) return {};
  if (index < 0 || static_cast<std::size_t>(index) >= nif.strings().size()) {
    throw parse_error(cursor.absolute_offset(), "string index is out of range");
  }
  return nif.strings()[static_cast<std::size_t>(index)];
}

std::vector<std::int32_t> read_extra_refs(binary::Cursor& cursor) {
  const auto count = cursor.read_u32();
  if (static_cast<std::size_t>(count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "extra-data list runs past the end of its block");
  }
  std::vector<std::int32_t> refs(count);
  for (auto& ref : refs) ref = cursor.read_i32();
  return refs;
}

NetPrefix read_net_prefix(binary::Cursor& cursor, const NifFile& nif) {
  NetPrefix prefix;
  prefix.name_at = cursor.position();
  prefix.name = read_string_ref(cursor, nif);
  read_extra_refs(cursor);
  cursor.read_i32();
  prefix.end = cursor.position();
  return prefix;
}

AvHeader read_av_header(binary::Cursor& cursor, const NifFile& nif) {
  const auto name = cursor.read_i32();
  read_extra_refs(cursor);
  cursor.read_i32();
  const auto flags = cursor.read_u32();

  AvHeader header;
  header.flags = flags;
  if (name != -1) {
    if (name < 0 || static_cast<std::size_t>(name) >= nif.strings().size()) {
      throw parse_error(cursor.absolute_offset(), "string index is out of range");
    }
    header.name = nif.strings()[static_cast<std::size_t>(name)];
  }
  for (float& value : header.transform.t) value = cursor.read_f32();
  for (float& value : header.transform.r) value = cursor.read_f32();
  header.transform.s = cursor.read_f32();
  return header;
}

std::vector<std::string> read_texture_set(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  if (info.type != "BSShaderTextureSet") return {};
  if (info.size < 4) {
    throw parse_error(info.offset, "texture set is shorter than its slot count");
  }
  auto cursor = block_cursor(nif, block);
  const auto count = cursor.read_u32();
  if (count > k_nif_max_texture_slots) {
    throw parse_error(cursor.absolute_offset(), "texture slot count exceeds 4,096");
  }
  if (static_cast<std::size_t>(count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "texture slot list runs past the end of its block");
  }
  std::vector<std::string> textures;
  textures.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    const auto length = cursor.read_u32();
    if (length > cursor.remaining()) {
      throw parse_error(cursor.absolute_offset(), "texture path runs past the end of its block");
    }
    const auto text = cursor.read_bytes(length);
    textures.emplace_back(reinterpret_cast<const char*>(text.data()), text.size());
  }
  return textures;
}

bool hidden_through_ancestors(const NifFile& nif, std::uint32_t block) {
  std::int32_t current = nif.parent(block);
  for (std::size_t steps = 0; current >= 0; ++steps) {
    if (steps > nif.blocks().size()) throw parse_error(nif.blocks().at(block).offset, "parent chain contains a cycle");
    const auto index = nif.node_for_block(static_cast<std::uint32_t>(current));
    if (index >= 0 && nif.nodes()[static_cast<std::size_t>(index)].hidden) return true;
    current = nif.parent(static_cast<std::uint32_t>(current));
  }
  return false;
}

void overwrite_block_bytes(NifFile& nif, std::uint32_t block, std::span<const std::byte> bytes) {
  const auto& info = nif.blocks_.at(block);
  if (bytes.size() != info.size) throw parse_error(info.offset, "block size changed in place");
  std::copy(bytes.begin(), bytes.end(), nif.bytes_.begin() + static_cast<std::ptrdiff_t>(info.offset));
}

}  // namespace detail

NifFile read_nif(std::span<const std::byte> bytes) {
  if (bytes.size() > k_max_file_size) throw parse_error(0, "NIF file is larger than 512 MiB");
  NifFile nif;
  nif.bytes_.assign(bytes.begin(), bytes.end());
  const std::span<const std::byte> all{nif.bytes_};

  const auto search = all.first(std::min(all.size(), k_max_header_line + 1));
  const auto newline = std::find(search.begin(), search.end(), std::byte{'\n'});
  if (newline == search.end()) throw parse_error(0, "NIF header line is missing or longer than 1024 bytes");
  const auto header_length = static_cast<std::size_t>(newline - search.begin());
  const std::string_view banner(reinterpret_cast<const char*>(all.data()), header_length);
  if (!banner.starts_with(k_banner)) throw parse_error(0, "file does not start with a Gamebryo header");

  binary::Cursor cursor(all.subspan(header_length + 1), header_length + 1);
  nif.version_ = cursor.read_u32();
  if (nif.version_ != k_nif_version) {
    throw parse_error(cursor.absolute_offset(), "only NIF version 20.2.0.7 is read");
  }
  if (cursor.read_u8() != 1) throw parse_error(cursor.absolute_offset(), "only little-endian NIF is read");
  nif.user_version_ = cursor.read_u32();
  if (nif.user_version_ != k_nif_user_version) throw parse_error(cursor.absolute_offset(), "only user version 12 is read");
  const auto block_count = cursor.read_u32();
  nif.bs_version_ = cursor.read_u32();
  if (nif.bs_version_ != k_nif_bs_version) throw parse_error(cursor.absolute_offset(), "only BS version 130 is read");
  if (block_count > k_max_blocks) throw parse_error(cursor.absolute_offset(), "block count exceeds 1,000,000");
  const auto blocks_count = static_cast<std::size_t>(block_count);

  for (std::size_t i = 0; i < 4; ++i) cursor.read_bytes(cursor.read_u8());

  const auto type_count = static_cast<std::size_t>(cursor.read_u16());
  if (type_count > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "block type table runs past the end of the file");
  }
  std::vector<std::string> types;
  types.reserve(type_count);
  for (std::size_t i = 0; i < type_count; ++i) types.push_back(detail::read_sized_string(cursor));

  if (blocks_count > cursor.remaining() / 6) {
    throw parse_error(cursor.absolute_offset(), "block table runs past the end of the file");
  }
  std::vector<std::size_t> type_indices;
  type_indices.reserve(blocks_count);
  for (std::size_t i = 0; i < blocks_count; ++i) {
    const auto index = static_cast<std::size_t>(cursor.read_u16());
    if (index >= types.size()) throw parse_error(cursor.absolute_offset(), "block type index is out of range");
    type_indices.push_back(index);
  }
  std::vector<std::size_t> sizes;
  sizes.reserve(blocks_count);
  for (std::size_t i = 0; i < blocks_count; ++i) sizes.push_back(cursor.read_u32());

  const auto string_count = cursor.read_u32();
  if (string_count > k_max_strings) throw parse_error(cursor.absolute_offset(), "string count exceeds 100,000");
  const auto max_string_length = cursor.read_u32();
  if (static_cast<std::size_t>(string_count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "string table runs past the end of the file");
  }
  nif.strings_.reserve(string_count);
  for (std::size_t i = 0; i < string_count; ++i) {
    auto text = detail::read_sized_string(cursor);
    if (max_string_length != 0 && text.size() > max_string_length) {
      throw parse_error(cursor.absolute_offset(), "string exceeds the declared maximum length");
    }
    nif.strings_.push_back(std::move(text));
  }

  const auto group_count = cursor.read_u32();
  if (static_cast<std::size_t>(group_count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "group table runs past the end of the file");
  }
  cursor.read_bytes(static_cast<std::size_t>(group_count) * 4);

  std::size_t offset = cursor.absolute_offset();
  nif.blocks_.reserve(blocks_count);
  for (std::size_t i = 0; i < blocks_count; ++i) {
    const auto size = sizes[i];
    if (size > all.size() - offset) throw parse_error(offset, "block extends past the end of the file");
    nif.blocks_.push_back(BlockInfo{types[type_indices[i]], offset, size});
    offset += size;
  }

  binary::Cursor footer(all.subspan(offset), offset);
  const auto root_count = static_cast<std::size_t>(footer.read_u32());
  if (root_count > footer.remaining() / 4) {
    throw parse_error(footer.absolute_offset(), "root table runs past the end of the file");
  }
  nif.roots_.reserve(root_count);
  for (std::size_t i = 0; i < root_count; ++i) {
    const auto root = footer.read_i32();
    if (root < 0 || static_cast<std::size_t>(root) >= blocks_count) {
      throw parse_error(footer.absolute_offset(), "root reference is out of range");
    }
    nif.roots_.push_back(static_cast<std::uint32_t>(root));
  }
  if (footer.remaining() != 0) throw parse_error(footer.absolute_offset(), "trailing bytes after the root table");

  nif.children_.resize(blocks_count);
  nif.parents_.assign(blocks_count, -1);
  nif.node_of_block_.assign(blocks_count, -1);
  for (std::size_t i = 0; i < blocks_count; ++i) {
    const auto& type = nif.blocks_[i].type;
    if (!is_node_type(type)) continue;
    auto block = detail::block_cursor(nif, static_cast<std::uint32_t>(i));
    const auto header = detail::read_av_header(block, nif);
    block.read_i32();
    nif.children_[i] = read_children(block, blocks_count);
    for (const auto child : nif.children_[i]) {
      if (nif.parents_[child] < 0) nif.parents_[child] = static_cast<std::int32_t>(i);
    }
    Node node;
    node.block = static_cast<std::uint32_t>(i);
    node.type = type;
    node.name = header.name;
    node.children = nif.children_[i];
    node.local = header.transform;
    node.flags = header.flags;
    node.hidden = (header.flags & 1U) != 0;
    if (type == "BSValueNode" && block.remaining() >= 4) node.value = block.read_i32();
    nif.node_of_block_[i] = static_cast<std::int32_t>(nif.nodes_.size());
    nif.nodes_.push_back(std::move(node));
  }
  std::vector<std::uint8_t> walk_state(blocks_count, 0);
  std::vector<std::size_t> path;
  for (std::size_t start = 0; start < blocks_count; ++start) {
    path.clear();
    std::size_t current = start;
    while (walk_state[current] == 0) {
      walk_state[current] = 1;
      path.push_back(current);
      const auto parent = nif.parents_[current];
      if (parent < 0) break;
      current = static_cast<std::size_t>(parent);
      if (walk_state[current] == 1) {
        throw parse_error(nif.blocks_[start].offset, "node parent chain contains a cycle");
      }
    }
    for (const auto visited : path) walk_state[visited] = 2;
  }
  for (auto& node : nif.nodes_) {
    const auto parent = nif.parents_[node.block];
    if (parent >= 0) node.parent = nif.node_of_block_[static_cast<std::size_t>(parent)];
  }
  return nif;
}

namespace {

Transform accumulate_chain(const NifFile& nif, std::uint32_t block, bool include_root) {
  Transform world;
  std::uint32_t current = block;
  for (std::size_t steps = 0; steps <= nif.blocks().size(); ++steps) {
    if (include_root || !is_root(nif, current)) {
      auto cursor = detail::block_cursor(nif, current);
      world = compose(detail::read_av_header(cursor, nif).transform, world);
    }
    const auto parent = nif.parent(current);
    if (parent < 0) return world;
    current = static_cast<std::uint32_t>(parent);
  }
  throw parse_error(nif.blocks().at(block).offset, "parent chain contains a cycle");
}

}  // namespace

Transform shape_to_global(const NifFile& nif, std::uint32_t block) { return accumulate_chain(nif, block, false); }

Transform shape_to_world(const NifFile& nif, std::uint32_t block) { return accumulate_chain(nif, block, true); }

std::int32_t shape_parent_node(const NifFile& nif, std::uint32_t block) {
  std::int32_t current = nif.parent(block);
  for (std::size_t steps = 0; current >= 0; ++steps) {
    if (steps > nif.blocks().size()) throw parse_error(nif.blocks().at(block).offset, "parent chain contains a cycle");
    const auto index = nif.node_for_block(static_cast<std::uint32_t>(current));
    if (index >= 0) return index;
    current = nif.parent(static_cast<std::uint32_t>(current));
  }
  return -1;
}

std::int32_t billboard_mode(const NifFile& nif, std::uint32_t block) {
  std::int32_t current = nif.parent(block);
  for (std::size_t steps = 0; current >= 0; ++steps) {
    if (steps > nif.blocks().size()) throw parse_error(nif.blocks().at(block).offset, "parent chain contains a cycle");
    const auto index = static_cast<std::uint32_t>(current);
    if (nif.blocks()[index].type == "NiBillboardNode") {
      auto cursor = detail::block_cursor(nif, index);
      detail::read_av_header(cursor, nif);
      cursor.read_i32();
      read_children(cursor, nif.blocks().size());
      return static_cast<std::int32_t>(cursor.read_u16());
    }
    current = nif.parent(index);
  }
  return -1;
}

}  // namespace fo4::nif

// --- nif_file_ops.cpp ---
namespace fo4::nif {
namespace {

std::string lower_ascii(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return out;
}

}

LoadedNifFile read_nif_file(const std::filesystem::path& path) {
  LoadedNifFile loaded;
  loaded.bytes = fo4::io::read_binary_file(path);
  loaded.sha256 = fo4::io::sha256_hex(loaded.bytes);
  loaded.nif = read_nif(loaded.bytes);
  return loaded;
}

std::string nif_file_sha256(const std::filesystem::path& path) {
  return fo4::io::sha256_hex(fo4::io::read_binary_file(path));
}

namespace {

template <typename Load>
VerifyReport verify_loaded(const std::filesystem::path& folder, Load load) {
  const SidecarProbe readable = [&folder](std::string_view name) {
    std::error_code ec;
    const auto sidecar = folder / std::string(name);
    if (!std::filesystem::exists(sidecar, ec)) {
      return true;
    }
    return fo4::io::file_is_readable(sidecar);
  };
  try {
    return verify_nif(load(), readable);
  } catch (const fo4::parse_error& error) {
    return VerifyReport{{{"header parses", error.parse_message(), false, 1}}};
  } catch (const std::bad_alloc&) {
    throw;
  } catch (const std::exception& error) {
    return VerifyReport{{{"header parses", error.what(), false, 1}}};
  }
}

constexpr std::string_view k_unused_string_check = "no unused strings in the header string table";
// Constraint: a new file has no earlier state, so these authoring lints do not gate it.
constexpr std::array<std::string_view, 6> k_lint_checks{"no editor markers", "texture paths are relative",
                                                        "absolute texture paths can be made relative",
                                                        "rigid shapes carry a bounding sphere",
                                                        "no triangles name a vertex twice",
                                                        "named SSF sidecars that exist beside the mesh are readable"};

}

VerifyReport verify_nif_file(const std::filesystem::path& nif_path) {
  return verify_loaded(nif_path.parent_path(), [&] { return read_nif_file(nif_path).nif; });
}

VerifyReport verify_nif_bytes(std::span<const std::byte> bytes, const std::filesystem::path& folder) {
  return verify_loaded(folder, [&] { return read_nif(bytes); });
}

std::string format_verify_report(const VerifyReport& report) {
  std::string out = "RESULT: " + std::to_string(report.checks.size()) + " checks, " +
                    std::to_string(report.failed()) + " failed";
  for (const auto& check : report.checks) {
    out += check.failure.empty() ? "\n[ok] " + check.name
                                 : "\n[FAIL] " + check.name + ": " + check.failure;
  }
  return out;
}

std::vector<std::string> new_verify_failures(const VerifyReport& candidate, const std::optional<std::filesystem::path>& baseline_path) {
  std::map<std::string, std::size_t> before;
  if (baseline_path) {
    for (const auto& check : verify_nif_file(*baseline_path).checks) before[check.name] = check.faults;
  }
  std::vector<std::string> fresh;
  for (const auto& check : candidate.checks) {
    // Constraint: a rename or a removed block leaves a harmless string behind, so that check never gates a write.
    if (check.name == k_unused_string_check) continue;
    if (!baseline_path && std::find(k_lint_checks.begin(), k_lint_checks.end(), check.name) != k_lint_checks.end()) continue;
    // Constraint: an unverifiable source vouches for nothing, so its parse fault never excuses the candidate's.
    const auto was = check.name == "header parses" ? std::size_t{0} : before[check.name];
    if (check.faults > was) {
      fresh.push_back(check.name + ": " + std::to_string(check.faults) + " fault(s), was " + std::to_string(was) +
                      ", first: " + check.failure);
    }
  }
  return fresh;
}

std::vector<std::string> new_verify_failures(
    const std::filesystem::path& candidate_path,
    const std::optional<std::filesystem::path>& baseline_path) {
  return new_verify_failures(verify_nif_file(candidate_path), baseline_path);
}

bool is_material_path(std::string_view path) {
  const auto lowered = lower_ascii(path);
  return lowered.ends_with(".bgsm") || lowered.ends_with(".bgem");
}

bool is_editor_marker_name(std::string_view name) {
  return lower_ascii(name).find("editormarker") != std::string::npos;
}

std::array<float, 16> transform_column_major(const Transform& xf) {
  std::array<float, 16> m{};
  for (std::size_t row = 0; row < 3; ++row) {
    for (std::size_t col = 0; col < 3; ++col) {
      m[col * 4 + row] = xf.s * xf.r[row * 3 + col];
    }
    m[12 + row] = xf.t[row];
  }
  m[15] = 1.0f;
  return m;
}

std::size_t key_number_count(std::uint32_t key_type, std::size_t components, bool quaternion) {
  if (key_type == k_key_quadratic) {
    return quaternion ? components : components * 3;
  }
  if (key_type == k_key_tbc) {
    return components + 3;
  }
  return components;
}

SsfSidecarLookup read_nif_shape_ssf_sidecar(const std::filesystem::path& nif_path,
                                            std::string_view ssf_file,
                                            std::string_view shape_name) {
  const auto cut = ssf_file.find_last_of("\\/");
  const auto leaf = cut == std::string_view::npos ? ssf_file : ssf_file.substr(cut + 1);
  SsfSidecarLookup out;
  out.path = nif_path.parent_path() / std::string(leaf);
  std::error_code ec;
  out.found = std::filesystem::is_regular_file(out.path, ec);
  if (!out.found) {
    return out;
  }
  try {
    const auto text = fo4::io::read_text_file(out.path);
    for (const auto& entry : read_ssf(text)) {
      if (entry.name != shape_name) {
        continue;
      }
      out.listed = true;
      out.entry = entry;
      break;
    }
  } catch (const fo4::parse_error& error) {
    out.error = error.parse_message();
  } catch (const std::exception& error) {
    out.error = error.what();
  }
  return out;
}

std::vector<std::byte> import_obj_file(const std::filesystem::path& obj_path,
                                       const ImportOptions& options) {
  const auto text = fo4::io::read_text_file(obj_path);
  return import_obj(text, options);
}

std::vector<Pose> read_pose_library_file(const std::filesystem::path& path) {
  const auto text = fo4::io::read_text_file(path);
  return read_pose_library(text);
}

}

// --- describe.cpp ---
namespace fo4::nif {
namespace {

bool has_block_prefix(const NifFile& nif, std::string_view prefix) {
  return std::any_of(nif.blocks().begin(), nif.blocks().end(),
                     [prefix](const BlockInfo& block) { return block.type.starts_with(prefix); });
}

bool block_is(const NifFile& nif, std::int64_t block, std::string_view type) {
  return block >= 0 && static_cast<std::uint64_t>(block) < nif.blocks().size() &&
         nif.blocks()[static_cast<std::size_t>(block)].type == type;
}

std::optional<std::uint32_t> first_bsx_flags(const NifFile& nif) {
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (nif.blocks()[block].type == "BSXFlags") return read_bsx_flags(nif, block);
  }
  return std::nullopt;
}

// Constraint: a malformed effect shader leaves its shape on the basic material, so the rest of the geometry still loads.
void read_effect_for_geometry(const NifFile& nif, const Shape& shape, GeometryShape& out) {
  if (!block_is(nif, shape.shader_ref, "BSEffectShaderProperty")) return;
  try {
    auto effect = read_effect_shader(nif, static_cast<std::uint32_t>(shape.shader_ref));
    std::optional<AlphaProperty> alpha;
    if (block_is(nif, shape.alpha_ref, "NiAlphaProperty")) {
      alpha = read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref));
    }
    out.effect = std::move(effect);
    out.alpha = alpha;
  } catch (const parse_error&) {
    out.effect.reset();
    out.alpha.reset();
  }
}

std::vector<TextureSlot> texture_slots(const std::vector<std::string>& textures) {
  std::vector<TextureSlot> slots;
  for (std::size_t slot = 0; slot < textures.size(); ++slot) {
    if (!textures[slot].empty()) slots.push_back({slot, textures[slot]});
  }
  return slots;
}

void transform_points(const Transform& xf, std::vector<float>& values, bool positions) {
  for (std::size_t base = 0; base + 2 < values.size(); base += 3) {
    const float in[3] = {values[base], values[base + 1], values[base + 2]};
    for (std::size_t i = 0; i < 3; ++i) {
      float value = 0.0f;
      for (std::size_t k = 0; k < 3; ++k) value += xf.r[i * 3 + k] * in[k];
      values[base + i] = positions ? xf.s * value + xf.t[i] : (xf.s < 0.0f ? -value : value);
    }
  }
}

// Invariant: a transform mirrors the shape when s^3 * det(r) is negative, and mirrored triangles must swap indices 1 and 2.
bool mirrors_winding(const Transform& xf) {
  const float* r = xf.r;
  const float det = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) +
                    r[2] * (r[3] * r[7] - r[4] * r[6]);
  return xf.s * xf.s * xf.s * det < 0.0f;
}

void flip_winding(std::vector<std::uint16_t>& tris) {
  for (std::size_t base = 0; base + 2 < tris.size(); base += 3) std::swap(tris[base + 1], tris[base + 2]);
}

}  // namespace

std::size_t VerifyReport::failed() const noexcept {
  return static_cast<std::size_t>(std::ranges::count_if(checks, [](const VerifyCheck& check) {
    return !check.failure.empty();
  }));
}

bool is_bgsm_path(std::string_view path) {
  if (path.size() < 5) return false;
  std::string tail(path.substr(path.size() - 5));
  std::ranges::transform(tail, tail.begin(),
                         [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return tail == ".bgsm";
}

// Invariant: the names are BSShaderMaterial::Feature (G-A-R-D-E-N/commonlibf4@22b0dbd:include/RE/B/BSShaderMaterial.h), the engine's own ids.
std::string_view lighting_type_name(std::uint32_t shader_type) noexcept {
  switch (shader_type) {
    case 0: return "Default";
    case 1: return "Envmap";
    case 2: return "Glowmap";
    case 3: return "Parallax";
    case 4: return "Face";
    case 5: return "Skin tint";
    case 6: return "Hair tint";
    case 7: return "Parallax occ";
    case 8: return "Landscape";
    case 9: return "LOD landscape";
    case 10: return "Snow";
    case 11: return "Multi-layer parallax";
    case 12: return "Tree anim";
    case 13: return "LOD objects";
    case 14: return "Multi-index snow";
    case 15: return "LOD objects HD";
    case 16: return "Eye";
    case 17: return "Cloud";
    case 18: return "LOD landscape noise";
    case 19: return "LOD landscape blend";
    case 20: return "Dismemberment";
    default: return "Unknown";
  }
}

InspectReport inspect_nif(const NifFile& nif) {
  InspectReport report;
  report.fo4 = nif.bs_version() == k_nif_bs_version;
  report.has_bsx = has_block_prefix(nif, "BSXFlags");
  report.has_collision = has_block_prefix(nif, "bhk");
  report.bsx_flags = first_bsx_flags(nif);
  report.connect_points = read_connect_parents(nif);
  report.connect_children = read_connect_children(nif);
  for (const auto& shape : read_shapes(nif)) {
    InspectShape out{shape.name, shape.verts.size() / 3, shape.tris.size() / 3, shape.skin_ref >= 0,
                     shape.material, texture_slots(shape.textures), !shape.tangents.empty(), {}, {}, {}};
    if (block_is(nif, shape.alpha_ref, "NiAlphaProperty")) {
      out.alpha = read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref));
    }
    if (block_is(nif, shape.shader_ref, "BSEffectShaderProperty")) {
      out.effect = read_effect_shader(nif, static_cast<std::uint32_t>(shape.shader_ref));
    }
    if (block_is(nif, shape.block, "BSSubIndexTriShape")) out.segments = read_segments(nif, shape.block);
    report.shapes.push_back(std::move(out));
  }
  return report;
}

GeometryReport geometry_nif(const NifFile& nif) {
  GeometryReport report;
  report.fo4 = nif.bs_version() == k_nif_bs_version;
  for (const auto& shape : read_shapes(nif)) {
    GeometryShape out;
    out.block = shape.block;
    out.name = shape.name;
    out.verts = shape.verts;
    out.tris = shape.tris;
    out.normals = shape.normals;
    out.uvs = shape.uvs;
    out.uvs2 = shape.uvs2;
    out.textures = texture_slots(shape.textures);
    out.skinned = shape.skin_ref >= 0;
    out.material = shape.material;
    out.hidden = shape.hidden;
    out.shader_kind = block_is(nif, shape.shader_ref, "BSEffectShaderProperty")     ? "effect"
                      : block_is(nif, shape.shader_ref, "BSLightingShaderProperty") ? "lighting"
                                                                                    : "none";
    out.shader_ref = shape.shader_ref;
    out.colors = shape.colors;
    const auto mode = billboard_mode(nif, shape.block);
    out.billboard = mode >= 0;
    out.billboard_mode = mode;
    read_effect_for_geometry(nif, shape, out);
    const std::size_t slots = shape.verts.size() / 3 * 4;
    if (!shape.bones.empty() && slots != 0 && shape.bone_indices.size() == slots && shape.weights.size() == slots) {
      out.weights = shape.weights;
      out.bone_indices = shape.bone_indices;
      out.bones = shape.bones;
    }
    if (!out.skinned) {
      const auto world = shape_to_global(nif, shape.block);
      if (out.billboard) {
        out.world = world;
      } else {
        transform_points(world, out.verts, true);
        transform_points(world, out.normals, false);
        if (mirrors_winding(world)) flip_winding(out.tris);
      }
    }
    report.shapes.push_back(std::move(out));
  }
  return report;
}

}  // namespace fo4::nif

// --- model_bounds.cpp ---
namespace fo4::nif {

std::optional<forms::ObjectBounds> model_object_bounds(const NifFile& nif) {
  PlainMeshOptions options;
  options.units_per_metre = 1.0f;
  const auto mesh = read_plain_mesh(nif, options);

  constexpr double inf = std::numeric_limits<double>::infinity();
  std::array<double, 3> low{inf, inf, inf};
  std::array<double, 3> high{-inf, -inf, -inf};
  bool any = false;
  for (const auto& part : mesh.parts) {
    for (std::size_t at = 0; at + 2 < part.positions.size(); at += 3) {
      // Invariant: the plain mesh frame is NIF (x, z, -y), so NIF y is the negated third component.
      const std::array<double, 3> point{part.positions[at], -static_cast<double>(part.positions[at + 2]),
                                        part.positions[at + 1]};
      for (std::size_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], point[axis]);
        high[axis] = std::max(high[axis], point[axis]);
      }
      any = true;
    }
  }
  if (!any) return std::nullopt;
  return forms::object_bounds_from_extent(low, high);
}

}  // namespace fo4::nif

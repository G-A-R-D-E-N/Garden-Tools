#include <fo4ide/assets/NifCollisionService.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include <fo4/core/error.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/io/sha256.hpp>
#include <fo4/nif/collision/collision.hpp>
#include <fo4/nif/collision/collision_attach.hpp>
#include <fo4/nif/collision/collision_lint.hpp>
#include <fo4/nif/havok/hknp_decode.hpp>
#include <fo4/nif/havok/hknp_encode.hpp>
#include <fo4/nif/havok/hknp_hull.hpp>
#include <fo4/nif/havok/hknp_packfile.hpp>
#include <fo4/nif/nif.hpp>
#include <fo4ide/assets/NifRender.hpp>

namespace fo4ide::assets {
namespace {

namespace fs = std::filesystem;
using fo4::nif::HknpShape;
using fo4::nif::HknpShapeKind;
using fo4::nif::HknpSystem;
using fo4::nif::HknpTriangle;
using fo4::nif::HknpVec3;
using fo4::nif::NifFile;
using fo4::nif::Transform;

constexpr std::uint32_t k_collision_material_crc = 0x064003D4U;
constexpr float k_min_box_half_extent = 0.01f;
constexpr std::uint32_t k_layer_mask = 0xFFU;
constexpr std::uint32_t k_default_collision_layer = 1U;

constexpr std::array<std::string_view, 57> k_default_fo4_layers{{
    "L_UNIDENTIFIED",
    "L_STATIC",
    "L_ANIMSTATIC",
    "L_TRANSPARENT",
    "L_CLUTTER",
    "L_WEAPON",
    "L_PROJECTILE",
    "L_SPELL",
    "L_BIPED",
    "L_TREES",
    "L_PROPS",
    "L_WATER",
    "L_TRIGGER",
    "L_TERRAIN",
    "L_TRAP",
    "L_NONCOLLIDABLE",
    "L_CLOUDTRAP",
    "L_GROUND",
    "L_PORTAL",
    "L_DEBRIS_SMALL",
    "L_DEBRIS_LARGE",
    "L_ACOUSTIC_SPACE",
    "L_ACTORZONE",
    "L_PROJECTILEZONE",
    "L_GASTRAP",
    "L_SHELLCASING",
    "L_TRANSPARENT_SMALL",
    "L_INVISIBLE_WALL",
    "L_TRANSPARENT_SMALL_ANIM",
    "L_CLUTTER_LARGE",
    "L_CHARCONTROLLER",
    "L_STAIRHELPER",
    "L_DEADBIP",
    "L_BIPED_NO_CC",
    "L_AVOIDBOX",
    "L_COLLISIONBOX",
    "L_CAMERASPHERE",
    "L_DOORDETECTION",
    "L_CONEPROJECTILE",
    "L_CAMERA",
    "L_ITEMPICKER",
    "L_LOS",
    "L_PATHINGPICK",
    "L_CUSTOMPICK1",
    "L_FXCOLLIDER",
    "L_SPELLEXPLOSION",
    "L_DROPPINGPICK",
    "L_DEADACTORZONE",
    "L_TRIGGER_FALLINGTRAP",
    "L_NAVCUT",
    "L_CRITTER",
    "L_SPELLTRIGGER",
    "L_LIVING_AND_DEAD_ACTORS",
    "L_DETECTION",
    "L_TRAP_TRIGGER",
    "L_CLUTTER_NOCUT",
    "L_CHARBUMPER",
}};

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        const char la = (ca >= 'A' && ca <= 'Z') ? static_cast<char>(ca - 'A' + 'a') : static_cast<char>(ca);
        const char lb = (cb >= 'A' && cb <= 'Z') ? static_cast<char>(cb - 'A' + 'a') : static_cast<char>(cb);
        if (la != lb) return false;
    }
    return true;
}

std::string_view trimView(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) {
        text.remove_suffix(1);
    }
    return text;
}

template <class Fn>
Result<std::string> guarded(Fn&& fn) {
    try {
        return fn();
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifCollisionFailed", error.parse_message()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"NifCollisionFailed", error.what()});
    }
}

std::string dumpJson(const nlohmann::json& value) {
    return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::vector<char> readBytes(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("cannot open NIF: " + path.string());
    return std::vector<char>((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
}

NifFile parseNif(const std::vector<char>& raw) {
    return fo4::nif::read_nif(std::as_bytes(std::span(raw)));
}

NifFile readNif(const fs::path& path) {
    return parseNif(readBytes(path));
}

std::string digest(const std::vector<char>& raw) {
    return fo4::io::sha256_hex(std::as_bytes(std::span(raw)));
}

void requireSource(const std::vector<char>& raw, const fs::path& path, std::string_view expected) {
    if (expected.empty() || digest(raw) == expected) return;
    throw std::runtime_error("Not saved: " + path.string() +
                             " changed on disk after it was loaded -- reload it before saving");
}

Result<void> requireNif(const fs::path& path, std::string_view label) {
    if (path.empty()) return std::unexpected(Error{"InvalidPath", std::string(label) + " path is empty"});
    if (!fs::is_regular_file(path)) {
        return std::unexpected(Error{"FileNotFound", std::string(label) + " not found: " + path.string()});
    }
    return {};
}

bool isSourceFile(const fs::path& source, const fs::path& target) {
    std::error_code ec;
    if (fs::exists(target, ec) && fs::equivalent(source, target, ec)) return true;
    return fs::weakly_canonical(source, ec) == fs::weakly_canonical(target, ec);
}

Result<void> saveTarget(const fs::path& source, const fs::path& target, bool overwrite,
                        const fs::path& donor = {}) {
    if (auto valid = requireNif(source, "NIF"); !valid) return valid;
    if (target.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    if (isSourceFile(source, target)) {
        return std::unexpected(Error{"NifCollisionRefused",
                                     "Refused: out_nif is the source NIF; choose a Save As path so the source is not overwritten"});
    }
    if (!donor.empty() && isSourceFile(donor, target)) {
        return std::unexpected(Error{"NifCollisionRefused",
                                     "Refused: out_nif is the donor NIF; choose a different Save As path"});
    }
    std::error_code ec;
    if (!overwrite && fs::exists(target, ec)) {
        return std::unexpected(Error{"OutputExists",
                                   "Refusing to replace an existing file without overwrite: " + target.string()});
    }
    return {};
}

void backupExisting(const fs::path& target) {
    std::error_code ec;
    if (!fs::is_regular_file(target, ec)) return;
    auto backup = target;
    backup += ".bak";
    if (!fs::exists(backup, ec)) fs::copy_file(target, backup);
}

struct Verdict {
    std::string text;
    std::set<std::string> failed;
};

Verdict verdictOf(const fs::path& nifPath) {
    const auto json = renderVerifyJson(nifPath);
    if (!json) throw std::runtime_error(json.error().message);
    const auto report = nlohmann::json::parse(*json);
    Verdict verdict{report.at("text").get<std::string>(), {}};
    for (const auto& check : report.at("checks")) {
        const auto failure = check.at("failure").get<std::string>();
        if (!failure.empty()) verdict.failed.insert(check.at("name").get<std::string>() + ": " + failure);
    }
    return verdict;
}

Result<std::string> saved(std::string_view action, const std::vector<std::byte>& bytes, const fs::path& source,
                          const fs::path& target, bool overwrite) {
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    auto staged = fo4::io::StagedFile::create(target);
    staged.write(bytes);
    staged.finish();
    const auto before = verdictOf(source);
    const auto after = verdictOf(staged.path());
    const bool introduced = std::ranges::any_of(
        after.failed, [&before](const std::string& name) { return !before.failed.contains(name); });
    if (introduced) {
        std::move(staged).cancel();
        return std::unexpected(Error{"NifCollisionVerifyFailed",
                                     "RESULT: collision " + std::string(action) +
                                         " FAILED verification; nothing was written\n" + after.text});
    }
    if (!overwrite) {
        if (!std::move(staged).commit_if_absent()) {
            return std::unexpected(Error{"OutputExists",
                                         "Refusing to replace an existing file without overwrite: " + target.string()});
        }
    } else {
        backupExisting(target);
        std::move(staged).commit();
    }
    const std::string status = after.failed.empty() ? "OK" : "PUBLISHED WITH FAILED CHECKS";
    return "RESULT: collision " + std::string(action) + " " + status + " (in-process)\nSaved: " + target.string() +
           "\n" + after.text;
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

std::optional<Transform> relativeTransform(const NifFile& nif, std::uint32_t block, std::uint32_t ancestor) {
    Transform relative;
    std::int32_t current = static_cast<std::int32_t>(block);
    for (std::size_t steps = 0; current >= 0 && steps <= nif.blocks().size(); ++steps) {
        if (static_cast<std::uint32_t>(current) == ancestor) return relative;
        relative = compose(fo4::nif::block_transform(nif, static_cast<std::uint32_t>(current)), relative);
        current = nif.parent(static_cast<std::uint32_t>(current));
    }
    return std::nullopt;
}

std::string_view nodeName(const NifFile& nif, std::int32_t index) {
    if (index < 0 || static_cast<std::size_t>(index) >= nif.nodes().size()) return {};
    return nif.nodes()[static_cast<std::size_t>(index)].name;
}

std::uint32_t nodeBlock(const NifFile& nif, std::string_view name) {
    std::optional<std::uint32_t> found;
    for (const auto& node : nif.nodes()) {
        if (node.name != name) continue;
        if (found) {
            throw std::invalid_argument("more than one node is named '" + std::string(name) +
                                        "'; collision needs a node name that is unique in the NIF");
        }
        found = node.block;
    }
    if (!found) throw std::invalid_argument("no node named '" + std::string(name) + "' in the NIF");
    return *found;
}

std::string hex(std::uint32_t value) {
    static constexpr std::string_view digits = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) out += digits[(value >> static_cast<unsigned>(shift)) & 0xFU];
    return out;
}

nlohmann::json hexList(const std::set<std::uint32_t>& values) {
    auto out = nlohmann::json::array();
    for (const auto value : values) out.push_back(hex(value));
    return out;
}

std::string_view kindName(HknpShapeKind kind) {
    switch (kind) {
        case HknpShapeKind::convex: return "convex";
        case HknpShapeKind::sphere: return "sphere";
        case HknpShapeKind::capsule: return "capsule";
        case HknpShapeKind::scaled_convex: return "scaled_convex";
        case HknpShapeKind::compound: return "compound";
        case HknpShapeKind::compressed_mesh: return "compressed_mesh";
    }
    return "unknown";
}

std::string_view issueName(fo4::nif::CollisionIssue issue) {
    using fo4::nif::CollisionIssue;
    switch (issue) {
        case CollisionIssue::dangling_object: return "dangling_object";
        case CollisionIssue::system_without_object: return "system_without_object";
        case CollisionIssue::body_out_of_range: return "body_out_of_range";
        case CollisionIssue::layer_zero: return "layer_zero";
        case CollisionIssue::bsx_mismatch: return "bsx_mismatch";
        case CollisionIssue::one_child_compound: return "one_child_compound";
        case CollisionIssue::unsupported_shape: return "unsupported_shape";
        case CollisionIssue::unread_atom: return "unread_atom";
        case CollisionIssue::undecodable_system: return "undecodable_system";
    }
    return "unknown";
}

std::size_t vertexCount(const HknpShape& shape) {
    return shape.kind == HknpShapeKind::compressed_mesh ? shape.mesh_vertices.size() : shape.vertices.size();
}

std::size_t triangleCount(const HknpShape& shape) {
    if (shape.kind == HknpShapeKind::compressed_mesh) return shape.mesh_triangles.size();
    std::size_t count = 0;
    for (const auto& face : shape.faces) count += face.size() >= 3 ? face.size() - 2 : 0;
    return count;
}

std::vector<std::string> havokLayerNames(std::span<const fo4::nif::HavokLayerRow> layers) {
    std::vector<fo4::nif::HavokLayerRow> table;
    for (const auto& layer : layers) {
        if (layer.index > k_layer_mask) continue;
        for (auto slot = table.size(); slot <= layer.index; ++slot) {
            table.push_back({static_cast<std::uint32_t>(slot), {}});
        }
        table[layer.index].name = layer.name;
    }
    return fo4::nif::build_havok_layer_names(table);
}

nlohmann::json bodyJson(const HknpSystem& system, std::size_t index, const std::vector<std::string>& layerNames) {
    const auto& body = system.bodies[index];
    std::set<std::uint32_t> crcs{body.resolved_material_crc};
    nlohmann::json shape{{"kind", "unsupported"}, {"class", ""}, {"vertices", 0}, {"triangles", 0}};
    if (body.shape >= 0 && static_cast<std::size_t>(body.shape) < system.shapes.size()) {
        const auto& source = system.shapes[static_cast<std::size_t>(body.shape)];
        shape = {{"kind", kindName(source.kind)}, {"class", source.class_name},
                 {"vertices", vertexCount(source)}, {"triangles", triangleCount(source)}};
        crcs.insert(source.material_crc);
        for (const auto& triangle : source.mesh_triangles) crcs.insert(triangle.material_crc);
    }
    const bool hasMass = body.dynamic && body.motion_index < system.inertias.size();
    const auto layer = body.packed_filter & k_layer_mask;
    return {{"index", index},
            {"motion", body.dynamic ? "dynamic" : "static"},
            {"mass", hasMass ? system.inertias[body.motion_index].mass : 0.0f},
            {"layer", layer},
            {"layerName", layer < layerNames.size() ? layerNames[layer] : std::string{}},
            {"materialCrcs", hexList(crcs)},
            {"shape", shape}};
}

std::vector<fo4::nif::CollisionOwner> ownersOf(const fo4::nif::CollisionBlob& blob) {
    if (!blob.owners.empty()) return blob.owners;
    return {fo4::nif::CollisionOwner{}};
}

nlohmann::json systemJson(const NifFile& nif, const fo4::nif::CollisionBlob& blob,
                          const fo4::nif::CollisionOwner& owner, const std::vector<std::string>& layerNames) {
    nlohmann::json entry{{"block", blob.block},
                         {"owner", owner.owner},
                         {"owned", owner.owner >= 0},
                         {"bodyId", owner.body_id},
                         {"node", std::string(nodeName(nif, owner.target_node))},
                         {"bodies", nlohmann::json::array()},
                         {"constraints", nlohmann::json::array()},
                         {"unsupported", nlohmann::json::array()}};
    try {
        const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
        for (std::size_t i = 0; i < system.bodies.size(); ++i) {
            entry["bodies"].push_back(bodyJson(system, i, layerNames));
        }
        for (const auto& constraint : system.constraints) {
            entry["constraints"].push_back({{"kind", constraint.kind},
                                            {"child", constraint.child_body},
                                            {"parent", constraint.parent_body}});
        }
        for (const auto& unsupported : system.unsupported) {
            entry["unsupported"].push_back({{"class", unsupported.class_name}, {"object", unsupported.object}});
        }
    } catch (const fo4::parse_error& error) {
        entry["error"] = error.parse_message();
    }
    return entry;
}

nlohmann::json infoJson(const NifFile& nif, const std::vector<std::string>& layerNames) {
    auto systems = nlohmann::json::array();
    for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
        for (const auto& owner : ownersOf(blob)) systems.push_back(systemJson(nif, blob, owner, layerNames));
    }
    auto findings = nlohmann::json::array();
    for (const auto& finding : fo4::nif::lint_collision(nif)) {
        findings.push_back({{"issue", issueName(finding.issue)}, {"block", finding.block}});
    }
    return {{"systems", systems}, {"findings", findings}};
}

nlohmann::json transformJson(const Transform& transform) {
    auto rotation = nlohmann::json::array();
    for (const float value : transform.r) rotation.push_back(value);
    return {{"t", {transform.t[0], transform.t[1], transform.t[2]}}, {"r", rotation}, {"s", transform.s}};
}

nlohmann::json flatPoints(const std::vector<HknpVec3>& points) {
    auto out = nlohmann::json::array();
    for (const auto& point : points) {
        out.push_back(point[0]);
        out.push_back(point[1]);
        out.push_back(point[2]);
    }
    return out;
}

nlohmann::json convexTriangles(const HknpShape& shape) {
    auto out = nlohmann::json::array();
    for (const auto& face : shape.faces) {
        for (std::size_t i = 1; i + 1 < face.size(); ++i) {
            out.push_back(face[0]);
            out.push_back(face[i]);
            out.push_back(face[i + 1]);
        }
    }
    return out;
}

nlohmann::json meshTriangles(const HknpShape& shape) {
    auto out = nlohmann::json::array();
    for (const auto& triangle : shape.mesh_triangles) {
        const auto& i = triangle.indices;
        for (const auto index : {i[0], i[1], i[2]}) out.push_back(index);
        if (triangle.quad) {
            for (const auto index : {i[0], i[2], i[3]}) out.push_back(index);
        }
    }
    return out;
}

nlohmann::json geometryJson(const NifFile& nif) {
    auto bodies = nlohmann::json::array();
    auto skipped = nlohmann::json::array();
    for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
        for (const auto& owner : ownersOf(blob)) {
            const auto node = std::string(nodeName(nif, owner.target_node));
            if (owner.target_node < 0) {
                skipped.push_back({{"node", node}, {"kind", "unlinked"}});
                continue;
            }
            const auto world =
                fo4::nif::shape_to_global(nif, nif.nodes()[static_cast<std::size_t>(owner.target_node)].block);
            std::optional<HknpSystem> decoded;
            try {
                decoded = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
            } catch (const fo4::parse_error&) {
                skipped.push_back({{"node", node}, {"kind", "undecodable"}});
                continue;
            }
            if (owner.body_id >= decoded->bodies.size()) {
                skipped.push_back({{"node", node}, {"kind", "unsupported"}});
                continue;
            }
            const auto& body = decoded->bodies[owner.body_id];
            if (body.shape < 0 || static_cast<std::size_t>(body.shape) >= decoded->shapes.size()) {
                skipped.push_back({{"node", node}, {"kind", "unsupported"}});
                continue;
            }
            const auto& shape = decoded->shapes[static_cast<std::size_t>(body.shape)];
            const bool convex = shape.kind == HknpShapeKind::convex;
            if (!convex && shape.kind != HknpShapeKind::compressed_mesh) {
                skipped.push_back({{"node", node}, {"kind", kindName(shape.kind)}});
                continue;
            }
            const auto vertices = convex ? flatPoints(shape.vertices) : flatPoints(shape.mesh_vertices);
            const auto triangles = convex ? convexTriangles(shape) : meshTriangles(shape);
            bodies.push_back({{"node", node},
                              {"motion", body.dynamic ? "dynamic" : "static"},
                              {"transform", transformJson(world)},
                              {"bodyPlacement",
                               {{"t", {body.position[0], body.position[1], body.position[2]}},
                                {"q",
                                 {body.orientation[0], body.orientation[1], body.orientation[2],
                                  body.orientation[3]}}}},
                              {"shapes", nlohmann::json::array({{{"vertices", vertices}, {"triangles", triangles}}})}});
        }
    }
    return {{"bodies", bodies}, {"skipped", skipped}};
}

struct NodeGeometry {
    std::vector<HknpVec3> points;
    std::vector<HknpTriangle> triangles;
};

NodeGeometry nodeGeometry(const NifFile& nif, std::uint32_t node) {
    NodeGeometry out;
    for (const auto& shape : fo4::nif::read_shapes(nif)) {
        const auto relative = relativeTransform(nif, shape.block, node);
        if (!relative) continue;
        const auto base = static_cast<std::uint32_t>(out.points.size());
        for (std::size_t i = 0; i + 2 < shape.verts.size(); i += 3) {
            HknpVec3 point{};
            for (std::size_t row = 0; row < 3; ++row) {
                float value = 0.0f;
                for (std::size_t k = 0; k < 3; ++k) value += relative->r[row * 3 + k] * shape.verts[i + k];
                point[row] = (relative->s * value + relative->t[row]) / fo4::nif::k_hknp_game_units_per_metre;
            }
            if (!std::ranges::all_of(point, [](float value) { return std::isfinite(value); })) {
                throw std::invalid_argument("a shape vertex is not finite; collision needs finite geometry");
            }
            out.points.push_back(point);
        }
        for (std::size_t t = 0; t + 2 < shape.tris.size(); t += 3) {
            out.triangles.push_back({base + shape.tris[t], base + shape.tris[t + 1], base + shape.tris[t + 2]});
        }
    }
    return out;
}

HknpShape boxShape(const std::vector<HknpVec3>& points) {
    HknpVec3 low = points.front();
    HknpVec3 high = low;
    for (const auto& point : points) {
        for (std::size_t k = 0; k < 3; ++k) {
            low[k] = std::min(low[k], point[k]);
            high[k] = std::max(high[k], point[k]);
        }
    }
    HknpVec3 center{};
    HknpVec3 half{};
    for (std::size_t k = 0; k < 3; ++k) {
        center[k] = (low[k] + high[k]) / 2.0f;
        half[k] = std::max((high[k] - low[k]) / 2.0f, k_min_box_half_extent);
    }
    return fo4::nif::make_hknp_box(center, half, k_collision_material_crc);
}

HknpShape meshShape(const NodeGeometry& geometry) {
    HknpShape shape;
    shape.kind = HknpShapeKind::compressed_mesh;
    shape.class_name = "hknpCompressedMeshShape";
    shape.material_crc = k_collision_material_crc;
    shape.mesh_vertices = geometry.points;
    for (const auto& triangle : geometry.triangles) {
        fo4::nif::HknpMeshTriangle mesh;
        mesh.indices = {triangle[0], triangle[1], triangle[2], 0U};
        mesh.material_crc = k_collision_material_crc;
        shape.mesh_triangles.push_back(mesh);
    }
    return shape;
}

std::vector<std::byte> generatedPackfile(const NifFile& nif, const NifCollisionSet& request) {
    if (!std::isfinite(request.massKg) || request.massKg < 0.0) {
        throw std::invalid_argument("body mass must be a finite number of kilograms, and 0 keeps the body static");
    }
    const auto mass = static_cast<float>(request.massKg);
    if (request.massKg > 0.0 && (mass == 0.0f || !std::isfinite(mass))) {
        throw std::invalid_argument(
            "body mass is too small or too large to store as a positive float; 0 keeps the body static");
    }
    const auto geometry = nodeGeometry(nif, nodeBlock(nif, request.node));
    if (geometry.points.empty()) {
        throw std::invalid_argument("node '" + request.node + "' has no shape geometry to build collision from");
    }
    if (request.shape == NifCollisionShape::mesh && request.massKg > 0.0) {
        throw std::invalid_argument("a mesh collision is static only; a body mass needs a box or hull");
    }
    fo4::nif::HknpSystemBody body;
    body.mass = mass;
    body.packed_filter = request.layer.value_or(k_default_collision_layer);
    switch (request.shape) {
        case NifCollisionShape::box: body.shape = boxShape(geometry.points); break;
        case NifCollisionShape::hull:
            body.shape = fo4::nif::make_hknp_hull(geometry.points, geometry.triangles, k_collision_material_crc,
                                                  &body.inertia_orientation);
            break;
        case NifCollisionShape::mesh: body.shape = meshShape(geometry); break;
        case NifCollisionShape::none: throw std::invalid_argument("kind must be box, hull or mesh");
    }
    return fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_system({body}));
}

std::vector<std::byte> setCollision(const NifCollisionSet& request) {
    const auto raw = readBytes(request.nifPath);
    requireSource(raw, request.nifPath, request.expectedSource);
    const auto source = parseNif(raw);
    nodeBlock(source, request.node);
    if (request.fromDonor) {
        const auto donorRaw = readBytes(request.donorPath);
        requireSource(donorRaw, request.donorPath, request.expectedDonorSource);
        const auto donor = parseNif(donorRaw);
        const auto blobs = fo4::nif::read_collision_blobs(donor);
        std::vector<std::pair<const fo4::nif::CollisionBlob*, std::uint32_t>> owned;
        for (const auto& blob : blobs) {
            for (const auto& owner : blob.owners) owned.emplace_back(&blob, owner.body_id);
        }
        if (owned.empty()) throw std::invalid_argument("donor NIF has no collision body to copy");
        const auto choice = request.donorBody.value_or(0);
        if (choice >= owned.size()) {
            throw std::invalid_argument("donor_body " + std::to_string(choice) +
                                        " is out of range: the donor has " + std::to_string(owned.size()) +
                                        " collision bodies");
        }
        return fo4::nif::set_node_collision(source, request.node, owned[choice].first->bytes, owned[choice].second);
    }
    if (request.shape == NifCollisionShape::none) throw std::invalid_argument("kind must be box, hull or mesh");
    return fo4::nif::set_node_collision(source, request.node, generatedPackfile(source, request), 0U);
}

}

Result<std::uint32_t> resolveCollisionLayer(std::string_view text,
                                            std::span<const fo4::nif::HavokLayerRow> layers) {
    const auto trimmed = trimView(text);
    if (trimmed.empty()) {
        return std::unexpected(Error{
            "InvalidCollisionLayer",
            "layer must be a known Havok layer name (e.g. L_STATIC, L_STAIRHELPER) or an integer from 1 to 255"});
    }
    for (const auto& row : layers) {
        if (row.index >= 1U && row.index <= k_layer_mask && equalsIgnoreCase(row.name, trimmed)) {
            return row.index;
        }
    }
    for (std::size_t i = 1; i < k_default_fo4_layers.size(); ++i) {
        if (equalsIgnoreCase(k_default_fo4_layers[i], trimmed)) {
            return static_cast<std::uint32_t>(i);
        }
    }
    bool allDigits = true;
    for (const char ch : trimmed) {
        if (ch < '0' || ch > '9') {
            allDigits = false;
            break;
        }
    }
    if (allDigits) {
        std::uint64_t parsed = 0;
        const auto [ptr, ec] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), parsed);
        if (ec == std::errc{} && ptr == trimmed.data() + trimmed.size() &&
            parsed >= 1U && parsed <= k_layer_mask) {
            return static_cast<std::uint32_t>(parsed);
        }
        return std::unexpected(Error{
            "InvalidCollisionLayer",
            "layer numeric ID '" + std::string(trimmed) + "' is out of range; expected 1 to 255"});
    }
    return std::unexpected(Error{
        "InvalidCollisionLayer",
        "Unknown collision layer '" + std::string(trimmed) +
            "'; pass a Havok layer name such as L_STATIC, L_STAIRHELPER, L_CLUTTER, L_TRANSPARENT, or an integer 1 to 255"});
}

Result<std::string> NifCollisionService::info(const fs::path& nifPath,
                                              std::span<const fo4::nif::HavokLayerRow> layers) const {
    if (auto valid = requireNif(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return guarded([&nifPath, layers] {
        const auto raw = readBytes(nifPath);
        auto json = infoJson(parseNif(raw), havokLayerNames(layers));
        json["source"] = digest(raw);
        return dumpJson(json);
    });
}

Result<std::string> NifCollisionService::geometry(const fs::path& nifPath) const {
    if (auto valid = requireNif(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return guarded([&nifPath] { return dumpJson(geometryJson(readNif(nifPath))); });
}

Result<std::string> NifCollisionService::set(const NifCollisionSet& request) const {
    if (auto valid = saveTarget(request.nifPath, request.outputPath, request.overwrite,
                                request.fromDonor ? request.donorPath : fs::path{});
        !valid) {
        return std::unexpected(valid.error());
    }
    if (request.donorBody && !request.fromDonor) {
        return std::unexpected(Error{"InvalidDonorBody", "donor_body applies only to a donor_nif source"});
    }
    if (request.layer && request.fromDonor) {
        return std::unexpected(Error{"InvalidCollisionLayer", "layer applies only to a kind source"});
    }
    if (request.layer && (*request.layer < 1U || *request.layer > k_layer_mask)) {
        return std::unexpected(Error{"InvalidCollisionLayer", "layer must be between 1 and 255"});
    }
    if (request.fromDonor) {
        if (auto valid = requireNif(request.donorPath, "Donor NIF"); !valid) return std::unexpected(valid.error());
    }
    return guarded([&request] {
        return saved("set", setCollision(request), request.nifPath, request.outputPath, request.overwrite);
    });
}

Result<std::string> NifCollisionService::remove(const fs::path& nifPath, const std::string& node,
                                                const fs::path& outputPath, bool overwrite,
                                                std::string_view expectedSource) const {
    if (auto valid = saveTarget(nifPath, outputPath, overwrite); !valid) return std::unexpected(valid.error());
    return guarded([&] {
        const auto raw = readBytes(nifPath);
        requireSource(raw, nifPath, expectedSource);
        const auto nif = parseNif(raw);
        nodeBlock(nif, node);
        return saved("removed", fo4::nif::remove_node_collision(nif, node), nifPath, outputPath, overwrite);
    });
}

}

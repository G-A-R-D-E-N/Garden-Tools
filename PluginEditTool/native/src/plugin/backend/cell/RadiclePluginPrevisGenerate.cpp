#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <fo4/archive/assets.hpp>
#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/world.hpp>
#include <fo4/core/formid.hpp>
#include <fo4/plugin_core/container.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/visit.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/previs/bake_oc.hpp>
#include <fo4/previs/cdx.hpp>
#include <fo4/previs/csg.hpp>
#include <fo4/previs/precombine_plan.hpp>
#include <fo4/previs/stamp.hpp>
#include <fo4/previs/uvd.hpp>
#include <fo4/previs/uvd_tile_build.hpp>
#include <fo4/nif/nif.hpp>
#include <fo4/nif/collision/physics_nif.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

#include "../../previs/RadiclePluginPrevisAssets.hpp"
#include "../../previs/RadiclePluginPrevisIo.hpp"
#include "../../previs/RadiclePluginPrevisPrep.hpp"
#include "../../previs/RadiclePluginPrevisCdx.hpp"
#include "RadiclePluginPrevisTomeLedger.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {

namespace {

std::shared_ptr<std::mutex> csgMutex(const std::filesystem::path& path) {
    static std::mutex registryMutex;
    static std::map<std::string, std::weak_ptr<std::mutex>> registry;
    auto key = std::filesystem::weakly_canonical(path).generic_string();
#ifdef _WIN32
    key = support::asciiLower(key);
#endif
    std::lock_guard lock(registryMutex);
    auto& entry = registry[key];
    auto mutex = entry.lock();
    if (!mutex) {
        mutex = std::make_shared<std::mutex>();
        entry = mutex;
    }
    return mutex;
}

std::filesystem::path existingFileIgnoringCase(const std::filesystem::path& dir, const std::string& name) {
    std::error_code error;
    if (!std::filesystem::is_directory(dir, error)) return {};
    for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
        if (!it->is_regular_file(error)) continue;
        const auto candidate = it->path().filename().string();
        if (candidate.size() != name.size()) continue;
        bool same = true;
        for (std::size_t index = 0; index < candidate.size() && same; ++index) {
            same = std::tolower(static_cast<unsigned char>(candidate[index])) ==
                   std::tolower(static_cast<unsigned char>(name[index]));
        }
        if (same) return it->path();
    }
    return {};
}

std::uint16_t packedDateToday() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    const auto year = static_cast<std::uint32_t>(std::clamp(local.tm_year + 1900, 2000, 2031));
    const auto month = static_cast<std::uint32_t>(std::clamp(local.tm_mon + 1, 1, 12));
    const auto day = static_cast<std::uint32_t>(std::clamp(local.tm_mday, 1, 31));
    return static_cast<std::uint16_t>(((year - 2000) << 9) | (month << 5) | day);
}

std::uint16_t previsStampForCell(const fo4::env::Environment& env, const fo4::FormKey& key) {
    std::uint16_t stamp = packedDateToday();
    const auto* winner = env.winner(key);
    if (winner == nullptr || winner->record == nullptr) return stamp;
    stamp = std::max(stamp, winner->record->header.timestamp);
    for (const auto& child : env.cell_children(key)) {
        if (child.ref == nullptr || child.ref->record == nullptr) continue;
        if (child.ref->plugin != winner->plugin) continue;
        if (fo4::is_partial_form(*child.ref->record)) continue;
        stamp = std::max(stamp, child.ref->record->header.timestamp);
    }
    return stamp;
}

std::string hex8(std::uint32_t value) {
    char buffer[9]{};
    std::snprintf(buffer, sizeof(buffer), "%08X", value);
    return buffer;
}

bool recordHasSubrecord(const fo4::Plugin& plugin, const fo4::FormKey& key, fo4::Signature signature) {
    const fo4::Record* record = nullptr;
    fo4::visit_records(plugin, [&](const fo4::Record& candidate) {
        if (record != nullptr || candidate.header.signature != fo4::Signature::from_string("CELL") ||
            candidate.form_key != key) {
            return;
        }
        record = &candidate;
    });
    if (record == nullptr) return false;
    return std::ranges::any_of(record->subrecords,
                               [&](const fo4::Subrecord& sub) { return sub.signature == signature; });
}

struct OcObject {
    std::size_t groupIndex{0};
    std::vector<const fo4::previs::PrecombinePlanInstance*> instances;
};

struct OcFile {
    std::uint32_t ocId{0};
    std::vector<OcObject> objects;
};

// Invariant: an interior cell keeps one file per material run with ids 1..n, each model carrying every plan instance.
std::vector<OcFile> ocFilesFromRuns(const fo4::previs::PrecombinePlan& plan,
                                    const std::vector<previs_assets::MaterialRun>& runs) {
    std::vector<OcFile> files;
    files.reserve(runs.size());
    for (std::size_t run = 0; run < runs.size(); ++run) {
        OcFile file;
        file.ocId = static_cast<std::uint32_t>(run + 1);
        for (const auto index : runs[run].groupIndices) {
            OcObject object{index, {}};
            for (const auto& instance : plan.groups[index].instances) object.instances.push_back(&instance);
            file.objects.push_back(std::move(object));
        }
        files.push_back(std::move(file));
    }
    return files;
}

// Invariant: one file per mesh id, one object per model in plan order, so a model shared by several ids keeps one CSG row.
std::vector<OcFile> ocFilesFromGrouping(const fo4::previs::PrecombinePlan& plan,
                                        const fo4::previs::ExteriorGrouping& grouping) {
    std::map<std::string, std::size_t, std::less<>> groupByModel;
    for (std::size_t index = 0; index < plan.groups.size(); ++index) groupByModel[plan.groups[index].model_path] = index;
    std::vector<OcFile> files;
    files.reserve(grouping.groups.size());
    for (const auto& meshGroup : grouping.groups) {
        std::map<std::size_t, OcObject> byGroup;
        for (const auto& member : meshGroup.members) {
            const auto found = groupByModel.find(member.model_path);
            if (found == groupByModel.end()) continue;
            auto& object = byGroup[found->second];
            object.groupIndex = found->second;
            object.instances.push_back(&member.instance);
        }
        if (byGroup.empty()) continue;
        OcFile file;
        file.ocId = meshGroup.mesh_id;
        for (auto& entry : byGroup) file.objects.push_back(std::move(entry.second));
        files.push_back(std::move(file));
    }
    return files;
}

// Constraint: a reference with no bound or a refused model has no mesh id, so it must leave the plan before the CSG, tome and physics are built.
void dropUngroupedInstances(fo4::previs::PrecombinePlan& plan, const fo4::previs::ExteriorGrouping& grouping) {
    for (const auto* members : {&grouping.unbounded, &grouping.refused}) {
        for (const auto& member : *members) {
            for (auto& group : plan.groups) {
                if (group.model_path != member.model_path) continue;
                std::erase_if(group.instances, [&](const fo4::previs::PrecombinePlanInstance& instance) {
                    return instance.reference == member.instance.reference;
                });
            }
        }
    }
    std::erase_if(plan.groups, [](const fo4::previs::PrecombineModelGroup& group) { return group.instances.empty(); });
}

// Constraint: XCRI and CDX rows come from the grouping, so a model prepare refused must leave it too.
void dropUnbakedMembers(fo4::previs::ExteriorGrouping& grouping, const fo4::previs::PrecombinePlan& plan) {
    for (auto& meshGroup : grouping.groups) {
        std::erase_if(meshGroup.members, [&](const fo4::previs::PrecombineMeshMember& member) {
            return std::ranges::none_of(
                plan.groups, [&](const auto& group) { return group.model_path == member.model_path; });
        });
    }
    std::erase_if(grouping.groups, [](const auto& meshGroup) { return meshGroup.members.empty(); });
}

constexpr std::string_view kNoWorldspaceCdxNote = "the exterior cell has no worldspace; no CDX row was written";

bool attachGenerateCompleteness(nlohmann::json& result,
                                const fo4::previs::PrecombinePlan& plan,
                                bool cdxWritten,
                                bool tomeWritten,
                                const std::string& cdxNote) {
    nlohmann::json limitations = nlohmann::json::array();
    std::size_t partial = 0;
    if (plan.skipped.foreign_plugin > 0) {
        limitations.push_back("foreign_plugin_refs:" + std::to_string(plan.skipped.foreign_plugin));
    }
    if (plan.skipped.unresolved_plugin > 0) {
        limitations.push_back("unresolved_plugin_refs:" + std::to_string(plan.skipped.unresolved_plugin));
    }
    if (plan.skipped.rotated_node > 0) {
        limitations.push_back("rotated_node_refs:" + std::to_string(plan.skipped.rotated_node));
        ++partial;
    }
    if (!cdxWritten) {
        limitations.push_back(cdxNote.empty() ? "cdx_row_missing" : cdxNote);
    }
    if (!tomeWritten) {
        limitations.push_back("tome_not_written");
    }
    const bool blocked = limitations.size() > partial;
    result["complete"] = limitations.empty();
    result["ok"] = !blocked;
    if (!limitations.empty()) result["limitations"] = std::move(limitations);
    return blocked;
}

}

Result<nlohmann::json> RadiclePluginBackend::generateCellPrevis(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    const auto cellText = support::stringArgument(arguments, 1);
    const auto sourceName = support::stringArgument(arguments, 2);
    const auto shellText = support::stringArgument(arguments, 3);
    constexpr std::size_t minInstances = 1;
    std::filesystem::path configuredRoot;
    {
        OpLock readLock(*this, OpLock::Mode::Read);
        configuredRoot = previsOutputRoot_;
    }
    bool apply = true, copyTome = false, patchIntoData = configuredRoot.empty();
    support::tryBoolArgument(arguments, 5, apply); support::tryBoolArgument(arguments, 6, copyTome);
    support::tryBoolArgument(arguments, 8, patchIntoData);
    const auto lodTargets =
        arguments.size() > 7 ? fo4::previs::lod_targets_from_json(arguments[7]) : fo4::previs::PrecombineLodTargets{};
    if (patchName.empty() || cellText.empty()) {
        return std::unexpected(Error{"PrevisGenerateArgs", "generate requires patch_plugin and cell"});
    }
    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    std::string winnerName = sourceName;
    fo4::previs::PrecombinePlan plan;
    std::optional<fo4::FormKey> worldspaceKey;
    std::optional<fo4::env::CellGrid> cellGrid;
    std::vector<fo4::previs::CdxRow> cdxRows;
    std::vector<fo4::previs::CdxRow> builtRows;
    std::string cdxNote;
    std::string cdxSource;
    std::optional<fo4::FormKey> clusterRoot;
    double landMinHeight = 0.0;
    try {
        OpLock readLock(*this, OpLock::Mode::Read);
        const auto env = borrowedEnvironment();
        if (env == nullptr) {
            return std::unexpected(Error{"NoEnvironment", "Load an MO2 profile before generating previs."});
        }
        if (winnerName.empty()) {
            const auto winner = support::winningPlugin(plugins_, key);
            if (!winner) return std::unexpected(winner.error());
            winnerName = (*winner)->key.filename();
        }
        auto built = fo4::previs::build_precombine_plan(*env, key, winnerName, minInstances, lodTargets, true);
        if (!built.has_value()) {
            return std::unexpected(Error{
                "PrevisGeneratePlan",
                "Cell is missing or could not be planned; generation needs a cell with placed STAT references."});
        }
        plan = std::move(*built);
        if (plan.grid.has_value()) landMinHeight = fo4::previs::cell_land_min_height(*env, key);
        if (const auto* cellRef = env->winner(key); cellRef != nullptr) {
            const auto decoded = fo4::env::decode_previs_root(*env, *cellRef);
            if (decoded.root.has_value() && *decoded.root != key) clusterRoot = *decoded.root;
        }
        if (apply && clusterRoot.has_value()) {
            return std::unexpected(Error{
                "PrevisGenerateCluster",
                "Cell " + key.to_string() + " shares the previs of cluster root " + clusterRoot->to_string() +
                    "; generating one member of a previs cluster is not supported, so nothing was written."});
        }
        if (const auto summary = fo4::env::describe_cell(*env, key)) {
            worldspaceKey = summary->worldspace;
            cellGrid = summary->grid;
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PrevisGeneratePlan", std::string("planning failed: ") + error.what()});
    }
    if (plan.groups.empty()) {
        return std::unexpected(Error{
            "PrevisGeneratePlan",
            "No STAT model group reaches min_instances in this cell; nothing can be precombined."});
    }
    if (dataDirectory_.empty()) {
        return std::unexpected(Error{"PrevisDataDir", "no Data folder is configured; set one in Settings"});
    }
    std::filesystem::path pluginPath;
    {
        OpLock readLock(*this, OpLock::Mode::Read);
        const auto* loadedPlugin = findPlugin(patchName);
        if (loadedPlugin != nullptr) pluginPath = loadedPlugin->path;
        if (apply) {
            if (loadedPlugin == nullptr) {
                return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded: " + patchName});
            }
            if (const auto refused = previsPatchError(*loadedPlugin)) return std::unexpected(*refused);
        }
    }
    const auto outputRoot = previs_assets::resolveOutputRoot(dataDirectory_, configuredRoot, pluginPath);

    previs_prep::ReadModelBytes readModel;
    std::optional<fo4::previs::ExteriorGrouping> exterior;
    if (plan.grid.has_value()) {
        readModel = previs_assets::archiveModelReader(dataDirectory_);
        std::vector<std::string> missingModels;
        fo4::previs::ExteriorGroupingSources sources;
        sources.land_min_height = landMinHeight;
        std::map<std::string, fo4::previs::ExteriorModelFacts, std::less<>> factsOf;
        const auto factsFor = [&](std::string_view modelPath) -> const fo4::previs::ExteriorModelFacts& {
            const std::string path(modelPath);
            const auto cached = factsOf.find(path);
            if (cached != factsOf.end()) return cached->second;
            const auto bytes = previs_prep::read_model_file(dataDirectory_, path, readModel);
            if (bytes.empty()) missingModels.push_back(path);
            return factsOf.emplace(path, bytes.empty() ? fo4::previs::ExteriorModelFacts{}
                                                       : fo4::previs::exterior_model_facts(bytes)).first->second;
        };
        sources.model_spheres = [&](std::string_view modelPath) { return factsFor(modelPath).spheres; };
        sources.model_traits = [&](std::string_view modelPath) { return factsFor(modelPath).traits; };
        exterior = fo4::previs::group_exterior_instances(plan, sources);
        if (!missingModels.empty()) {
            return std::unexpected(
                Error{"PrevisGenerateMesh", "STAT mesh is missing under the Data folder: " + missingModels.front()});
        }
        dropUngroupedInstances(plan, *exterior);
        if (plan.groups.empty()) {
            return std::unexpected(Error{
                "PrevisGeneratePlan",
                "No placed STAT reference in this exterior cell has a model bound, so nothing can be precombined."});
        }
    }

    const auto patchStem = std::filesystem::path(patchName).stem().string();
    const auto csgPath = outputRoot / (patchStem + " - Geometry.csg");
    const auto mutex = apply ? csgMutex(csgPath) : nullptr;
    std::unique_lock<std::mutex> csgLock;
    if (mutex) csgLock = std::unique_lock<std::mutex>(*mutex);

    std::optional<previs_prep::Prepared> prepared;
    if (apply) {
        const auto existingCsg = readBinaryFile(csgPath);
        std::error_code sizeError;
        if (existingCsg.empty() && std::filesystem::file_size(csgPath, sizeError) > 0 && !sizeError) {
            return std::unexpected(Error{"PrevisGenerateCsg", "the existing geometry container " + csgPath.string() +
                                                                 " could not be read, so it was not replaced"});
        }
        if (!existingCsg.empty()) {
            const auto csgIssues = fo4::previs::validate_csg(existingCsg);
            if (!csgIssues.empty()) {
                return std::unexpected(Error{"PrevisGenerateCsg", "the existing geometry container " + csgPath.string() +
                                                                     " cannot be extended: " + csgIssues.front()});
            }
        }
        auto loaded = previs_prep::prepare(dataDirectory_, plan, readModel ? readModel : previs_assets::archiveModelReader(dataDirectory_), existingCsg);
        if (!loaded) return std::unexpected(Error{"PrevisGenerateMesh", std::move(loaded.error())});
        plan = std::move(loaded->plan);
        prepared = std::move(*loaded);
        if (exterior) dropUnbakedMembers(*exterior, plan);
    }
    const auto csgHash = fo4::previs::csg_file_hash(patchName);
    const auto materials = prepared ? prepared->materials : std::vector<std::string>{};
    const auto cellLow24 = key.local().value() & 0xFFFFFFu;
    const auto cellPrefix = hex8(cellLow24);
    const auto pluginFolder = std::filesystem::path(patchName).filename().string();
    const auto runs = previs_assets::materialRuns(prepared ? &*prepared : nullptr, plan.groups.size());
    const auto ocFiles = exterior ? ocFilesFromGrouping(plan, *exterior) : ocFilesFromRuns(plan, runs);
    const auto materialOf = [&](const OcFile& file) {
        return materials.empty() ? std::string{} : materials[file.objects.front().groupIndex];
    };
    std::vector<std::uint32_t> groupIds(plan.groups.size(), 0);
    std::vector<std::uint32_t> ocIds;
    std::vector<std::filesystem::path> outputs;
    ocIds.reserve(ocFiles.size());
    outputs.reserve(ocFiles.size());
    nlohmann::json groups = nlohmann::json::array();
    for (const auto& file : ocFiles) {
        const auto idText = hex8(file.ocId);
        const auto output = outputRoot / "Meshes" / "PreCombined" / pluginFolder /
                            (cellPrefix + '_' + idText + "_OC.NIF");
        ocIds.push_back(file.ocId);
        outputs.push_back(output);
        std::size_t instances = 0;
        for (const auto& object : file.objects) {
            groupIds[object.groupIndex] = file.ocId;
            instances += object.instances.size();
        }
        groups.push_back({{"ocId", file.ocId},
                          {"ocIdText", idText},
                          {"material", materialOf(file)},
                          {"objects", file.objects.size()},
                          {"instanceCount", instances},
                          {"path", output.string()}});
    }
    std::size_t referenceCount = 0;
    for (const auto& group : plan.groups) referenceCount += group.instances.size();
    if (referenceCount == 0) {
        return std::unexpected(Error{"PrevisGeneratePlan", "the plan produced no XCRI reference pairs"});
    }

    std::uint16_t stamp = 0;
    std::vector<std::string> pluginLoadOrder;
    std::vector<std::filesystem::path> assetRoots;
    {
        OpLock readLock(*this, OpLock::Mode::Read);
        const auto env = borrowedEnvironment();
        if (env == nullptr) {
            return std::unexpected(Error{"NoEnvironment", "The environment was dropped; load the profile again."});
        }
        stamp = previsStampForCell(*env, key);
        pluginLoadOrder.reserve(plugins_.size());
        for (const auto& loaded : plugins_) pluginLoadOrder.push_back(loaded.name);
        assetRoots = assetRootsLowToHigh_;
    }

    auto result = nlohmann::json{{"cell", key.to_string()},
                                 {"plugin", patchName},
                                 {"dryRun", !apply},
                                 {"pcmbStamp", stamp},
                                 {"visiStamp", stamp},
                                 {"meshIds", ocIds.size()},
                                 {"references", referenceCount},
                                 {"groups", groups}};
    result["geometry"] = {{"source", std::string(fo4::previs::k_occluder_geometry_source)},
                          {"container", csgPath.string()},
                          {"readFrom", "planned STAT model shapes decoded from Data, packed into this CSG and addressed "
                                        "by the baked _OC.NIF Shared extras"}};
    result["planSkipped"] = {{"foreignPlugin", plan.skipped.foreign_plugin},
                             {"unresolvedPlugin", plan.skipped.unresolved_plugin},
                             {"rotatedNode", plan.skipped.rotated_node}};
    if (exterior) {
        result["planSkipped"]["unbounded"] = exterior->unbounded.size();
        result["planSkipped"]["refused"] = exterior->refused.size();
    }
    if (!apply) {
        const bool cdxKnownMissing = !plan.interior && !worldspaceKey;
        attachGenerateCompleteness(result, plan, !cdxKnownMissing, true,
                                   cdxKnownMissing ? std::string(kNoWorldspaceCdxNote) : std::string{});
        if (!result.contains("limitations")) {
            result["limitations"] = nlohmann::json::array();
        }
        if (clusterRoot.has_value()) result["limitations"].push_back("previs_cluster_member:" + clusterRoot->to_string());
        result["limitations"].push_back("dry_run_only");
        result["complete"] = false;
        result["ok"] = false;
        return result;
    }

    const auto& models = prepared->models;
    const auto shells = previs_assets::ocShells(
        dataDirectory_, shellText, cellPrefix,
        {std::filesystem::path(winnerName).filename().string(), std::string(key.owner().filename())});
    if (shells.empty()) {
        return std::unexpected(
            Error{"PrevisGenerateShell",
                  shellText.empty()
                      ? "no _OC.NIF template for cell " + cellPrefix + " was found under Data; name the template explicitly"
                      : "could not read the _OC template " + shellText + " as a loose file or from the Data archives"});
    }
    std::vector<std::vector<std::byte>> baked(ocFiles.size());
    std::string usedShell = shells.front().path;

    std::size_t physicsTriangles = 0;
    std::vector<std::array<float, 9>> occluderTriangles;
    const auto physicsMeshes = previs_prep::placed_physics_meshes(plan, models, physicsTriangles, occluderTriangles);

    for (std::size_t run = 0; run < ocFiles.size(); ++run) {
        std::vector<fo4::previs::SharedGeomObjectWrite> objects;
        for (const auto& planned : ocFiles[run].objects) {
            const auto index = planned.groupIndex;
            for (std::size_t shapeIndex = 0; shapeIndex < models[index].shapes.size(); ++shapeIndex) {
                const auto& shape = models[index].shapes[shapeIndex];
                const auto& csgRow = prepared->csg.rows[prepared->csg_row_start[index] + shapeIndex];
                fo4::previs::SharedGeomObjectWrite object;
                object.data_offset = csgRow.data_offset;
                object.vertex_desc = shape.mesh.vertex_desc;
                object.vertex_count = shape.mesh.vertex_count;
                object.triangle_count = csgRow.lod_triangle_count;
                object.records.reserve(planned.instances.size());
                for (const auto* plannedInstance : planned.instances) {
                    const auto& instance = *plannedInstance;
                    fo4::previs::OcPlacement placement;
                    placement.source_nif = models[index].path;
                    placement.xform = fo4::previs::placement_transform_from_euler(
                        instance.transform.x, instance.transform.y, instance.transform.z,
                        instance.transform.rx, instance.transform.ry, instance.transform.rz, instance.scale);
                    object.records.push_back(
                        fo4::previs::record_for_placement(placement, shape.local_center, shape.local_radius));
                }
                objects.push_back(std::move(object));
            }
        }
        const auto firstGroup = ocFiles[run].objects.front().groupIndex;
        std::optional<std::vector<std::byte>> image;
        for (const auto& shell : shells) {
            auto attempt = fo4::previs::bake_oc_shared_objects_image(
                models[firstGroup].nif_bytes, shell.bytes, csgHash, objects);
            if (!attempt.has_value()) continue;
            image = std::move(*attempt);
            usedShell = shell.path;
            break;
        }
        if (!image.has_value()) {
            return std::unexpected(Error{
                "PrevisGenerateBake",
                "Could not bake material " + materialOf(ocFiles[run]) +
                    " into a _OC.NIF that addresses the patch's own geometry; none of the " +
                    std::to_string(shells.size()) + " templates tried for cell " + cellPrefix +
                    " is a measured _OC shell."});
        }
        baked[run] = std::move(*image);
    }

    std::filesystem::path physicsPath;
    std::vector<std::byte> physicsBytes;
    if (physicsTriangles > 0) {
        physicsPath = outputRoot / (cellPrefix + "_Physics.NIF");
        try {
            physicsBytes = fo4::nif::build_physics_nif(cellPrefix + "_Physics", physicsMeshes);
        } catch (const std::exception& error) {
            return std::unexpected(Error{
                "PrevisGeneratePhysics", std::string("the cell physics NIF could not be built: ") + error.what()});
        }
        if (physicsBytes.empty()) {
            return std::unexpected(Error{"PrevisGeneratePhysics", "the cell physics NIF came out empty"});
        }
    }
    auto tomePath = fo4::previs::uvd_tome_path(outputRoot, pluginFolder, cellLow24);
    if (const auto existingTome = existingFileIgnoringCase(tomePath.parent_path(), tomePath.filename().string());
        !existingTome.empty()) {
        tomePath = existingTome;
    }
    previs_prep::TomeRequest tomeRequest;
    tomeRequest.path = tomePath;
    tomeRequest.bodies = physicsMeshes;
    tomeRequest.occluders = std::move(occluderTriangles);
    tomeRequest.copy_vanilla = copyTome;
    const auto vanillaLow24 = key.local().value() & 0xFFFFFFu;
    std::vector<std::string> tomeFolders{std::filesystem::path(winnerName).filename().string()};
    if (const auto ownerFolder = std::filesystem::path(key.owner().filename()).string();
        support::asciiLower(ownerFolder) != support::asciiLower(tomeFolders.front())) {
        tomeFolders.push_back(ownerFolder);
    }
    tomeRequest.vanilla_tome = fo4::previs::uvd_tome_path(dataDirectory_, tomeFolders.front(), vanillaLow24);
    if (copyTome) {
        for (const auto& folder : tomeFolders) {
            auto bytes = previs_assets::readVisTome(dataDirectory_, folder, vanillaLow24, pluginLoadOrder, assetRoots,
                                                    configuredRoot);
            if (!bytes) continue;
            if (bytes->empty()) {
                return std::unexpected(Error{"PrevisGenerateTome", "copy_vanilla_tome: source tome is empty in " + folder});
            }
            tomeRequest.vanilla_tome = fo4::previs::uvd_tome_path(dataDirectory_, folder, vanillaLow24);
            tomeRequest.vanilla_tome_bytes = std::move(*bytes);
            break;
        }
    }
    if (!plan.interior && cellGrid) {
        constexpr float cellSize = 4096.0f;
        const auto minX = static_cast<float>(cellGrid->x) * cellSize;
        const auto minY = static_cast<float>(cellGrid->y) * cellSize;
        tomeRequest.cell_xy = std::array<float, 4>{minX, minY, minX + cellSize, minY + cellSize};
    }
    auto tome = previs_prep::build_tome(tomeRequest);
    if (!tome) return std::unexpected(Error{"PrevisGenerateTome", tome.error()});

    FileTransaction files;
    for (std::size_t run = 0; run < ocFiles.size(); ++run) files.write(outputs[run], std::move(baked[run]));
    const auto csgRows = prepared->csg.rows.size();
    const auto csgSize = prepared->csg.bytes.size();
    files.write(csgPath, std::move(prepared->csg.bytes));
    if (!physicsPath.empty()) files.write(physicsPath, std::move(physicsBytes));

    const nlohmann::json csgWritten = {{"path", csgPath.string()}, {"rows", csgRows}, {"bytes", csgSize}};
    result["materials"] = materials;
    result["shell"] = {{"path", usedShell}, {"autoResolved", shellText.empty()}, {"candidates", shells.size()}};
    nlohmann::json physicsWritten;
    if (!physicsPath.empty()) {
        physicsWritten = {{"path", physicsPath.string()}, {"triangles", physicsTriangles}};
    }
    auto warnings = nlohmann::json::array();
    if (tome->result.copied_vanilla) warnings.push_back("copy_vanilla_tome: reused a shipped cluster tome instead of generating one");
    for (const auto& warning : tome->result.warnings) warnings.push_back(warning);
    if (!warnings.empty()) result["warnings"] = std::move(warnings);
    const bool tomeWritten = tome->result.copied_vanilla || tome->result.objects > 0;
    nlohmann::json uvdWritten;
    if (tome->result.objects > 0) {
        uvdWritten = {{"path", tomePath.string()},
                      {"objects", tome->result.objects},
                      {"culled", tome->result.culled},
                      {"bytes", tome->result.bytes}};
    }
    if (!tomeWritten && patchIntoData) result["warnings"].push_back("no tome was written, so the Data folder's tome for this cell was left as it was");
    nlohmann::json patchedWritten;
    std::optional<std::filesystem::path> dataTarget;
    if (patchIntoData && tomeWritten && !dataDirectory_.empty()) {
        const auto dataTome = fo4::previs::uvd_tome_path(dataDirectory_, pluginFolder, cellLow24);
        const auto existing = existingFileIgnoringCase(dataTome.parent_path(), dataTome.filename().string());
        const auto target = existing.empty() ? dataTome : existing;
        if (support::asciiLower(target.generic_string()) != support::asciiLower(tomePath.generic_string())) {
            dataTarget = target;
        }
        patchedWritten = {{"path", target.string()}, {"bytes", tome->bytes.size()}, {"issues", 0}};
    }
    OpLock lock(*this, OpLock::Mode::Write, {patchName, winnerName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded: " + patchName});
    }
    if (const auto refused = previsPatchError(*patch)) return std::unexpected(*refused);
    const auto* source = findPlugin(winnerName);
    if (source == nullptr) {
        return std::unexpected(Error{"SourcePluginNotLoaded", "Source plugin is not loaded: " + winnerName});
    }
    GeneratedTomeLedger tomeLedger((pluginPath.empty() ? dataDirectory_ : pluginPath.parent_path()) /
                                   (patchStem + " - Generated tomes.json"));
    const auto tomeOrigin = tome->result.copied_vanilla ? TomeOrigin::copied : TomeOrigin::generated;
    if (const auto refused = stageGeneratedTomes(files, tomeLedger, tomePath, dataTarget, tome->bytes, tomeOrigin)) {
        return std::unexpected(Error{"PrevisGenerateTome", *refused});
    }
    try {
        auto mutated = patch->plugin;
        if (auto copied = copyCellOverrideIntoPlugin(mutated, source->plugin, key); !copied) {
            return std::unexpected(copied.error());
        }
        if (fo4::find_record(mutated, key) == nullptr) {
            return std::unexpected(
                Error{"CopyOverrideFailed", "Could not copy CELL override into patch"});
        }
        std::optional<nlohmann::json> cdxWritten;
        const auto loadIndex = [this](const fo4::PluginKey& pluginKey) -> std::optional<std::size_t> {
            for (std::size_t index = 0; index < plugins_.size(); ++index) {
                if (plugins_[index].plugin.key == pluginKey) return index;
            }
            return std::nullopt;
        };
        std::vector<fo4::MasterDescriptor> masters;
        masters.reserve(mutated.header.masters.size() + 1);
        for (const auto& master : mutated.header.masters) masters.push_back({master.key, master.kind});
        const auto patchIndex = loadIndex(mutated.key);
        bool mastersAdded = false;
        std::vector<fo4::PluginKey> requiredOwners;
        requiredOwners.reserve(1 + plan.groups.size());
        if (worldspaceKey) requiredOwners.push_back(worldspaceKey->owner());
        for (const auto& group : plan.groups) {
            for (const auto& instance : group.instances) requiredOwners.push_back(instance.reference.owner());
        }
        for (const auto& owner : requiredOwners) {
            if (owner == mutated.key) continue;
            if (std::ranges::any_of(masters, [&](const auto& master) { return master.key == owner; })) {
                continue;
            }
            const auto ownerIndex = loadIndex(owner);
            const auto* loaded = findPlugin(owner.filename());
            if (!ownerIndex.has_value() || loaded == nullptr) {
                return std::unexpected(Error{
                    "PrevisGenerateMaster",
                    "Reference owner is not loaded: " + std::string(owner.filename())});
            }
            if (patchIndex.has_value() && *patchIndex <= *ownerIndex) {
                return std::unexpected(Error{
                    "MasterOrder",
                    "Master " + std::string(owner.filename()) + " does not load before " + patchName +
                        "; a master must precede the plugin that declares it"});
            }
            masters.push_back(
                {owner, fo4::classify_plugin_kind(loaded->plugin.header.tes4_flags, loaded->plugin.key)});
            mastersAdded = true;
        }
        if (mastersAdded) {
            mutated = fo4::remap_plugin_masters(std::move(mutated), std::move(masters));
            std::vector<fo4::PluginKey> loadOrder;
            loadOrder.reserve(plugins_.size());
            for (const auto& loaded : plugins_) loadOrder.push_back(loaded.plugin.key);
            const bool everyMasterLoaded =
                std::ranges::all_of(mutated.header.masters, [&](const auto& master) {
                    return std::ranges::find(loadOrder, master.key) != loadOrder.end();
                });
            if (everyMasterLoaded) mutated = fo4::sort_plugin_masters(std::move(mutated), loadOrder);
        }
        const auto xcri = exterior ? fo4::previs::xcri_from_exterior_grouping(*exterior, fo4::plugin_form_id_context(mutated))
                                   : fo4::previs::xcri_from_group_ids(plan, groupIds, fo4::plugin_form_id_context(mutated));
        const auto patchContext = fo4::plugin_form_id_context(mutated);
        fo4::previs::StampRequest request{
            .pcmb_stamp = stamp, .visi_stamp = stamp, .xcri = xcri, .rvis_root = std::nullopt};
        if (!plan.interior && !recordHasSubrecord(mutated, key, fo4::Signature::from_string("RVIS"))) {
            request.rvis_root = fo4::encode_plugin_form_id(key, patchContext);
        }
        const auto status = fo4::previs::stamp_cell_previs(mutated, key, request);
        if (status != fo4::previs::StampStatus::ok) {
            return std::unexpected(
                Error{"PrevisGenerateFailed", "Could not write PCMB/VISI/XCRI on the CELL override"});
        }
        setNoPreVisFlag(mutated, key, false);
        const auto patchFolder = patch->path.empty() ? dataDirectory_ : patch->path.parent_path();
        const auto cdxPath = patchFolder / (std::filesystem::path(patchName).stem().string() + ".cdx");
        if (!plan.interior && !worldspaceKey) {
            cdxNote = std::string(kNoWorldspaceCdxNote);
        } else {
            const auto& rowKey = plan.interior ? key : *worldspaceKey;
            const auto grid = plan.interior || !cellGrid
                                  ? 0u
                                  : fo4::previs::encode_cdx_grid(fo4::previs::CdxGrid{cellGrid->x, cellGrid->y});
            std::vector<const fo4::Plugin*> indexOrder{&source->plugin};
            for (const auto& loaded : plugins_) {
                if (!(loaded.plugin.key == source->plugin.key)) indexOrder.push_back(&loaded.plugin);
            }
            auto indexed = findCdxRowsInIndexes(dataDirectory_, indexOrder, mutated, rowKey, grid);
            const auto searched = std::move(indexed.searched);
            cdxRows = std::move(indexed.rows);
            cdxSource = std::move(indexed.source);
            if (exterior) {
                std::erase_if(cdxRows, [](const fo4::previs::CdxRow& row) {
                    return fo4::previs::cdx_kind(row.key) == fo4::previs::k_cdx_kind_exterior_oc;
                });
                std::vector<std::uint32_t> meshIds;
                for (const auto& meshGroup : exterior->groups) meshIds.push_back(meshGroup.mesh_id);
                builtRows = fo4::previs::build_exterior_oc_cdx_rows(
                    fo4::encode_plugin_form_id(rowKey, patchContext).value(),
                    fo4::encode_plugin_form_id(key, patchContext).value(),
                    fo4::previs::CdxGrid{plan.grid->x, plan.grid->y}, meshIds);
                cdxSource = cdxSource.empty() ? std::string("built kind-6 rows") : cdxSource + " and built kind-6 rows";
            }
            if (cdxRows.empty() && builtRows.empty()) {
                cdxNote = "no readable CDX under Data has a row for this cell (" +
                          (searched.empty() ? std::string("no index was readable") : searched) +
                          "); its kind and opaque words are unmeasured, so no row was written";
            }
        }
        const bool cdxStaged = !cdxRows.empty() || !builtRows.empty();
        if (cdxStaged) {
            const auto existingCdx = readCdxFile(cdxPath);
            std::error_code cdxSizeError;
            if (!existingCdx && std::filesystem::file_size(cdxPath, cdxSizeError) > 0 && !cdxSizeError) {
                return std::unexpected(Error{"PrevisGenerateCdx", "the existing CDX " + cdxPath.string() +
                                                                     " could not be read, so it was not replaced"});
            }
            auto file = existingCdx.value_or(fo4::previs::CdxFile{});
            for (const auto& row : cdxRows) fo4::previs::merge_cdx_row(file, row);
            fo4::previs::replace_cdx_rows(file, builtRows);
            auto bytes = fo4::previs::write_cdx(file);
            const auto issues = fo4::previs::validate_cdx(bytes);
            if (!issues.empty()) {
                return std::unexpected(
                    Error{"PrevisGenerateCdx", "merged CDX failed validation: " + issues.front()});
            }
            files.write(cdxPath, std::move(bytes));
            cdxWritten = nlohmann::json{{"path", cdxPath.string()},
                                        {"rows", file.rows.size()},
                                        {"source", cdxSource}};
        }
        if (!cdxNote.empty()) result["warnings"].push_back(cdxNote);
        if (attachGenerateCompleteness(result, plan, cdxStaged, tomeWritten, cdxNote)) {
            return result;
        }
        if (const auto failed = files.commit()) {
            return std::unexpected(Error{"PrevisGenerateWrite", "could not write the previs files: " + *failed});
        }
        stagePluginMutationLocked(*patch, std::move(mutated));
        dropBorrowedEnvironmentOnlyLocked();
        result["csg"] = csgWritten;
        if (!physicsWritten.is_null()) result["physics"] = physicsWritten;
        if (!uvdWritten.is_null()) result["uvd"] = uvdWritten;
        if (!patchedWritten.is_null()) result["patched"] = patchedWritten;
        if (cdxWritten.has_value()) result["cdx"] = *cdxWritten;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PrevisGenerateFailed", error.what()});
    }
    return result;
}

}


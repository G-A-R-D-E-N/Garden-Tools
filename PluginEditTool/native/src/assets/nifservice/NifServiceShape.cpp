#include <fo4ide/assets/NifService.hpp>

#include <fo4/core/error.hpp>
#include <fo4/nif/shape/shape_model_ops.hpp>
#include <fo4/nif/shape/shape_ops.hpp>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "NifServiceInternal.hpp"

namespace fo4ide::assets {

using namespace nif_service_detail;

namespace {

Result<std::string> commitShapeOp(const std::filesystem::path& nifPath, const std::filesystem::path& outputPath,
                                  std::string_view opName, const std::vector<std::byte>& bytes,
                                  const fo4::nif::ShapeOpReport& report, const std::string& detail, bool overwrite) {
    auto verify = writeVerifiedNif(bytes, outputPath, overwrite, nifPath);
    if (!verify) return std::unexpected(verify.error());
    std::string changed;
    for (const auto block : report.changed) changed += (changed.empty() ? "" : ", ") + std::to_string(block);
    std::string skipped;
    for (const auto& entry : report.skipped) skipped += (skipped.empty() ? "" : "; ") + entry;
    std::string warnings;
    for (const auto& entry : report.warnings) warnings += "\nWarning: " + entry;
    const auto counts = "\nVertices: " + std::to_string(report.vertices_before) + " -> " +
        std::to_string(report.vertices_after) + ", triangles: " + std::to_string(report.triangles_before) + " -> " +
        std::to_string(report.triangles_after);
    const auto displacement =
        report.max_error > 0.0f ? "\nMax vertex displacement: " + std::to_string(report.max_error) : std::string{};
    const auto weights = report.vertices_changed > 0
        ? "\nWeights changed on " + std::to_string(report.vertices_changed) + " vertices, largest change " +
            std::to_string(report.max_weight_change)
        : std::string{};
    return "RESULT: shape op " + std::string(opName) + " OK (in-process)\nSaved: " +
        outputPath.string() + "\nChanged blocks: " + (changed.empty() ? "none" : changed) + "\nSkipped: " +
        (skipped.empty() ? "none" : skipped) + warnings + counts + displacement + weights + detail + "\n" + *verify;
}

Result<std::string> shapeOpInProcess(const std::filesystem::path& nifPath, const std::filesystem::path& outputPath,
                                     const fo4::nif::ShapeOpRequest& request, bool overwrite,
                                     std::span<const std::byte> source) {
    std::vector<std::byte> bytes;
    fo4::nif::ShapeOpReport report;
    try {
        bytes = fo4::nif::apply_shape_op(fo4::nif::read_nif(source), request, &report);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifShapeOpFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifShapeOpFailed", ex.what()});
    }
    return commitShapeOp(nifPath, outputPath, fo4::nif::shape_op_name(request.op), bytes, report, {}, overwrite);
}

Result<fo4::nif::ModelOpRequest> modelOpRequest(fo4::nif::ModelOp op, const std::vector<std::uint32_t>& blocks,
                                                const NifModelOpArgs& model) {
    const std::string name = fo4::nif::model_op_name(op);
    if (blocks.size() != 1) {
        return std::unexpected(Error{"InvalidArgument", name + " needs exactly one block in blocks"});
    }
    const auto missing = [&](const char* what) {
        return std::unexpected(Error{"InvalidArgument", name + " needs " + what});
    };
    fo4::nif::ModelOpRequest request;
    request.op = op;
    request.block = blocks[0];
    switch (op) {
        case fo4::nif::ModelOp::extrude_faces:
            if (model.tris.empty() || !model.distance) return missing("tris and distance");
            request.tris = model.tris;
            request.distance = *model.distance;
            break;
        case fo4::nif::ModelOp::bridge_loops:
            if (model.loopA.empty() || model.loopB.empty()) return missing("loop_a and loop_b");
            request.loop_a = model.loopA;
            request.loop_b = model.loopB;
            break;
        case fo4::nif::ModelOp::knife_plane:
            if (!model.normal || !model.offset) return missing("normal and offset");
            request.normal = *model.normal;
            request.offset = *model.offset;
            break;
        case fo4::nif::ModelOp::cut_loop:
            if (model.edges.empty()) return missing("edges");
            request.edges = model.edges;
            break;
        case fo4::nif::ModelOp::bevel_edges:
            if (model.edges.empty() || !model.width) return missing("edges and width");
            request.edges = model.edges;
            request.width = *model.width;
            break;
    }
    return request;
}

Result<std::string> modelOpInProcess(const std::filesystem::path& nifPath, const std::filesystem::path& outputPath,
                                     const fo4::nif::ModelOpRequest& request, bool overwrite,
                                     std::span<const std::byte> source) {
    std::vector<std::byte> bytes;
    fo4::nif::ModelOpReport report;
    try {
        bytes = fo4::nif::apply_model_op(fo4::nif::read_nif(source), request, &report);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifShapeOpFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifShapeOpFailed", ex.what()});
    }
    fo4::nif::ShapeOpReport shaped;
    shaped.changed = {request.block};
    shaped.vertices_before = report.vertices_before;
    shaped.vertices_after = report.vertices_after;
    shaped.triangles_before = report.triangles_before;
    shaped.triangles_after = report.triangles_after;
    const auto detail = request.op == fo4::nif::ModelOp::knife_plane
        ? "\nKnife pieces: " + std::to_string(report.triangles_added) + " added, " +
            std::to_string(report.degenerate_dropped) + " zero-area dropped"
        : std::string{};
    return commitShapeOp(nifPath, outputPath, fo4::nif::model_op_name(request.op), bytes, shaped, detail, overwrite);
}

}

Result<std::string> NifService::shapeOp(const std::filesystem::path& nifPath,
                                        const std::filesystem::path& outputPath,
                                        std::string_view op,
                                        std::vector<std::uint32_t> blocks,
                                        float creaseDegrees,
                                        bool overwrite,
                                        float ratio,
                                        std::uint32_t maxInfluences,
                                        float pruneThreshold,
                                        std::optional<std::uint32_t> sourceBlock,
                                        const NifModelOpArgs& model,
                                        const std::filesystem::path& expectedPath,
                                        std::string_view expectedSource) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    std::vector<char> raw;
    try {
        raw = readFile(nifPath);
        if (!expectedSource.empty()) {
            const auto& sourcePath = expectedPath.empty() ? nifPath : expectedPath;
            std::error_code ec;
            const bool sameFile = sourcePath == nifPath || std::filesystem::equivalent(sourcePath, nifPath, ec);
            const auto checked = sameFile ? raw : readFile(sourcePath);
            if (auto unchanged = requireUnchangedSource(sourcePath, std::as_bytes(std::span(checked)), expectedSource); !unchanged)
                return std::unexpected(unchanged.error());
        }
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
    if (outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    if (const auto modelOp = fo4::nif::parse_model_op(op)) {
        auto request = modelOpRequest(*modelOp, blocks, model);
        if (!request) return std::unexpected(request.error());
        if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
        return modelOpInProcess(nifPath, outputPath, *request, overwrite, std::as_bytes(std::span(raw)));
    }
    const auto parsed = fo4::nif::parse_shape_op(op);
    if (!parsed) {
        return std::unexpected(Error{"InvalidShapeOp", "Unknown shape op '" + std::string(op) +
            "'. Valid ops: recalc_normals, recalc_tangents, flip_normals, flip_winding, apply_transform, refresh_bounds, weld_vertices, remove_degenerate_triangles, remove_unused_vertices, simplify, sanitize, normalize_weights, limit_influences, prune_weights, copy_weights, extrude_faces, bridge_loops, knife_plane, cut_loop, bevel_edges"});
    }
    if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
    return shapeOpInProcess(nifPath, outputPath,
                            fo4::nif::ShapeOpRequest{*parsed, std::move(blocks), creaseDegrees, ratio, maxInfluences,
                                                     pruneThreshold, sourceBlock},
                            overwrite, std::as_bytes(std::span(raw)));
}

}

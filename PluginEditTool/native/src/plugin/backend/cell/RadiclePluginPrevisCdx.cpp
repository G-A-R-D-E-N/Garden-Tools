#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <fo4/core/formid.hpp>
#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/subrecord_ops.hpp>
#include <fo4/plugin_core/visit.hpp>
#include <fo4/previs/cdx.hpp>
#include <fo4/previs/xcri.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "../../previs/RadiclePluginPrevisCdx.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {

namespace {

nlohmann::json cdxCellRow(const fo4::FormKey& key, const char* status, const std::string& detail,
                          const std::string& source = {}) {
    nlohmann::json row = {{"cell", key.to_string()}, {"status", status}};
    if (!detail.empty()) row["detail"] = detail;
    if (!source.empty()) row["source"] = source;
    return row;
}

std::vector<std::uint32_t> patchCellMeshIds(const fo4::Plugin& plugin, const fo4::FormKey& key) {
    std::vector<std::uint32_t> ids;
    fo4::visit_records(plugin, [&](const fo4::Record& record) {
        if (record.header.signature != fo4::Signature::from_string("CELL") || record.form_key != key) return;
        if (const auto* xcri = fo4::find_subrecord(record, fo4::Signature::from_string("XCRI"))) {
            ids = fo4::previs::parse_xcri_bytes(xcri->data).mesh_ids;
        }
    });
    return ids;
}

}

Result<nlohmann::json> RadiclePluginBackend::buildPrevisCdx(const nlohmann::json& arguments) {
    const auto patchName = support::stringArgument(arguments, 0);
    if (patchName.empty()) {
        return std::unexpected(Error{"PrevisCdxArgs", "build CDX requires patch_plugin"});
    }
    std::vector<fo4::FormKey> requested;
    if (arguments.is_array() && arguments.size() > 1 && arguments[1].is_array()) {
        for (const auto& item : arguments[1]) {
            if (!item.is_string()) return std::unexpected(Error{"InvalidFormKey", "cell must be a FormKey string"});
            auto key = support::formKeyArgument(item.get<std::string>());
            if (!key) return std::unexpected(key.error());
            requested.push_back(*key);
        }
    }
    bool apply = true;
    support::tryBoolArgument(arguments, 2, apply);

    OpLock lock(*this, OpLock::Mode::Read);
    const auto env = borrowedEnvironment();
    if (env == nullptr) {
        return std::unexpected(Error{"NoEnvironment", "Load a load order before building a CDX."});
    }
    const auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded: " + patchName});
    }
    if (apply) {
        if (const auto refused = previsPatchError(*patch)) return std::unexpected(*refused);
    }
    if (dataDirectory_.empty()) {
        return std::unexpected(Error{"PrevisDataDir", "no Data folder is configured; set one in Settings"});
    }

    if (requested.empty()) {
        fo4::visit_records(patch->plugin, [&](const fo4::Record& record) {
            if (record.header.signature != fo4::Signature::from_string("CELL")) return;
            if (fo4::find_subrecord(record, fo4::Signature::from_string("XCRI"))) requested.push_back(record.form_key);
        });
    }

    std::vector<const fo4::Plugin*> indexOrder;
    for (auto it = plugins_.rbegin(); it != plugins_.rend(); ++it) {
        if (!(it->plugin.key == patch->plugin.key)) indexOrder.push_back(&it->plugin);
    }

    const auto patchFolder = patch->path.empty() ? dataDirectory_ : patch->path.parent_path();
    const auto cdxPath = patchFolder / (std::filesystem::path(patchName).stem().string() + ".cdx");
    const auto existingCdx = readCdxFile(cdxPath);
    std::error_code sizeError;
    if (!existingCdx && std::filesystem::file_size(cdxPath, sizeError) > 0 && !sizeError) {
        return std::unexpected(Error{"PrevisBuildCdx", "the existing CDX " + cdxPath.string() +
                                                          " could not be read, so it was not replaced"});
    }
    auto file = existingCdx.value_or(fo4::previs::CdxFile{});

    nlohmann::json cells = nlohmann::json::array();
    std::size_t written = 0;
    std::size_t missing = 0;
    for (const auto& key : requested) {
        try {
            const auto summary = fo4::env::describe_cell(*env, key);
            if (!summary) {
                cells.push_back(cdxCellRow(key, "missing", "the cell is not in the loaded load order"));
                ++missing;
                continue;
            }
            if (!summary->interior && !summary->worldspace) {
                cells.push_back(cdxCellRow(key, "missing", "the exterior cell has no worldspace; no CDX row can be keyed"));
                ++missing;
                continue;
            }
            const auto& rowKey = summary->interior ? key : *summary->worldspace;
            const auto grid = summary->interior || !summary->grid
                                  ? 0u
                                  : fo4::previs::encode_cdx_grid(
                                        fo4::previs::CdxGrid{summary->grid->x, summary->grid->y});
            auto indexed = findCdxRowsInIndexes(dataDirectory_, indexOrder, patch->plugin, rowKey, grid);
            std::vector<fo4::previs::CdxRow> builtRows;
            if (!summary->interior && summary->grid) {
                const auto meshIds = patchCellMeshIds(patch->plugin, key);
                if (!meshIds.empty()) {
                    std::erase_if(indexed.rows, [](const fo4::previs::CdxRow& row) {
                        return fo4::previs::cdx_kind(row.key) == fo4::previs::k_cdx_kind_exterior_oc;
                    });
                    const auto patchContext = fo4::plugin_form_id_context(patch->plugin);
                    builtRows = fo4::previs::build_exterior_oc_cdx_rows(
                        fo4::encode_plugin_form_id(rowKey, patchContext).value(),
                        fo4::encode_plugin_form_id(key, patchContext).value(),
                        fo4::previs::CdxGrid{summary->grid->x, summary->grid->y}, meshIds);
                    indexed.source = indexed.source.empty() ? std::string("built kind-6 rows")
                                                            : indexed.source + " and built kind-6 rows";
                }
            }
            if (indexed.rows.empty() && builtRows.empty()) {
                cells.push_back(cdxCellRow(
                    key, "missing",
                    "no readable CDX under Data has a row for this cell (" +
                        (indexed.searched.empty() ? std::string("no index was readable") : indexed.searched) +
                        "); its kind and opaque words are unmeasured, so no row was written"));
                ++missing;
                continue;
            }
            for (const auto& row : indexed.rows) fo4::previs::merge_cdx_row(file, row);
            fo4::previs::replace_cdx_rows(file, builtRows);
            cells.push_back(cdxCellRow(key, "written", {}, indexed.source));
            ++written;
        } catch (const std::exception& error) {
            cells.push_back(cdxCellRow(key, "missing", error.what()));
            ++missing;
        }
    }

    nlohmann::json result = {{"patch", patchName},
                             {"applied", apply && written > 0},
                             {"cellCount", requested.size()},
                             {"written", written},
                             {"missing", missing},
                             {"cells", std::move(cells)}};
    if (!apply || written == 0) return result;

    auto bytes = fo4::previs::write_cdx(file);
    const auto issues = fo4::previs::validate_cdx(bytes);
    if (!issues.empty()) {
        return std::unexpected(Error{"PrevisBuildCdx", "built CDX failed validation: " + issues.front()});
    }
    const auto rowCount = file.rows.size();
    if (!writeBinaryFile(cdxPath, bytes)) {
        return std::unexpected(Error{"PrevisBuildCdx", "could not write " + cdxPath.string()});
    }
    result["cdx"] = {{"path", cdxPath.string()}, {"rows", rowCount}};
    return result;
}

}

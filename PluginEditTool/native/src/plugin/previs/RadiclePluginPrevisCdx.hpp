#pragma once

// Constraint: generate and build-CDX share one lookup, so a row is copied the same way from the same index order.

#include "RadiclePluginPrevisIo.hpp"

#include <fo4/core/formid.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/previs/cdx.hpp>

#include <cstdint>
#include <exception>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace fo4ide::plugin {

struct CdxRowLookup {
    std::vector<fo4::previs::CdxRow> rows;
    std::string source;
    std::string searched;
};

// Invariant: the first plugin in `order` whose <stem>.cdx under dataDirectory has a row for the cell supplies every row; opaque words are copied, never synthesised.
inline CdxRowLookup findCdxRowsInIndexes(const std::filesystem::path& dataDirectory,
                                         std::span<const fo4::Plugin* const> order,
                                         const fo4::Plugin& patch,
                                         const fo4::FormKey& rowKey,
                                         std::uint32_t grid) {
    CdxRowLookup out;
    for (const auto* indexPlugin : order) {
        const auto stem = std::filesystem::path(indexPlugin->key.filename()).stem().string();
        const auto file = readCdxFile(dataDirectory / (stem + ".cdx"));
        if (!file) continue;
        std::uint32_t formValue = 0;
        try {
            formValue = fo4::encode_plugin_form_id(rowKey, fo4::plugin_form_id_context(*indexPlugin)).value();
        } catch (const std::exception&) {
            continue;
        }
        if (!out.searched.empty()) out.searched += ", ";
        out.searched += stem + ".cdx";
        fo4::previs::CdxCellKey lookup;
        lookup.grid = grid;
        lookup.form = formValue;
        const auto found = fo4::previs::find_cdx_rows(*file, lookup);
        if (found.empty()) continue;
        const auto patchForm = fo4::encode_plugin_form_id(rowKey, fo4::plugin_form_id_context(patch)).value();
        for (const auto& row : found) {
            out.rows.push_back(fo4::previs::CdxRow{row.key, patchForm, row.value, row.extra});
        }
        out.source = stem + ".cdx";
        break;
    }
    return out;
}

}  // namespace fo4ide::plugin

#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include "../common/RadiclePluginSupport.hpp"

#include <exception>
#include <filesystem>
#include <string>
#include <system_error>

#include <fo4/plugin/text_export.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4ide/core/ProtectedWriteName.hpp>
#include <fo4ide/tools/GameWriteGuard.hpp>

namespace fo4ide::plugin {
namespace {

std::filesystem::path textUtf8Path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

}

Result<nlohmann::json> RadiclePluginBackend::exportPluginText(const nlohmann::json& arguments) {
    const auto name = support::stringArgument(arguments, 0);
    const auto outputText = support::stringArgument(arguments, 1);
    if (name.empty()) return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    if (outputText.empty()) return std::unexpected(Error{"OutputMissing", "output_dir is empty"});
    bool schemaLabels = false;
    if (arguments.is_array() && arguments.size() > 2 && !arguments[2].is_null() &&
        !support::tryBoolArgument(arguments, 2, schemaLabels)) {
        return std::unexpected(Error{"InvalidSchemaLabelsFlag", "schema_labels must be boolean"});
    }
    const auto requested = textUtf8Path(outputText);
    if (!requested.is_absolute()) {
        return std::unexpected(Error{"OutputNotAbsolute", "output_dir must be an absolute folder path: " + outputText});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(name);
    if (loaded == nullptr) return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + name});
    std::error_code canonicalEc;
    const auto target = std::filesystem::weakly_canonical(requested, canonicalEc);
    if (canonicalEc || target.empty()) {
        return std::unexpected(Error{"OutputPathInvalid", "output_dir cannot be resolved: " + outputText});
    }
    if (!dataDirectory_.empty()) {
        std::error_code dataEc;
        const auto dataDir = std::filesystem::weakly_canonical(dataDirectory_, dataEc);
        if (dataEc || dataDir.empty() || fo4ide::tools::isPathInsideDirectory(target, dataDir)) {
            return std::unexpected(Error{"SavePathNotAllowed",
                                         "Refusing to export into the game Data folder: " + outputText});
        }
    }
    try {
        const auto written = fo4::export_plugin_text(loaded->plugin, target, fo4::TextExportOptions{schemaLabels});
        return nlohmann::json("Exported '" + loaded->name + "' to '" + written.string() +
                              "'. The plugin itself was not changed.");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TextExportFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::importPluginText(const nlohmann::json& arguments) {
    const auto textDirText = support::stringArgument(arguments, 0);
    const auto outputText = support::stringArgument(arguments, 1);
    if (textDirText.empty()) return std::unexpected(Error{"SourceMissing", "text_dir is empty"});
    if (outputText.empty()) return std::unexpected(Error{"OutputMissing", "output_path is empty"});
    bool overwrite = false;
    if (arguments.is_array() && arguments.size() > 2 && !arguments[2].is_null() &&
        !support::tryBoolArgument(arguments, 2, overwrite)) {
        return std::unexpected(Error{"InvalidOverwriteFlag", "overwrite must be boolean"});
    }

    const auto textDir = textUtf8Path(textDirText);
    std::error_code statEc;
    if (!std::filesystem::is_directory(textDir, statEc)) {
        return std::unexpected(Error{"SourceNotFound", "Text folder not found: " + textDirText});
    }
    const auto requested = textUtf8Path(outputText);
    if (!requested.is_absolute()) {
        return std::unexpected(Error{"OutputNotAbsolute", "output_path must be an absolute file path: " + outputText});
    }
    const auto fileName = requested.filename().string();
    if (const auto denied = core::protectedWriteName(fileName)) {
        return std::unexpected(Error{"SavePathNotAllowed", "Refusing to write " + outputText + ": " + *denied});
    }
    const auto lowerName = support::asciiLower(fileName);
    if (!lowerName.ends_with(".esp") && !lowerName.ends_with(".esm") && !lowerName.ends_with(".esl")) {
        return std::unexpected(Error{"SavePathNotAllowed", "output_path must be a .esp, .esm or .esl file: " + outputText});
    }
    if (support::officialPluginName(fileName)) {
        return std::unexpected(Error{"SavePathNotAllowed",
                                     "Refusing to write an official or Creation Club plugin name: " + fileName});
    }

    std::filesystem::path output;
    {
        OpLock lock(*this, OpLock::Mode::Read);
        const auto allowed = allowedSavePath(requested);
        if (!allowed) {
            return std::unexpected(Error{
                "SavePathNotAllowed",
                "Refusing to write: output must be a .esp/.esm/.esl inside a directory hosting a trusted, editable loaded plugin: " +
                    outputText});
        }
        for (const auto& loaded : plugins_) {
            std::error_code loadedEc;
            const auto loadedPath = std::filesystem::weakly_canonical(loaded.path, loadedEc);
            if (!loadedEc && loadedPath == *allowed) {
                return std::unexpected(Error{"OutputIsLoadedPlugin",
                                             "Refusing to overwrite a loaded plugin's file: " + outputText});
            }
        }
        output = *allowed;
    }
    std::error_code existsEc;
    if (std::filesystem::exists(output, existsEc) && !overwrite) {
        return std::unexpected(Error{"OutputExists", "Output file exists; pass overwrite=true to replace it: " + outputText});
    }

    try {
        const auto plugin = fo4::import_plugin_text(textDir);
        fo4::write_plugin_file(plugin, output);
        std::error_code sizeEc;
        const auto size = std::filesystem::file_size(output, sizeEc);
        return nlohmann::json("Rebuilt '" + output.string() + "' from '" + textDirText + "'" +
                              (sizeEc ? std::string{} : " (" + std::to_string(size) + " bytes)") +
                              ". Open it with open_plugin to edit it.");
    } catch (const std::exception& error) {
        return std::unexpected(Error{"TextImportFailed", error.what()});
    }
}

}

#pragma once

#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <fo4/plugin_core/container.hpp>

#include <nlohmann/json.hpp>

#include <string_view>

namespace fo4ide::plugin {

bool isArmorModelField(std::string_view field);

Result<fo4::FormKey> createArmorLocked(fo4::Plugin& mutated, const nlohmann::json& payload);
Result<fo4::FormKey> createArmorAddonLocked(fo4::Plugin& mutated, const nlohmann::json& payload);

}

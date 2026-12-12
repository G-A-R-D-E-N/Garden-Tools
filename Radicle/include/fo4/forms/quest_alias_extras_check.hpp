#pragma once

#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin_core/container.hpp"

#include <optional>
#include <span>
#include <string>

namespace fo4::forms {

std::optional<std::string> quest_alias_extras_unrepresentable(std::span<const Subrecord> members,
                                                              const Plugin& plugin,
                                                              const ConflictGraph& graph);

}

#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>

namespace fo4::env {
class Environment;
}

namespace fo4::checks {

// Invariant: `plugin` indexes env.plugins(); the reply holds "rows" (one hazard each) and "warnings".
nlohmann::json scan_runtime_hazards(const env::Environment& env, std::size_t plugin);

}  // namespace fo4::checks

#pragma once

#include "fo4/plugin/mod_project.hpp"

namespace fo4::patch {

// Constraint: writes nothing when request.dry_run is set; request.from is read from disk.
mod::ModProjectReport add_mod_override(const mod::ModProjectRequest& request);

}  // namespace fo4::patch

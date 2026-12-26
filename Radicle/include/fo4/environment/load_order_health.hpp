#pragma once

#include "fo4/environment/environment.hpp"

#include <span>
#include <string>

namespace fo4::env {

// Requires: writable is empty (every plugin is writable) or has one flag per plugin; a read-only plugin is not cleaning-scanned and does not count toward the ESL totals.
// Invariant: result is {Plugins[{Name,LoadOrder,Kind ESL|ESM|ESP,Light,Writable,WriteNote,EslVerdict,EslReason,NativeRecords,OutOfRange,Capacity,Error,Itm,Udr,DeletedNavmeshes,DeletedRecords}], Totals{Plugins,AlreadyLight,Full,Eligible,NeedsCompaction,Cannot,Itm,Udr,DeletedNavmeshes}}; the cleaning fields are null when not scanned.
std::string load_order_health_json(const Environment& env, std::span<const bool> writable);

}  // namespace fo4::env

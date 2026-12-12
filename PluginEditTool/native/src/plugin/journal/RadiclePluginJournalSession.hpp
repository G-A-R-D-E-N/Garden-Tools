#pragma once

#include <fo4/plugin/journal.hpp>

#include <system_error>

namespace fo4ide::plugin::detail {

using namespace fo4::journal;

#ifdef FO4IDE_TEST_HOOKS
using JournalTimestampHook = std::error_code (*)();
void setJournalTimestampHook(JournalTimestampHook hook);
#endif

}

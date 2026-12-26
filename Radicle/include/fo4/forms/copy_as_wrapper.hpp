#pragma once

#include "fo4/plugin_core/container.hpp"

#include <optional>
#include <string_view>

namespace fo4::localization {
struct LocalizationTables;
}

namespace fo4::forms {

enum class WrapperCopyStatus {
  wrapped,
  source_missing,
  nested_source,
  unsupported_signature,
  override_failed,
  leveled_list_failed,
  editor_id_unchanged,
};

struct WrapperCopyResult {
  WrapperCopyStatus status{WrapperCopyStatus::source_missing};
  FormKey copy{};
  FormKey wrapper{};
};

WrapperCopyResult copy_record_as_wrapper(
    Plugin& destination,
    const Plugin& source,
    const FormKey& record,
    std::optional<std::string_view> copy_editor_id = std::nullopt,
    const localization::LocalizationTables* source_strings = nullptr);

}  // namespace fo4::forms

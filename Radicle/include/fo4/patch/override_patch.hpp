#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::patch {

class OverridePatchError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct MergedPatchContest {
  FormKey key;
  Signature signature{};
  std::size_t winner{0};
};

struct MergedPatchPlan {
  std::size_t source_count{0};
  std::vector<MergedPatchContest> contested;
};

struct OverridePatchApplied {
  std::size_t forwarded{0};
  std::vector<std::string> failures;
};

// Constraint: an empty selection means every plugin of env except patch_name; fewer than two sources throws OverridePatchError.
MergedPatchPlan plan_merged_patch(const env::Environment& env,
                                  std::span<const std::string> selected,
                                  std::string_view patch_name);

// Invariant: each contested record is copied as an override of its selected winner; a record already in the patch is kept.
OverridePatchApplied apply_merged_patch(const env::Environment& env, const MergedPatchPlan& plan, Plugin& patch);

// Constraint: own wins over the environment; the lookup holds a reference to own, which must outlive it and must not be moved from.
FormLinkTypeLookup environment_type_lookup(const env::Environment& env, const Plugin& own);

// Constraint: rejects a source record whose COED owner types disagree between source/env and destination.
void validate_copy_owner_types(const env::Environment& env,
                               const Plugin& destination,
                               const Plugin& source,
                               const FormKey& record_key);

struct RevertFilter {
  std::string signature;
  std::optional<FormKey> component;
};

struct RevertCandidate {
  FormKey key;
  Signature signature{};
  std::size_t prior{0};
  std::string editor_id;
};

struct RevertPlan {
  std::size_t overrides_found{0};
  std::size_t skipped{0};
  std::vector<RevertCandidate> reverts;
};

// Constraint: only a record where bad_plugin wins, after an earlier version, is a candidate; it is restored from the version directly below bad_plugin's.
RevertPlan plan_revert_overrides(const env::Environment& env, std::string_view bad_plugin, const RevertFilter& filter);

OverridePatchApplied apply_revert_overrides(const env::Environment& env, const RevertPlan& plan, Plugin& patch);

}  // namespace fo4::patch

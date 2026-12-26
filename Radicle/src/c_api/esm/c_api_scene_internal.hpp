#pragma once

#include "../core/c_api_env_internal.hpp"
#include "c_api_forms_internal.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"

namespace radicle_c_scene_detail {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

template <typename Fn>
radicle_status catch_scene_domain_errors(Fn&& fn) {
  try {
    return fn();
  } catch (const fo4::schema::FormLinkFieldError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::schema::ScalarError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const fo4::FormIdError& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  }
}

inline radicle_status map_scene_group(fo4::SubrecordGroupMutationStatus status, const char* range_msg) {
  switch (status) {
    case fo4::SubrecordGroupMutationStatus::updated:
    case fo4::SubrecordGroupMutationStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::SubrecordGroupMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::SubrecordGroupMutationStatus::index_out_of_range:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, range_msg);
    case fo4::SubrecordGroupMutationStatus::subrecord_missing:
      return fail(RADICLE_STATUS_INTERNAL_ERROR, "scene edit reported a missing subrecord");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown scene mutation status");
}

inline radicle_status map_scene_scalar(fo4::ScalarMutationStatus status, const char* missing_msg) {
  switch (status) {
    case fo4::ScalarMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::ScalarMutationStatus::subrecord_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, missing_msg);
    default:
      return RADICLE_STATUS_OK;
  }
}

inline radicle_status map_scene_link(fo4::FormLinkFieldMutationStatus status, const char* missing_msg) {
  switch (status) {
    case fo4::FormLinkFieldMutationStatus::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case fo4::FormLinkFieldMutationStatus::record_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scene link path does not apply to this record type");
    case fo4::FormLinkFieldMutationStatus::subrecord_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, missing_msg);
    default:
      return RADICLE_STATUS_OK;
  }
}

}

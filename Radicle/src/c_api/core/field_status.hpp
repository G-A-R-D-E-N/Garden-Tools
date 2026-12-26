#pragma once

#include "c_api_env_internal.hpp"

#include "fo4/localization/strings.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"

#include <stdexcept>

namespace radicle_c_env_detail {

inline radicle_status map_status(fo4::FieldStatus status) {
  using Status = fo4::FieldStatus;
  switch (status) {
    case Status::ok:
      return RADICLE_STATUS_OK;
    case Status::record_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    case Status::record_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path does not apply to this record type");
    case Status::unknown_path:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown field path");
    case Status::wrong_kind:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this call does not handle that kind of field path");
    case Status::occurrence_missing:
      return fail(RADICLE_STATUS_NOT_FOUND,
                  "record has no such field occurrence, or the field is outside its supported payload layout");
    case Status::index_out_of_range:
      return fail(RADICLE_STATUS_NOT_FOUND, "index is out of range");
    case Status::target_type_mismatch:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "target record type is not allowed in this list");
    case Status::boundary_unavailable:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this list cannot be inserted into here");
    case Status::would_empty:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "removing the last element would empty the array");
    case Status::next_alias_id_too_low:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "QUST Next Alias ID must stay above every existing alias ID");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown field status");
}

template <class Fn>
radicle_status checked(const char* what, Fn&& fn) {
  return guarded(what, [&] {
    try {
      return fn();
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::FormLinkListError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::CountedArrayError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::SubrecordGroupError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::localization::StringTableError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // namespace radicle_c_env_detail

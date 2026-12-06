#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_effect_record radicle_effect_record;

/* Invariant: strings stay valid until radicle_effect_record_free; links stay valid while env lives. */
typedef struct radicle_effect_record_info {
  const char* signature;
  const char* editor_id;
  size_t field_count;
  size_t link_count;
  size_t text_count;
} radicle_effect_record_info;

/* Invariant: values holds count doubles; scalars have count 1, vectors flatten in file order, absent optionals omit. */
typedef struct radicle_effect_field {
  const char* name;
  const double* values;
  size_t count;
} radicle_effect_field;

/* Invariant: key is null when the record stores a null FormID; a name repeats once per entry for list members. */
typedef struct radicle_effect_link {
  const char* name;
  radicle_form_key key;
} radicle_effect_link;

typedef struct radicle_effect_text {
  const char* name;
  const char* value;
} radicle_effect_text;

/* Constraint: record must be IPCT/IPDS/EXPL/PROJ/ARTO/EFSH/HAZD of env; invalid payload sizes return PARSE_ERROR. */
RADICLE_API radicle_status radicle_effect_record_decode(const radicle_env* env, const radicle_record* record,
                                                        radicle_effect_record** out_decoded);
RADICLE_API void radicle_effect_record_free(radicle_effect_record* decoded);
RADICLE_API radicle_status radicle_effect_record_info_get(const radicle_effect_record* decoded,
                                                          radicle_effect_record_info* out_info);
RADICLE_API radicle_status radicle_effect_record_field(const radicle_effect_record* decoded, size_t index,
                                                       radicle_effect_field* out_field);
RADICLE_API radicle_status radicle_effect_record_link(const radicle_effect_record* decoded, size_t index,
                                                      radicle_effect_link* out_link);
RADICLE_API radicle_status radicle_effect_record_text(const radicle_effect_record* decoded, size_t index,
                                                      radicle_effect_text* out_text);

#ifdef __cplusplus
}
#endif

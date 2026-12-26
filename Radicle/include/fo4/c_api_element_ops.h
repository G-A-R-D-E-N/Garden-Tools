#pragma once

#include "fo4/c_api_env.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: the reply is UTF-8 JSON {canAdd,canRemove,canCreate,templates,elementType,canMoveUp,canMoveDown,canClear,count[,canReset,canChangeMember]} or {"error":text}; writable 0 turns every can* off. */
RADICLE_API radicle_status radicle_plugin_describe_element(radicle_plugin* plugin,
                                                           const char* record_utf8,
                                                           const char* path_utf8,
                                                           int32_t writable,
                                                           uint8_t** out_json,
                                                           size_t* out_size);

/* Constraint: op is 0 add, 1 remove, 2 move, 3 clear, 4 reset, 5 change union member, 6 set furniture markers (template is the markers JSON array); the reply is UTF-8 JSON {"changed":bool,"message":text} or {"error":{"type":..,"message":..}}, and the plugin is edited only when changed is true. */
RADICLE_API radicle_status radicle_plugin_edit_element(radicle_plugin* plugin,
                                                       int32_t op,
                                                       const char* plugin_name_utf8,
                                                       const char* record_utf8,
                                                       const char* path_utf8,
                                                       const char* template_utf8,
                                                       int64_t delta,
                                                       uint8_t** out_json,
                                                       size_t* out_size);

/* Constraint: load_order lists every loaded plugin with its kind; a master the copied links need is inserted in that order, the reply is {"copied":bool,"reason":text}, and a refusal leaves destination unchanged. */
RADICLE_API radicle_status radicle_plugin_copy_record_subrecord(radicle_plugin* destination,
                                                                radicle_form_key destination_key,
                                                                radicle_plugin* source,
                                                                radicle_form_key source_key,
                                                                const char* signature,
                                                                size_t occurrence,
                                                                const char* const* load_order,
                                                                const int32_t* load_order_kinds,
                                                                size_t load_order_count,
                                                                uint8_t** out_json,
                                                                size_t* out_size);

#ifdef __cplusplus
}
#endif

#pragma once

#include "fo4/c_api_dialogue.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Constraint: moves the phase to index `to` and rewrites every phase reference (action phases, start phases, VMAD phase fragments) in this plugin that must follow; dependent plugins are not rewritten; from == to is OK. */
RADICLE_API radicle_status radicle_plugin_move_scene_phase(radicle_plugin* plugin,
                                                           radicle_form_key key,
                                                           size_t from,
                                                           size_t to);

/* Constraint: moves the action to index `to` and renumbers every action index that must follow; from == to is OK. */
RADICLE_API radicle_status radicle_plugin_move_scene_action(radicle_plugin* plugin,
                                                            radicle_form_key key,
                                                            size_t from,
                                                            size_t to);

/* Invariant: part is scene, phase, actor or action; each spec key names a SCEN field for that part (camelCase of the field path), values are null or empty text (clears the action Topic link; other links refuse null), a form key text (link), bool, number or text; name, packages, headTracking and type are handled for their part; conditions keys are refused; index equal to the member count creates the member (actions need type); a failed spec leaves the record unchanged. */
RADICLE_API radicle_status radicle_plugin_apply_scene_spec(radicle_plugin* plugin,
                                                           radicle_form_key key,
                                                           const char* part,
                                                           size_t index,
                                                           const char* spec_json);

/* Constraint: all or nothing; lines_json is a non-empty JSON array of UTF-8 strings that Windows-1252 can hold, each becomes one INFO split into responses of at most max_chars (0 means 160, at most 4000, at most 255 responses per line). spec->subtype_name and every text must be valid UTF-8. The plugin is unchanged on any failure. Returns {"formKey", "infos":[{"formKey","responses":[...]}]} JSON; free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_plugin_create_dialogue_topic_bulk(radicle_plugin* plugin,
                                                                     radicle_form_key quest,
                                                                     const radicle_dialogue_topic_spec* spec,
                                                                     const char* lines_json,
                                                                     size_t max_chars,
                                                                     uint8_t** out_bytes,
                                                                     size_t* out_size);

/* Constraint: quest is NULL for every quest of the plugin; assets is NULL or the resolver used to find voice files, and the folder of the plugin file is always checked too. language is NULL or a language name for localized voice paths. Returns {"plugin","text","rows","missingVoice","lines":[{"infoFormKey","response","topic","speaker","voiceType","text","fuzPath","wavPath","fuzFound","wavFound","lipFound","lipPath","filename"}]} JSON where text is the tab-separated export; free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_export_dialogue(const radicle_env* env,
                                                       size_t plugin_index,
                                                       const radicle_form_key* quest,
                                                       const radicle_assets* assets,
                                                       const char* language,
                                                       uint8_t** out_bytes,
                                                       size_t* out_size);

/* Returns the subtitles of one loaded plugin as the lines_json of radicle_audio_list_voice_files; free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_env_voice_line_texts(const radicle_env* env,
                                                        size_t plugin_index,
                                                        uint8_t** out_bytes,
                                                        size_t* out_size);

/* Constraint: info is an INFO in this plugin; voice_type is a VTYP editor id; language is NULL or a language name; extension is NULL (fuz), "fuz" or "hkx". Returns {"plugin","voicetype","infoFormKey","paths":[...]} JSON with one path per readable response, in record order; free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_plugin_info_voice_paths(const radicle_plugin* plugin,
                                                           radicle_form_key info,
                                                           const char* voice_type,
                                                           const char* language,
                                                           const char* extension,
                                                           uint8_t** out_bytes,
                                                           size_t* out_size);

/* Constraint: text is a dialogue export whose rows resolve against this plugin and carry no origin, so the caller must pair the table with the plugin it was exported from; with apply 0 nothing is written and the report only previews, with apply nonzero the plugin is replaced once and only when a row changed text. Returns {"applied","unchanged","issues":[{"line","message"}],"errors":[...],"staged"} JSON; free *out_bytes with radicle_free_bytes. */
RADICLE_API radicle_status radicle_plugin_import_dialogue(radicle_plugin* plugin,
                                                          const char* text,
                                                          int32_t apply,
                                                          uint8_t** out_bytes,
                                                          size_t* out_size);

#ifdef __cplusplus
}
#endif

#include "fo4/c_api_swf.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_swf_internal.hpp"

#include "fo4/c_api_swf_svg.h"
#include "fo4/swf/swf_layout.hpp"
#include "fo4/swf/swf_display.hpp"
#include "fo4/swf/swf_svg_fit.hpp"
#include "fo4/swf/swf_text_edit.hpp"

#include <cmath>
#include <limits>

// --- c_api_swf_history.cpp ---
using radicle_c_detail::all_present;
using radicle_c_detail::clear_error;
using radicle_c_detail::copy_out_bytes;
using radicle_c_detail::CopyMessages;
using radicle_c_detail::fail;
using radicle_c_detail::zero_outs;
using radicle_c_env_detail::guarded;
using radicle_swf_detail::copy_payload;
using radicle_swf_detail::payload_ok;

namespace {

constexpr double kMaxPadMargin = 1.0e9;

std::string svg_text(const uint8_t* svg, size_t size) {
  return svg == nullptr ? std::string() : std::string(reinterpret_cast<const char*>(svg), size);
}

// Requires every plan index to name a top-level tag, matching radicle_swf_apply_plan.
radicle_status translate(const fo4::swf::SwfFile& file, const radicle_swf_tag_plan& plan,
                         fo4::swf::SwfTagPlan& out) {
  if (plan.replacement_count != 0 && plan.replacements == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the plan carries no replacement array");
  }
  if (plan.insertion_count != 0 && plan.insertions == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the plan carries no insertion array");
  }
  if (plan.removal_count != 0 && plan.removals == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the plan carries no removal array");
  }
  out = {};
  for (std::size_t index = 0; index < plan.replacement_count; ++index) {
    const auto& entry = plan.replacements[index];
    std::size_t position = 0;
    if (!radicle_swf_detail::top_level_position(file, entry.tag_index, position)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a plan index must address a top-level tag; replace the DefineSprite tag instead");
    }
    if (!payload_ok(entry.payload, entry.size)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a plan payload needs a pointer when its size is not zero, and must fit the tag length");
    }
    out.replacements.push_back(
        fo4::swf::SwfTagReplacement{position, copy_payload(entry.payload, entry.size)});
  }
  for (std::size_t index = 0; index < plan.insertion_count; ++index) {
    const auto& entry = plan.insertions[index];
    std::size_t position = 0;
    if (!radicle_swf_detail::top_level_position(file, entry.before_tag_index, position)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a plan insertion index must address a top-level tag; replace the DefineSprite tag instead");
    }
    if (entry.code == 0 || entry.code > 0x03FFu) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "an inserted tag code must lie in 1..1023, and End must be refused");
    }
    if (!payload_ok(entry.payload, entry.size)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a plan payload needs a pointer when its size is not zero, and must fit the tag length");
    }
    fo4::swf::SwfTag tag;
    tag.code = entry.code;
    tag.payload = copy_payload(entry.payload, entry.size);
    out.insertions.push_back(fo4::swf::SwfTagInsertion{position, std::move(tag)});
  }
  for (std::size_t index = 0; index < plan.removal_count; ++index) {
    std::size_t position = 0;
    if (!radicle_swf_detail::top_level_position(file, plan.removals[index].tag_index, position)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                  "a plan removal index must address a top-level tag; remove the DefineSprite tag instead");
    }
    out.removals.push_back(fo4::swf::SwfTagRemoval{position});
  }
  return RADICLE_STATUS_OK;
}

void fill_result(const radicle_swf_history& history, bool changed, radicle_swf_plan_result& out) {
  out.changed = changed ? 1 : 0;
  out.revision = history.history.revision();
}

template <typename Fn>
radicle_status history_step(radicle_swf_history* history, radicle_swf_plan_result* out_result, const char* what,
                            Fn&& fn) {
  clear_error();
  if (out_result) {
    out_result->changed = 0;
    out_result->revision = history == nullptr ? 0 : history->history.revision();
  }
  if (!all_present(history, out_result)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history and out_result are required");
  }
  return guarded(what, [&] {
    std::string message;
    if (!fn(history->history, message)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    fill_result(*history, true, *out_result);
    return RADICLE_STATUS_OK;
  });
}

template <typename Fn>
radicle_status history_count(const radicle_swf_history* history, size_t* out_count, Fn&& fn) {
  clear_error();
  if (out_count) *out_count = 0;
  if (!all_present(history, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history and out_count are required");
  *out_count = fn(history->history);
  return RADICLE_STATUS_OK;
}

}  // namespace

namespace radicle_swf_detail {

bool top_level_position(const fo4::swf::SwfFile& file, std::size_t flat, std::size_t& out) {
  std::size_t start = 0;
  for (std::size_t index = 0; index < file.tags.size(); ++index) {
    if (start == flat) {
      out = index;
      return true;
    }
    start += 1 + fo4::swf::subtree_size(file.tags[index].children);
  }
  return false;
}

bool timeline_flat_indices(const fo4::swf::SwfFile& file, std::uint16_t timeline_id,
                           std::vector<std::size_t>& out) {
  out.clear();
  const std::vector<fo4::swf::SwfTag>* tags = &file.tags;
  std::size_t flat = 0;
  if (timeline_id != 0) {
    const fo4::swf::SwfTag* sprite = nullptr;
    for (const auto& tag : file.tags) {
      if (tag.code == fo4::swf::tag::kDefineSprite && tag.sprite_id && *tag.sprite_id == timeline_id) {
        sprite = &tag;
        break;
      }
      flat += 1 + fo4::swf::subtree_size(tag.children);
    }
    if (sprite == nullptr) return false;
    tags = &sprite->children;
    flat += 1;
  }
  for (const auto& tag : *tags) {
    out.push_back(flat);
    flat += 1 + fo4::swf::subtree_size(tag.children);
  }
  return true;
}

}  // namespace radicle_swf_detail

extern "C" {

radicle_status radicle_swf_history_create(const radicle_swf* swf, radicle_swf_history** out_history) {
  clear_error();
  if (out_history) *out_history = nullptr;
  if (!radicle_c_detail::all_present(swf, out_history)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_history are required");
  return guarded("unknown exception while opening the edit history", [&] {
    const auto bytes = fo4::swf::write_swf(swf->file);
    auto history = std::make_unique<radicle_swf_history>();
    std::string message;
    if (!history->history.open(bytes, message)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    *out_history = history.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_swf_history_destroy(radicle_swf_history* history) { delete history; }

radicle_status radicle_swf_history_apply(radicle_swf_history* history,  const radicle_swf_tag_plan* plan, 
    radicle_swf_plan_result* out_result) {
  clear_error();
  if (out_result) {
    out_result->changed = 0;
    out_result->revision = history == nullptr ? 0 : history->history.revision();
  }
  if (!radicle_c_detail::all_present(history, plan, out_result))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history, plan and out_result are required");
  return guarded("unknown exception while applying an edit command", [&] {
    fo4::swf::SwfTagPlan native;
    const auto status = translate(history->history.file(), *plan, native);
    if (status != RADICLE_STATUS_OK) return status;
    const std::uint64_t before = history->history.revision();
    std::string message;
    if (!history->history.apply(native, message)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    fill_result(*history, history->history.revision() != before, *out_result);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_history_undo(radicle_swf_history* history, radicle_swf_plan_result* out_result) {
  return history_step(history, out_result, "unknown exception while undoing an edit command",
                      [](auto& h, std::string& msg) {
                        return h.undo(msg);
                      });
}

radicle_status radicle_swf_history_redo(radicle_swf_history* history, radicle_swf_plan_result* out_result) {
  return history_step(history, out_result, "unknown exception while redoing an edit command",
                      [](auto& h, std::string& msg) {
                        return h.redo(msg);
                      });
}

radicle_status radicle_swf_history_checkpoint(radicle_swf_history* history) {
  clear_error();
  if (history == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history is required");
  return guarded("unknown exception while taking a history checkpoint", [&] {
    std::string message;
    if (!history->history.checkpoint(message)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_history_restore(radicle_swf_history* history, radicle_swf_plan_result* out_result) {
  clear_error();
  if (out_result) {
    out_result->changed = 0;
    out_result->revision = history == nullptr ? 0 : history->history.revision();
  }
  if (!all_present(history, out_result)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history and out_result are required");
  return guarded("unknown exception while restoring a history checkpoint", [&] {
    const std::uint64_t before = history->history.revision();
    std::string message;
    if (!history->history.restore(message)) {
      return fail(message == "there is no checkpoint to restore" ? RADICLE_STATUS_NOT_FOUND : RADICLE_STATUS_INVALID_ARGUMENT,
                  message.c_str());
    }
    fill_result(*history, history->history.revision() != before, *out_result);
    return RADICLE_STATUS_OK;
  });
}

uint64_t radicle_swf_history_revision(const radicle_swf_history* history) {
  clear_error();
  return history == nullptr ? 0 : history->history.revision();
}

radicle_status radicle_swf_history_undo_count(const radicle_swf_history* history, size_t* out_count) {
  return history_count(history, out_count, [](const auto& h) {
    return h.undo_count();
  });
}

radicle_status radicle_swf_history_redo_count(const radicle_swf_history* history, size_t* out_count) {
  return history_count(history, out_count, [](const auto& h) {
    return h.redo_count();
  });
}

radicle_status radicle_swf_history_write_bytes(const radicle_swf_history* history, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!all_present(history, out_bytes, out_size)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history, out_bytes and out_size are required");
  }
  return guarded("unknown exception while serializing a history", [&] {
    std::vector<std::byte> bytes;
    if (!history->history.write_bytes(bytes)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the history is not open");
    constexpr CopyMessages k_swf{"history, out_bytes and out_size are required", "failed to allocate the movie bytes"};
    return copy_out_bytes(bytes, out_bytes, out_size, k_swf);
  });
}

}  // extern "C"

// --- c_api_swf_characters.cpp ---
namespace {

// Constraint: one build per movie revision; a refusal is cached with its message so every getter agrees.
const fo4::swf::SwfCharacterModel& character_model(const radicle_swf* swf) {
  auto& cache = swf->characters;
  if (!cache.built) {
    cache.message.clear();
    fo4::swf::build_character_model(swf->file, cache.model, cache.message);
    cache.built = true;
  }
  return cache.model;
}

std::size_t flat_index_of_root(const radicle_swf& swf, std::size_t position) {
  std::size_t root = 0;
  for (std::size_t index = 0; index < swf.tags.size(); ++index) {
    if (swf.tags[index].parent != RADICLE_SWF_NO_INDEX) continue;
    if (root == position) return index;
    ++root;
  }
  return RADICLE_SWF_NO_INDEX;
}

void fill_rect(const fo4::swf::SwfRect& rect, radicle_swf_rect& out) {
  out = {};
  out.x_min = rect.x_min;
  out.x_max = rect.x_max;
  out.y_min = rect.y_min;
  out.y_max = rect.y_max;
}

void fill_character(const radicle_swf& swf, const fo4::swf::SwfCharacter& source,
                    radicle_swf_character& out) {
  out = {};
  out.character_id = source.character_id;
  out.kind = static_cast<std::uint8_t>(source.kind);
  out.has_bounds = static_cast<std::uint8_t>(source.has_bounds ? 1 : 0);
  out.has_bitmap_size = static_cast<std::uint8_t>(source.has_bitmap_size ? 1 : 0);
  out.tag_index = flat_index_of_root(swf, source.tag_index);
  if (source.has_bounds) fill_rect(source.bounds, out.bounds);
  out.bitmap_width = source.bitmap_width;
  out.bitmap_height = source.bitmap_height;
  out.name = source.name.c_str();
  out.imported_from = source.imported_from.c_str();
  out.imported_name = source.imported_name.c_str();
}

// Constraint: a refused model must report the refusal, not an empty list, and text must be stable.
radicle_status require_model(const radicle_swf* swf, const fo4::swf::SwfCharacterModel** out_model) {
  const auto& model = character_model(swf);
  if (model.refused) return fail(RADICLE_STATUS_INVALID_ARGUMENT, model.message.c_str());
  *out_model = &model;
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_swf_character_count(const radicle_swf* swf, size_t* out_count) {
  clear_error();
  if (out_count) *out_count = 0;
  if (!radicle_c_detail::all_present(swf, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_count are required");
  return guarded("unknown exception while building the character model", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    *out_count = model->characters.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_character_at(const radicle_swf* swf, size_t index, radicle_swf_character* out_character) {
  clear_error();
  if (out_character) *out_character = {};
  if (!radicle_c_detail::all_present(swf, out_character))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_character are required");
  return guarded("unknown exception while reading one character", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    if (index >= model->characters.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the character index is out of range");
    fill_character(*swf, model->characters[index], *out_character);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_character_by_id(const radicle_swf* swf,  uint16_t character_id, 
    radicle_swf_character* out_character) {
  clear_error();
  if (out_character) *out_character = {};
  if (!radicle_c_detail::all_present(swf, out_character))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_character are required");
  return guarded("unknown exception while resolving one character id", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    const fo4::swf::SwfCharacter* found = fo4::swf::find_character(*model, character_id);
    if (found == nullptr) {
      const std::string text = "character id " + std::to_string(character_id) + " is not defined";
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    fill_character(*swf, *found, *out_character);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_shape_svg(const radicle_swf* swf,  uint16_t character_id,  uint8_t** out_text, 
    size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_text, out_size);
  if (!radicle_c_detail::all_present(swf, out_text, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_text and out_size are required");
  return guarded("unknown exception while exporting a shape", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    const fo4::swf::SwfCharacter* found = fo4::swf::find_character(*model, character_id);
    if (found == nullptr || found->kind != fo4::swf::SwfCharacterKind::shape ||
        !swf->file.tags[found->tag_index].shape) {
      const std::string text = "character id " + std::to_string(character_id) + " is not a decoded shape";
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    const std::string svg =
        fo4::swf::shape_to_svg(*swf->file.tags[found->tag_index].shape, swf->file);
    *out_text = radicle_swf_detail::copy_text(svg, out_size);
    if (*out_text == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the SVG text");
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_svg_rescale_stroked(const uint8_t* svg, size_t svg_size, double scale_x, double scale_y,
                                               uint8_t* out_rescaled, uint8_t** out_text, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_text, out_size);
  if (out_rescaled) *out_rescaled = 0;
  if (!radicle_c_detail::all_present(out_rescaled, out_text, out_size) || (svg == nullptr && svg_size != 0))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_rescaled, out_text, out_size and the svg bytes are required");
  return guarded("unknown exception while rescaling an SVG", [&] {
    const auto fit = fo4::swf::svg_rescale_stroked(svg_text(svg, svg_size),
                                                   static_cast<float>(scale_x), static_cast<float>(scale_y));
    *out_text = radicle_swf_detail::copy_text(fit.svg, out_size);
    if (*out_text == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the SVG text");
    *out_rescaled = fit.rescaled ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_svg_pad(const uint8_t* svg, size_t svg_size, double margin,
                                   radicle_swf_svg_pad_info* out_info, uint8_t** out_text, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_text, out_size);
  if (out_info) *out_info = {};
  if (!radicle_c_detail::all_present(out_info, out_text, out_size) || (svg == nullptr && svg_size != 0))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info, out_text, out_size and the svg bytes are required");
  if (!std::isfinite(margin) || margin > kMaxPadMargin) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "margin must be finite and at most 1e9");
  return guarded("unknown exception while padding an SVG", [&] {
    const auto fit = fo4::swf::svg_pad(svg_text(svg, svg_size), static_cast<float>(margin));
    *out_text = radicle_swf_detail::copy_text(fit.svg, out_size);
    if (*out_text == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the SVG text");
    out_info->padded = fit.padded ? 1 : 0;
    out_info->origin_x = fit.origin_x;
    out_info->origin_y = fit.origin_y;
    out_info->original_width = fit.original_width;
    out_info->original_height = fit.original_height;
    out_info->pad = fit.pad;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_edit_text_decoded_by_id(const radicle_swf* swf, uint16_t character_id,
                                                   radicle_swf_edit_text_decoded* out_edit) {
  clear_error();
  if (out_edit) *out_edit = {};
  if (!radicle_c_detail::all_present(swf, out_edit)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_edit are required");
  return guarded("unknown exception while decoding an edit text", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    const fo4::swf::SwfCharacter* found = fo4::swf::find_character(*model, character_id);
    if (found == nullptr || found->kind != fo4::swf::SwfCharacterKind::edit_text ||
        !swf->file.tags[found->tag_index].edit_text) {
      const std::string text = "character id " + std::to_string(character_id) + " is not a decoded edit text";
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    const fo4::swf::SwfEditText& edit = *swf->file.tags[found->tag_index].edit_text;
    const fo4::swf::SwfLayoutText source = fo4::swf::layout_text_of(edit);
    out_edit->character_id = edit.character_id;
    out_edit->bounds = {edit.bounds.x_min, edit.bounds.x_max, edit.bounds.y_min, edit.bounds.y_max};
    radicle_swf_layout_text& out = out_edit->text;
    radicle_swf_detail::fill_layout_text(source, out);
    out.variable = edit.variable.c_str();
    out.text = edit.text.c_str();
    out.font_class = source.has_font_class ? edit.font_class.c_str() : "";
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_morph_shape_svg(const radicle_swf* swf,  uint16_t character_id,  uint16_t ratio, 
    uint8_t** out_text,  size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_text, out_size);
  if (!radicle_c_detail::all_present(swf, out_text, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_text and out_size are required");
  return guarded("unknown exception while exporting a morph shape", [&] {
    const fo4::swf::SwfCharacterModel* model = nullptr;
    const auto status = require_model(swf, &model);
    if (status != RADICLE_STATUS_OK) return status;
    const fo4::swf::SwfCharacter* found = fo4::swf::find_character(*model, character_id);
    if (found == nullptr || found->kind != fo4::swf::SwfCharacterKind::morph ||
        !swf->file.tags[found->tag_index].morph_shape) {
      const std::string text = "character id " + std::to_string(character_id) + " is not a decoded morph shape";
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    const auto shape = fo4::swf::interpolate_morph_shape(*swf->file.tags[found->tag_index].morph_shape,
                                                         ratio / fo4::swf::kMorphRatioLimit);
    if (!shape) {
      const std::string text =
          "character id " + std::to_string(character_id) + " is a morph shape with a non-solid fill or line";
      return fail(RADICLE_STATUS_NOT_FOUND, text.c_str());
    }
    const std::string svg = fo4::swf::shape_to_svg(*shape, swf->file);
    *out_text = radicle_swf_detail::copy_text(svg, out_size);
    if (*out_text == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the SVG text");
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_swf_sound.cpp ---
namespace {

const fo4::swf::SwfTag* decoded_tag(const radicle_swf* swf, std::size_t index) {
  if (swf == nullptr || index >= swf->tags.size()) return nullptr;
  return swf->tags[index].tag;
}

/* Invariant: the handle keeps its views and revision unless the edit reports ok. */
radicle_status finish_edit(radicle_swf& swf, fo4::swf::SwfSoundEditStatus status,
                           bool changed, radicle_swf_plan_result* out_result) {
  switch (status) {
    case fo4::swf::SwfSoundEditStatus::ok:
      break;
    case fo4::swf::SwfSoundEditStatus::unknown_tag:
    case fo4::swf::SwfSoundEditStatus::unknown_sound:
    // Requires NOT_FOUND when the index names no StartSound, so a bad retarget is observable only as a status.
    case fo4::swf::SwfSoundEditStatus::not_a_start_sound:
      return fail(RADICLE_STATUS_NOT_FOUND, "the sound id or tag index names nothing");
    default:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the sound edit was refused");
  }
  if (!changed) return RADICLE_STATUS_OK;
  radicle_swf_detail::swf_views views;
  radicle_swf_detail::build_views(swf.file, views);
  radicle_swf_detail::install_views(swf, std::move(views));
  if (swf.revision && swf.revision->revision != std::numeric_limits<std::uint64_t>::max()) ++swf.revision->revision;
  out_result->changed = 1;
  out_result->revision = swf.revision ? swf.revision->revision : 0;
  return RADICLE_STATUS_OK;
}

void fill_sound(const fo4::swf::SwfSound& sound, radicle_swf_sound& out) {
  out = {};
  out.sound_id = sound.sound_id;
  out.format = sound.format;
  out.rate = sound.rate;
  out.sample_16bit = sound.sample_16bit ? 1 : 0;
  out.stereo = sound.stereo ? 1 : 0;
  out.sample_count = sound.sample_count;
  out.data_size = sound.data_size;
}

void fill_start_sound(const fo4::swf::SwfStartSound& start, radicle_swf_start_sound& out) {
  out = {};
  out.sound_id = start.sound_id;
  out.sync_stop = start.info.sync_stop ? 1 : 0;
  out.sync_no_multiple = start.info.sync_no_multiple ? 1 : 0;
  out.has_in_point = start.info.in_point.has_value() ? 1 : 0;
  out.in_point = start.info.in_point.value_or(0);
  out.has_out_point = start.info.out_point.has_value() ? 1 : 0;
  out.out_point = start.info.out_point.value_or(0);
  out.has_loop_count = start.info.loop_count.has_value() ? 1 : 0;
  out.loop_count = start.info.loop_count.value_or(0);
  out.envelope_count = start.info.envelope.has_value() ? start.info.envelope->size() : 0;
}

}  // namespace

extern "C" {

radicle_status radicle_swf_sound_at(const radicle_swf* swf, size_t index, radicle_swf_sound* out_sound) {
  clear_error();
  if (out_sound) *out_sound = {};
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || out_sound == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_sound and a tag index are required");
  if (!tag->sound) return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no decoded DefineSound");
  fill_sound(*tag->sound, *out_sound);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_start_sound_at(const radicle_swf* swf, size_t index, radicle_swf_start_sound* out_start) {
  clear_error();
  if (out_start) *out_start = {};
  const auto* tag = decoded_tag(swf, index);
  if (tag == nullptr || out_start == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_start and a tag index are required");
  fo4::swf::SwfStartSound start;
  if (fo4::swf::decode_start_sound(tag->payload, start) != fo4::swf::SwfSoundStatus::ok) {
    return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no decoded StartSound");
  }
  fill_start_sound(start, *out_start);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_replace_sound_data(radicle_swf* swf,  const radicle_swf_sound* header,  const uint8_t* data, 
    size_t size,  radicle_swf_plan_result* out_result) {
  clear_error();
  if (out_result != nullptr) {
    out_result->changed = 0;
    out_result->revision = swf == nullptr || !swf->revision ? 0 : swf->revision->revision;
  }
  if (swf == nullptr || header == nullptr || out_result == nullptr ||
      (data == nullptr && size != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, header, data and out_result are required");
  }
  return guarded("unknown exception while replacing sound data", [&] {
    fo4::swf::SwfSound sound;
    sound.sound_id = header->sound_id;
    sound.format = header->format;
    sound.rate = header->rate;
    sound.sample_16bit = header->sample_16bit != 0;
    sound.stereo = header->stereo != 0;
    sound.sample_count = header->sample_count;
    const std::span<const std::byte> bytes(reinterpret_cast<const std::byte*>(data), size);
    bool changed = false;
    const auto status = fo4::swf::replace_sound_data(swf->file, sound, bytes, &changed);
    return finish_edit(*swf, status, changed, out_result);
  });
}

radicle_status radicle_swf_retarget_start_sound(radicle_swf* swf,  size_t index,  uint16_t new_sound_id, 
    radicle_swf_plan_result* out_result) {
  clear_error();
  if (out_result != nullptr) {
    out_result->changed = 0;
    out_result->revision = swf == nullptr || !swf->revision ? 0 : swf->revision->revision;
  }
  if (!radicle_c_detail::all_present(swf, out_result)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_result are required");
  return guarded("unknown exception while retargeting a StartSound", [&] {
    std::size_t top_level = 0;
    if (!radicle_swf_detail::top_level_position(swf->file, index, top_level)) {
      return fail(RADICLE_STATUS_NOT_FOUND, "the sound id or tag index names nothing");
    }
    bool changed = false;
    const auto status = fo4::swf::retarget_start_sound(swf->file, top_level, new_sound_id, &changed);
    return finish_edit(*swf, status, changed, out_result);
  });
}

}  // extern "C"

// --- c_api_swf_jpeg.cpp ---
namespace {

bool starts_with(std::span<const std::byte> data, std::uint8_t first, std::uint8_t second) {
  return data.size() >= 2 && data[0] == std::byte{first} && data[1] == std::byte{second};
}

bool ends_with(std::span<const std::byte> data, std::uint8_t first, std::uint8_t second) {
  return data.size() >= 2 && data[data.size() - 2] == std::byte{first} && data.back() == std::byte{second};
}

std::span<const std::byte> without_leading_seam(std::span<const std::byte> image) {
  if (starts_with(image, 0xFF, 0xD9) && starts_with(image.subspan(2), 0xFF, 0xD8)) return image.subspan(4);
  return image;
}

const fo4::swf::SwfTag* nearest_jpeg_tables(const radicle_swf* swf, std::size_t index) {
  for (std::size_t before = index; before-- > 0;) {
    const auto* candidate = swf->tags[before].tag;
    if (candidate->code == fo4::swf::tag::kJpegTables) return candidate;
  }
  return nullptr;
}

}  // namespace

extern "C" {

radicle_status radicle_swf_bitmap_jpeg(const radicle_swf* swf, size_t index, uint8_t** out_jpeg, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_jpeg, out_size);
  if (swf == nullptr || index >= swf->tags.size() || out_jpeg == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_jpeg, out_size and a tag index are required");
  }
  const auto* tag = swf->tags[index].tag;
  if (!tag->jpeg || (tag->code != fo4::swf::tag::kDefineBits && tag->code != fo4::swf::tag::kDefineBitsJpeg2)) {
    return fail(RADICLE_STATUS_NOT_FOUND, "the tag carries no JPEG without alpha");
  }
  return guarded("unknown exception while exporting a JPEG", [&] {
    std::span<const std::byte> image = without_leading_seam(std::span<const std::byte>(tag->payload).subspan(2));
    if (image.empty()) return fail(RADICLE_STATUS_NOT_FOUND, "the JPEG carries no stream after the erroneous seam");
    const auto* tables = tag->code == fo4::swf::tag::kDefineBits ? nearest_jpeg_tables(swf, index) : nullptr;
    std::vector<std::byte> jpeg;
    if (tables != nullptr && !tables->payload.empty()) {
      auto head = std::span<const std::byte>(tables->payload);
      if (ends_with(head, 0xFF, 0xD9)) head = head.first(head.size() - 2);
      if (starts_with(image, 0xFF, 0xD8)) image = image.subspan(2);
      jpeg.assign(head.begin(), head.end());
    }
    jpeg.insert(jpeg.end(), image.begin(), image.end());
    constexpr CopyMessages k_jpeg{"swf, out_jpeg, out_size and a tag index are required", "failed to allocate the JPEG bytes"};
    return copy_out_bytes(jpeg, out_jpeg, out_size, k_jpeg);
  });
}

}  // extern "C"

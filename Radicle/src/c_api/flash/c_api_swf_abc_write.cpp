#include "fo4/c_api_swf.h"
#include "fo4/c_api_swf_verbs.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_internal.hpp"
#include "c_api_swf_internal.hpp"
#include "fo4/abc/abc.hpp"
#include "fo4/abc/compile_as3.hpp"
#include "fo4/swf/swf.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using radicle_c_detail::clear_error;
using radicle_c_detail::fail;
using radicle_c_env_detail::guarded;

namespace {

using InstructionEdit = fo4::abc::AbcEditStatus (*)(fo4::abc::AbcFile&, std::uint32_t, std::size_t,
                                                    std::span<const std::uint8_t>, std::string&);

const radicle_swf_detail::abc_view* abc_at(const radicle_swf* swf, std::size_t index) {
  return swf == nullptr || index >= swf->abcs.size() ? nullptr : &swf->abcs[index];
}

radicle_status check_block(const radicle_swf* swf, std::size_t abc, const std::uint8_t* text,
                           std::size_t size) {
  if (swf == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf is required");
  if (text == nullptr || size == 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text and size are required");
  }
  const auto* view = abc_at(swf, abc);
  if (view == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the ABC index is out of range");
  if (!view->parsed) return fail(RADICLE_STATUS_PARSE_ERROR, "the ABC block did not parse");
  if (view->tag_index >= swf->tags.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the ABC tag index is out of range");
  }
  const std::uint16_t code = swf->tags[view->tag_index].tag->code;
  if (code != fo4::swf::tag::kDoAbc2 && code != fo4::swf::tag::kDoAbc) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the ABC block is not a DoABC or DoABC2 tag");
  }
  return RADICLE_STATUS_OK;
}

radicle_status apply_file(radicle_swf* swf, std::size_t abc, const fo4::abc::AbcFile& file) {
  std::vector<std::uint8_t> abc_bytes;
  if (file.serialize(abc_bytes) != fo4::abc::AbcStatus::Ok) {
    return fail(RADICLE_STATUS_PARSE_ERROR, "the assembled model does not serialize");
  }
  const auto* view = abc_at(swf, abc);
  const std::size_t tag_index = view->tag_index;
  const bool has_header = swf->tags[tag_index].tag->code == fo4::swf::tag::kDoAbc2;
  const std::uint32_t flags = view->flags;
  const std::string name = view->name;
  const std::size_t header_size = has_header ? 4 + name.size() + 1 : 0;
  std::vector<std::byte> payload(header_size + abc_bytes.size());
  std::byte* cursor = payload.data();
  if (has_header) {
    for (int index = 0; index < 4; ++index) {
      *cursor++ = static_cast<std::byte>((flags >> (8 * index)) & 0xFFu);
    }
    if (!name.empty()) std::memcpy(cursor, name.data(), name.size());
    cursor += name.size();
    *cursor++ = std::byte{0};
  }
  if (!abc_bytes.empty()) std::memcpy(cursor, abc_bytes.data(), abc_bytes.size());
  const radicle_swf_tag_replacement replacement{
      tag_index, reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size()};
  const radicle_swf_tag_plan plan{&replacement, 1, nullptr, 0, nullptr, 0};
  radicle_swf_plan_result result{};
  return radicle_swf_apply_plan(swf, &plan, &result);
}

// Requires before to be the block the handle holds; only bodies whose code bytes changed are measured.
radicle_status refresh_changed_bodies(const fo4::abc::AbcFile& before, fo4::abc::AbcFile& file) {
  for (std::uint32_t index = 0; index < file.bodies.size(); ++index) {
    const bool changed =
        index >= before.bodies.size() || before.bodies[index].code != file.bodies[index].code;
    if (!changed) continue;
    std::string message;
    if (fo4::abc::refresh_body_limits(file, index, message) != fo4::abc::AbcEditStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
  }
  return RADICLE_STATUS_OK;
}

radicle_status apply_instruction_edit(radicle_swf* swf, std::size_t abc, std::uint32_t body,
                                      std::size_t offset, const std::uint8_t* text, std::size_t size,
                                      InstructionEdit edit) {
  clear_error();
  if (const radicle_status status = check_block(swf, abc, text, size); status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while editing an ABC instruction", [&] {
    std::vector<std::uint8_t> instruction;
    fo4::abc::AbcTextError error;
    const std::string_view source(reinterpret_cast<const char*>(text), size);
    if (fo4::abc::assemble_instruction_text(source, instruction, &error) != fo4::abc::AbcStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.message.c_str());
    }
    fo4::abc::AbcFile file = swf->abcs[abc].file;
    std::string message;
    if (edit(file, body, offset, instruction, message) != fo4::abc::AbcEditStatus::Ok) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
    }
    return apply_file(swf, abc, file);
  });
}

template <typename ScratchEdit>
radicle_status history_scratch_edit(radicle_swf_history* history, size_t abc, const uint8_t* text,
                                    size_t size, radicle_swf_plan_result* out_result,
                                    ScratchEdit edit) {
  clear_error();
  if (out_result) {
    out_result->changed = 0;
    out_result->revision = history == nullptr ? 0 : history->history.revision();
  }
  if (history == nullptr || out_result == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "history and out_result are required");
  }
  if (text == nullptr || size == 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text and size are required");
  }
  return guarded("unknown exception while editing an ABC instruction", [&] {
    // Requires the scratch to carry the history bytes: the ABC tag resolves inside the edited movie.
    const std::vector<std::byte> bytes = fo4::swf::write_swf(history->history.file());
    radicle_swf* scratch = nullptr;
    radicle_status status = radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                                   bytes.size(), &scratch);
    if (status == RADICLE_STATUS_OK && scratch == nullptr) {
      status = RADICLE_STATUS_INTERNAL_ERROR;
    }
    radicle_swf_abc_info info{};
    if (status == RADICLE_STATUS_OK) {
      status = radicle_swf_abc_info_at(scratch, abc, &info);
    }
    if (status == RADICLE_STATUS_OK) {
      status = edit(scratch);
    }
    std::uint8_t* payload = nullptr;
    std::size_t payload_size = 0;
    if (status == RADICLE_STATUS_OK) {
      status = radicle_swf_tag_payload(scratch, info.tag_index, &payload, &payload_size);
      if (status == RADICLE_STATUS_OK && payload == nullptr) {
        status = RADICLE_STATUS_INTERNAL_ERROR;
      }
    }
    // Requires the copy before the destroy: destroying the scratch clears the failure message.
    const char* detail = radicle_last_error();
    const std::string message = detail != nullptr ? detail : "";
    radicle_swf_destroy(scratch);
    if (status != RADICLE_STATUS_OK) {
      std::free(payload);
      return fail(status, message.empty() ? "the ABC instruction edit failed" : message.c_str());
    }
    const radicle_swf_tag_replacement replacement{info.tag_index, payload, payload_size};
    const radicle_swf_tag_plan plan{&replacement, 1, nullptr, 0, nullptr, 0};
    status = radicle_swf_history_apply(history, &plan, out_result);
    // Requires std::free here: radicle_free_bytes would clear the refusal message.
    std::free(payload);
    return status;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_swf_abc_text(const radicle_swf* swf, size_t abc, uint8_t** out_text,
                                    size_t* out_size) {
  clear_error();
  if (out_text) *out_text = nullptr;
  if (out_size) *out_size = 0;
  if (out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text and out_size are required");
  }
  const auto* view = abc_at(swf, abc);
  if (view == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the ABC index is out of range");
  if (!view->parsed) return fail(RADICLE_STATUS_PARSE_ERROR, "the ABC block did not parse");
  return guarded("unknown exception while rendering ABC text", [&] {
    const std::string text = fo4::abc::render_abc_text(view->file);
    auto* buffer = radicle_swf_detail::copy_text(text, out_size);
    if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the text");
    out_text[0] = buffer;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_abc_assemble(const radicle_swf* swf, size_t abc, const uint8_t* text,
                                        size_t size, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes) *out_bytes = nullptr;
  if (out_size) *out_size = 0;
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bytes and out_size are required");
  }
  if (text == nullptr || size == 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "text and size are required");
  }
  const auto* view = abc_at(swf, abc);
  if (view == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the ABC index is out of range");
  if (!view->parsed) return fail(RADICLE_STATUS_PARSE_ERROR, "the ABC block did not parse");
  return guarded("unknown exception while assembling ABC text", [&] {
    fo4::abc::AbcFile file;
    fo4::abc::AbcTextError error;
    const std::string_view source(reinterpret_cast<const char*>(text), size);
    if (fo4::abc::assemble_abc_text(source, file, &error) != fo4::abc::AbcStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.message.c_str());
    }
    std::vector<std::uint8_t> bytes;
    if (file.serialize(bytes) != fo4::abc::AbcStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "the assembled model does not serialize");
    }
    auto* buffer = radicle_swf_detail::copy_text(
        std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()), out_size);
    if (buffer == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the ABC bytes");
    out_bytes[0] = buffer;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_swf_abc_apply_text(radicle_swf* swf, size_t abc, const uint8_t* text,
                                          size_t size) {
  clear_error();
  if (const radicle_status status = check_block(swf, abc, text, size); status != RADICLE_STATUS_OK) {
    return status;
  }
  const fo4::abc::AbcFile& before = swf->abcs[abc].file;
  return guarded("unknown exception while applying ABC text", [&] {
    fo4::abc::AbcFile file;
    fo4::abc::AbcTextError error;
    const std::string_view source(reinterpret_cast<const char*>(text), size);
    if (fo4::abc::assemble_abc_text(source, file, &error) != fo4::abc::AbcStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, error.message.c_str());
    }
    if (const radicle_status status = refresh_changed_bodies(before, file);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    return apply_file(swf, abc, file);
  });
}

radicle_status radicle_swf_abc_insert_instruction(radicle_swf* swf, size_t abc, uint32_t body,
                                                  size_t offset, const uint8_t* text, size_t size) {
  return apply_instruction_edit(swf, abc, body, offset, text, size, fo4::abc::insert_instruction);
}

radicle_status radicle_swf_history_abc_text_edit(radicle_swf_history* history, size_t abc,
                                                 uint32_t body, size_t offset, const uint8_t* text,
                                                 size_t size, uint8_t insert,
                                                 radicle_swf_plan_result* out_result) {
  return history_scratch_edit(history, abc, text, size, out_result, [&](radicle_swf* scratch) {
    return insert != 0 ? radicle_swf_abc_insert_instruction(scratch, abc, body, offset, text, size)
                       : radicle_swf_abc_replace_instruction(scratch, abc, body, offset, text, size);
  });
}

radicle_status radicle_swf_history_abc_apply_text(radicle_swf_history* history, size_t abc,
                                                  const uint8_t* text, size_t size,
                                                  radicle_swf_plan_result* out_result) {
  return history_scratch_edit(history, abc, text, size, out_result, [&](radicle_swf* scratch) {
    return radicle_swf_abc_apply_text(scratch, abc, text, size);
  });
}

radicle_status radicle_swf_history_abc_compile_as3(radicle_swf_history* history, size_t abc,
                                                   uint32_t method, const uint8_t* source,
                                                   size_t size,
                                                   radicle_swf_plan_result* out_result) {
  return history_scratch_edit(history, abc, source, size, out_result, [&](radicle_swf* scratch) {
    if (const radicle_status status = check_block(scratch, abc, source, size);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    fo4::abc::AbcFile file = scratch->abcs[abc].file;
    fo4::abc::As3CompileError error;
    const std::string_view text(reinterpret_cast<const char*>(source), size);
    if (!fo4::abc::compile_as3_method(file, method, text, error)) {
      std::string message = error.message;
      if (error.line != 0) {
        message = "line " + std::to_string(error.line) + ", column " + std::to_string(error.column) +
                  ": " + message;
      }
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    return apply_file(scratch, abc, file);
  });
}

radicle_status radicle_swf_history_abc_edit_as3_class(radicle_swf_history* history, size_t abc,
                                                      uint32_t operation, uint32_t class_index,
                                                      const uint8_t* source, size_t size,
                                                      radicle_swf_plan_result* out_result) {
  return history_scratch_edit(history, abc, source, size, out_result, [&](radicle_swf* scratch) {
    if (const radicle_status status = check_block(scratch, abc, source, size);
        status != RADICLE_STATUS_OK) {
      return status;
    }
    if (operation > 4) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown class edit");
    fo4::abc::AbcFile file = scratch->abcs[abc].file;
    fo4::abc::As3CompileError error;
    const std::string_view text(reinterpret_cast<const char*>(source), size);
    bool done = false;
    if (operation == 0) {
      done = fo4::abc::add_as3_member(file, class_index, text, error);
    } else if (operation == 1) {
      done = fo4::abc::replace_as3_member(file, class_index, text, error);
    } else if (operation == 2) {
      done = fo4::abc::remove_as3_member(file, class_index, text, error);
    } else if (operation == 3) {
      const std::size_t split = text.rfind(' ');
      if (split == std::string_view::npos) {
        return fail(RADICLE_STATUS_PARSE_ERROR, "write the old name, a space, then the new name");
      }
      done = fo4::abc::rename_as3_member(file, class_index, text.substr(0, split), text.substr(split + 1), error);
    } else {
      done = fo4::abc::add_as3_class(file, text, error);
    }
    if (!done) {
      std::string message = error.message;
      if (error.line != 0) {
        message = "line " + std::to_string(error.line) + ", column " + std::to_string(error.column) +
                  ": " + message;
      }
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    return apply_file(scratch, abc, file);
  });
}

radicle_status radicle_swf_abc_replace_instruction(radicle_swf* swf, size_t abc, uint32_t body,
                                                   size_t offset, const uint8_t* text, size_t size) {
  return apply_instruction_edit(swf, abc, body, offset, text, size, fo4::abc::replace_instruction);
}

}  // extern "C"

#pragma once

#include "support_test_common.hpp"
#include "avm2_test_support.hpp"
#include "fo4/abc/abc.hpp"
#include "fo4/swf/swf.hpp"
#include "swf_art_fixtures.hpp"
#include "swf_movie_builder.hpp"
#include <cstdlib>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/swf/swf.hpp>
#include <initializer_list>
#include <map>
#include <set>

// --- bgs_capture.hpp ---
namespace bgs_capture {

struct Row {
  int seq{0};
  std::size_t frame{0};
  bool to_swf{false};
  std::string method;
  std::vector<fo4::avm2::Value> args;
  fo4::avm2::Value answer;
};

std::vector<Row> parse_capture(std::string_view text);
std::optional<std::string> read_capture_file(const std::filesystem::path& path);

struct Difference {
  int seq{0};
  std::string reason;
};

struct Outcome {
  std::size_t compared{0};
  std::optional<Difference> first;
  std::string replay_error;

  bool matched() const noexcept { return !first.has_value() && replay_error.empty(); }
};

Outcome replay_capture(fo4::avm2::Runtime& runtime, fo4::avm2::Interpreter& interpreter,
                       fo4::avm2::HostCallbacks callbacks, const fo4::swf::SwfFile& file,
                       const std::vector<Row>& rows);

}  // namespace bgs_capture

// --- fake_bgs_host.hpp ---
namespace fake_bgs {

struct Call {
  std::string method;
  std::vector<std::string> arguments;
};

class FakeBgsHost {
 public:
  std::optional<std::string> host_call(std::string_view method,
                                       std::vector<std::string> arguments) {
    calls_.push_back(Call{std::string{method}, arguments});
    if (method.substr(0, 4) != "bgs.") return std::nullopt;
    const std::string_view name = method.substr(4);
    if (name == "getHighscore") {
      const auto found = highscores_.find(argument(arguments, 0));
      if (found == highscores_.end()) return std::nullopt;
      return found->second;
    }
    if (name == "setHighscore") {
      store_if_greater(argument(arguments, 0), argument(arguments, 1));
      return std::nullopt;
    }
    if (name == "getSaveData") {
      const auto found = save_data_.find(argument(arguments, 0));
      if (found == save_data_.end()) return std::nullopt;
      return found->second;
    }
    if (name == "setSaveData") {
      save_data_[argument(arguments, 0)] = argument(arguments, 1);
      return std::nullopt;
    }
    if (name == "registerSound") sounds_.insert(argument(arguments, 0));
    return std::nullopt;
  }

  const std::vector<Call>& calls() const noexcept { return calls_; }
  const std::map<std::string, std::string>& highscores() const noexcept { return highscores_; }
  const std::map<std::string, std::string>& save_data() const noexcept { return save_data_; }
  const std::set<std::string>& sounds() const noexcept { return sounds_; }

  std::uint64_t log_hash() const {
    std::uint64_t hash = 14695981039346656037ULL;
    const auto mix = [&hash](std::uint8_t byte) {
      hash ^= byte;
      hash *= 1099511628211ULL;
    };
    const auto mix_text = [&mix](std::string_view text) {
      for (const char character : text) mix(static_cast<std::uint8_t>(character));
      mix(0xFF);
    };
    for (const Call& call : calls_) {
      mix_text(call.method);
      for (const std::string& value : call.arguments) mix_text(value);
      mix(0xFE);
    }
    return hash;
  }

 private:
  static std::string argument(const std::vector<std::string>& arguments, std::size_t index) {
    return index < arguments.size() ? arguments[index] : std::string{};
  }

  void store_if_greater(const std::string& key, const std::string& score) {
    const auto found = highscores_.find(key);
    if (found == highscores_.end() ||
        std::strtod(score.c_str(), nullptr) > std::strtod(found->second.c_str(), nullptr)) {
      highscores_[key] = score;
    }
  }

  std::vector<Call> calls_;
  std::map<std::string, std::string> highscores_;
  std::map<std::string, std::string> save_data_;
  std::set<std::string> sounds_;
};

}  // namespace fake_bgs

// --- bgs_test_movies.hpp ---
namespace bgs_test {

namespace abc = fo4::abc;

inline abc::AbcTrait method_trait(std::uint32_t name, std::uint32_t method) {
  abc::AbcTrait trait;
  trait.name = name;
  trait.kind = abc::AbcTraitKind::Method;
  trait.method_index = method;
  return trait;
}

inline abc::AbcFile document_class_file(bool sets_code_object) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder constructor;
  if (sets_code_object) {
    constructor.getlocal0();
    constructor.pushscope();
    constructor.getlocal0();
    constructor.newobject(0);
    constructor.initproperty(script.multiname("BGSCodeObj"));
  }
  constructor.returnvoid();
  const std::uint32_t document = script.multiname("DocumentClass");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t constructor_method =
      script.method("DocumentClass", constructor.bytes(), 1);
  const std::uint32_t class_init = script.method("cinit", {0x47}, 1);
  const std::uint32_t script_init = script.method("init", {0x47}, 1);
  abc::AbcFile file = script.finish(script_init);

  abc::AbcInstanceInfo instance;
  instance.name = document;
  instance.super_index = movie_clip;
  instance.iinit = constructor_method;
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = class_init;
  file.classes.push_back(klass);
  abc::AbcTrait class_trait;
  class_trait.name = document;
  class_trait.kind = abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts.front().traits.push_back(class_trait);
  return file;
}

inline std::vector<std::byte> movie_of(abc::AbcFile file, std::uint16_t frames = 1) {
  std::vector<std::uint8_t> abc_bytes;
  EXPECT_EQ(file.serialize(abc_bytes), abc::AbcStatus::Ok);
  swf_test::SwfBuilder abc_payload;
  abc_payload.u32(0);
  abc_payload.text("document");
  abc_payload.bytes(std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(abc_bytes.data()), abc_bytes.size()));

  swf_test::SwfBuilder symbols;
  symbols.u16(1);
  symbols.u16(0);
  symbols.text("DocumentClass");

  swf_test::SwfBuilder builder;
  builder.rect(0, 400, 0, 200, 9);
  builder.u16(24u * 256u);
  builder.u16(frames);
  builder.tag(fo4::swf::tag::kDoAbc2, abc_payload.body, true);
  builder.tag(fo4::swf::tag::kSymbolClass, symbols.body, false);
  for (std::uint16_t frame = 0; frame < frames; ++frame) {
    builder.tag(fo4::swf::tag::kShowFrame);
  }
  builder.tag(fo4::swf::tag::kEnd);
  return swf_test::wrap_body(builder.body, 10, false, false);
}

inline std::vector<std::byte> document_movie(bool sets_code_object) {
  return movie_of(document_class_file(sets_code_object));
}

inline abc::AbcFile capture_root_file(bool references_random) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t root = script.multiname("DocumentClass");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t code_object = script.multiname("BGSCodeObj");
  const std::uint32_t register_sound = script.multiname("registerSound");
  const std::uint32_t play_sound = script.multiname("playSound");
  const std::uint32_t set_highscore = script.multiname("setHighscore");
  const std::uint32_t text_id = script.multiname("getTextReplaceID");
  const std::uint32_t notify = script.multiname("notifyScripts");
  const std::uint32_t play_left = script.multiname("playLeftAnim");
  const std::uint32_t init_name = script.multiname("InitProgram");
  const std::uint32_t highscore_name = script.multiname("SetHighscore");
  const std::uint32_t lookup_name = script.multiname("Lookup");
  const std::uint32_t pause_name = script.multiname("Pause");
  const std::uint32_t int_type = script.multiname("int");
  const std::uint32_t string_type = script.multiname("String");
  const std::uint32_t boolean_type = script.multiname("Boolean");
  if (references_random) {
    script.multiname("random");
  }
  const std::uint32_t intro = script.string_of("intro");

  avm2_test::CodeBuilder constructor;
  constructor.getlocal0();
  constructor.pushscope();
  constructor.getlocal0();
  constructor.newobject(0);
  constructor.initproperty(code_object);
  constructor.returnvoid();
  const std::uint32_t constructor_method = script.method("DocumentClass", constructor.bytes(), 1);

  avm2_test::CodeBuilder init;
  init.getlocal0();
  init.getproperty(code_object);
  init.pushstring(intro);
  init.callpropvoid(register_sound, 1);
  init.getlocal0();
  init.getproperty(code_object);
  init.pushstring(intro);
  init.callpropvoid(play_sound, 1);
  init.returnvoid();
  const std::uint32_t init_method = script.method("InitProgram", init.bytes(), 1);

  avm2_test::CodeBuilder highscore;
  highscore.getlocal0();
  highscore.getproperty(code_object);
  highscore.getlocal(1);
  highscore.callpropvoid(set_highscore, 1);
  highscore.returnvoid();
  const std::uint32_t highscore_method = script.method("SetHighscore", highscore.bytes(), 2);

  avm2_test::CodeBuilder lookup;
  lookup.getlocal0();
  lookup.getproperty(code_object);
  lookup.getlocal0();
  lookup.getproperty(code_object);
  lookup.getlocal(1);
  lookup.callproperty(text_id, 1);
  lookup.callpropvoid(notify, 1);
  lookup.returnvoid();
  const std::uint32_t lookup_method = script.method("Lookup", lookup.bytes(), 2);

  avm2_test::CodeBuilder pause;
  pause.getlocal0();
  pause.getproperty(code_object);
  pause.getlocal(1);
  pause.callpropvoid(play_left, 1);
  pause.returnvoid();
  const std::uint32_t pause_method = script.method("Pause", pause.bytes(), 2);
  const std::uint32_t class_init = script.method("cinit", {0x47}, 1);
  const std::uint32_t script_init = script.method("init", {0x47}, 1);
  abc::AbcFile file = script.finish(script_init);
  file.methods[highscore_method].param_count = 1;
  file.methods[highscore_method].param_types = {int_type};
  file.methods[lookup_method].param_count = 1;
  file.methods[lookup_method].param_types = {string_type};
  file.methods[pause_method].param_count = 1;
  file.methods[pause_method].param_types = {boolean_type};

  abc::AbcInstanceInfo instance;
  instance.name = root;
  instance.super_index = movie_clip;
  instance.iinit = constructor_method;
  instance.traits = {method_trait(init_name, init_method),
                     method_trait(highscore_name, highscore_method),
                     method_trait(lookup_name, lookup_method),
                     method_trait(pause_name, pause_method)};
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = class_init;
  file.classes.push_back(klass);
  abc::AbcTrait class_trait;
  class_trait.name = root;
  class_trait.kind = abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts.front().traits.push_back(class_trait);
  return file;
}

inline abc::AbcFile frame_failure_file() {
  avm2_test::ScriptBuilder script;
  const std::uint32_t root = script.multiname("DocumentClass");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t add_frame_script = script.multiname("addFrameScript");
  const std::uint32_t missing = script.multiname("noSuchFrameFunction");
  avm2_test::CodeBuilder failing;
  failing.getlocal0();
  failing.callpropvoid(missing, 0);
  failing.returnvoid();
  const std::uint32_t failing_method = script.method("failingFrame", failing.bytes(), 1);
  avm2_test::CodeBuilder constructor;
  constructor.getlocal0();
  constructor.pushscope();
  constructor.getlocal0();
  constructor.pushbyte(1);
  constructor.newfunction(failing_method);
  constructor.callpropvoid(add_frame_script, 2);
  constructor.returnvoid();
  const std::uint32_t constructor_method = script.method("DocumentClass", constructor.bytes(), 1);
  const std::uint32_t class_init = script.method("cinit", {0x47}, 1);
  const std::uint32_t script_init = script.method("init", {0x47}, 1);
  abc::AbcFile file = script.finish(script_init);

  abc::AbcInstanceInfo instance;
  instance.name = root;
  instance.super_index = movie_clip;
  instance.iinit = constructor_method;
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = class_init;
  file.classes.push_back(klass);
  abc::AbcTrait class_trait;
  class_trait.name = root;
  class_trait.kind = abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts.front().traits.push_back(class_trait);
  return file;
}

inline abc::AbcFile score_root_file() {
  avm2_test::ScriptBuilder script;
  const std::uint32_t root = script.multiname("DocumentClass");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t code_object = script.multiname("BGSCodeObj");
  const std::uint32_t set_highscore = script.multiname("setHighscore");
  const std::uint32_t get_highscore = script.multiname("getHighscore");
  const std::uint32_t stored = script.multiname("lastHighscore");
  const std::uint32_t set_score_name = script.multiname("SetScore");
  const std::uint32_t request_name = script.multiname("RequestScore");
  const std::uint32_t callback_name = script.multiname("SetHighscore");
  const std::uint32_t int_type = script.multiname("int");
  const std::uint32_t key = script.string_of("GAME_HIGH_SCORE_KEY");

  avm2_test::CodeBuilder constructor;
  constructor.getlocal0();
  constructor.pushscope();
  constructor.getlocal0();
  constructor.newobject(0);
  constructor.initproperty(code_object);
  constructor.returnvoid();
  const std::uint32_t constructor_method = script.method("DocumentClass", constructor.bytes(), 1);

  avm2_test::CodeBuilder set_score;
  set_score.getlocal0();
  set_score.getproperty(code_object);
  set_score.pushstring(key);
  set_score.getlocal(1);
  set_score.callpropvoid(set_highscore, 2);
  set_score.returnvoid();
  const std::uint32_t set_score_method = script.method("SetScore", set_score.bytes(), 2);

  avm2_test::CodeBuilder request;
  request.getlocal0();
  request.getproperty(code_object);
  request.pushstring(key);
  request.callpropvoid(get_highscore, 1);
  request.returnvoid();
  const std::uint32_t request_method = script.method("RequestScore", request.bytes(), 1);

  avm2_test::CodeBuilder callback;
  callback.getlocal0();
  callback.getlocal(1);
  callback.setproperty(stored);
  callback.returnvoid();
  const std::uint32_t callback_method = script.method("SetHighscore", callback.bytes(), 2);
  const std::uint32_t class_init = script.method("cinit", {0x47}, 1);
  const std::uint32_t script_init = script.method("init", {0x47}, 1);
  abc::AbcFile file = script.finish(script_init);
  file.methods[set_score_method].param_count = 1;
  file.methods[set_score_method].param_types = {int_type};
  file.methods[callback_method].param_count = 1;
  file.methods[callback_method].param_types = {int_type};

  abc::AbcInstanceInfo instance;
  instance.name = root;
  instance.super_index = movie_clip;
  instance.iinit = constructor_method;
  instance.traits = {method_trait(set_score_name, set_score_method),
                     method_trait(request_name, request_method),
                     method_trait(callback_name, callback_method)};
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = class_init;
  file.classes.push_back(klass);
  abc::AbcTrait class_trait;
  class_trait.name = root;
  class_trait.kind = abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts.front().traits.push_back(class_trait);
  return file;
}

}  // namespace bgs_test

// --- swf_character_fixtures.hpp ---
namespace swf_character_test {

using TagPayload = std::pair<std::uint16_t, std::vector<std::byte>>;
using swf_test::SwfBuilder;
using swf_test::wrap_body;

// Constraint: every movie must carry a ShowFrame before its terminal End so the tag walk has a frame.
inline std::vector<std::byte> movie_of(std::initializer_list<TagPayload> tags) {
  SwfBuilder body;
  body.rect(0, 11000, 0, 8000, 15);
  body.u16(0x0C00);
  body.u16(1);
  for (const auto& tag : tags) {
    body.tag(tag.first, tag.second, false);
  }
  body.tag(0);
  return wrap_body(body.body, 10, false, false);
}

// Constraint: DefineSprite must start with the id and frame count the model reports.
inline std::vector<std::byte> sprite_payload(std::uint16_t sprite_id, std::uint16_t frame_count) {
  SwfBuilder body;
  body.u16(sprite_id);
  body.u16(frame_count);
  body.tag(1);
  body.tag(0);
  return body.body;
}

// Constraint: DefineButton2 starts with the character id the model must report.
inline std::vector<std::byte> button_payload(std::uint16_t character_id) {
  SwfBuilder body;
  body.u16(character_id);
  body.u8(0);
  body.u16(0);
  return body.body;
}

// Constraint: DefineVideoStream starts with the character id the model must report.
inline std::vector<std::byte> video_payload(std::uint16_t character_id) {
  SwfBuilder body;
  body.u16(character_id);
  body.u16(1);
  body.u16(16);
  body.u16(16);
  body.u8(0);
  body.u8(0);
  return body.body;
}

// Constraint: DefineSound starts with the character id, then one flags byte and one UI32 count.
inline std::vector<std::byte> sound_payload(std::uint16_t sound_id) {
  SwfBuilder body;
  body.u16(sound_id);
  body.u8(0);
  body.u32(0);
  return body.body;
}

// Constraint: DefineFont's first offset doubles as twice the glyph count, so zero means no glyphs.
inline std::vector<std::byte> font_payload(std::uint16_t font_id) {
  SwfBuilder body;
  body.u16(font_id);
  body.u16(0);
  return body.body;
}

// Constraint: DefineEditText is id, bounds, both flag bytes, then the variable name.
inline std::vector<std::byte> edit_text_payload(std::uint16_t character_id) {
  SwfBuilder body;
  body.u16(character_id);
  body.rect(0, 400, 0, 200, 12);
  body.u8(0);
  body.u8(0);
  body.text("variable");
  return body.body;
}

// Constraint: DefineText is id, bounds, MATRIX, the two bit-widths and the record terminator.
inline std::vector<std::byte> text_payload(std::uint16_t character_id) {
  SwfBuilder body;
  body.u16(character_id);
  body.rect(0, 600, 0, 300, 12);
  swf_art_test::identity_matrix(body);
  body.u8(0);
  body.u8(0);
  body.u8(0);
  return body.body;
}

// Constraint: DefineBitsJpeg2 is a UI16 character id followed by the JPEG stream.
inline std::vector<std::byte> jpeg_payload(std::uint16_t character_id) {
  SwfBuilder body;
  body.u16(character_id);
  body.bytes(swf_art_test::minimal_jpeg(2, 2));
  return body.body;
}

// Constraint: ImportAssets is the source movie, then the imported symbol pairs.
inline std::vector<std::byte> import_payload() {
  SwfBuilder body;
  body.text("Shared.swf");
  body.u16(2);
  body.u16(20);
  body.text("FontA");
  body.u16(21);
  body.text("IconB");
  return body.body;
}

inline std::vector<std::byte> symbol_text(std::string_view name) {
  std::vector<std::byte> bytes;
  for (const char ch : name) {
    bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  }
  bytes.push_back(std::byte{0});
  return bytes;
}

// Constraint: a name table is a UI16 count followed by id/name pairs.
inline std::vector<std::byte> symbol_payload(
    std::initializer_list<std::pair<std::uint16_t, std::vector<std::byte>>> symbols) {
  SwfBuilder body;
  body.u16(static_cast<std::uint32_t>(symbols.size()));
  for (const auto& symbol : symbols) {
    body.u16(symbol.first);
    body.text(reinterpret_cast<const char*>(symbol.second.data()));
  }
  return body.body;
}

// Constraint: this fixture must carry every kind the model reports.
inline std::vector<std::byte> every_kind_movie() {
  return movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {46, swf_art_test::morph_payload(false)},
      {36, swf_art_test::lossless_payload(5, 4, 3, 16, 0, true)},
      {21, jpeg_payload(4)},
      {11, text_payload(9)},
      {37, edit_text_payload(11)},
      {10, font_payload(13)},
      {39, sprite_payload(14, 1)},
      {34, button_payload(15)},
      {14, sound_payload(16)},
      {60, video_payload(17)},
      {57, import_payload()},
      {76, symbol_payload({{5, symbol_text("Game.Shape")}, {12, symbol_text("Game.Morph")}})},
      {56, symbol_payload({{14, symbol_text("ExportSprite")}})},
      {1, {}},
  });
}

// Constraint: the C ABI cases must not depend on every kind being present.
inline std::vector<std::byte> small_movie() {
  return movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {37, edit_text_payload(11)},
      {76, symbol_payload({{5, symbol_text("Game.Shape")}})},
      {1, {}},
  });
}

// Constraint: two definitions of one id must be refused, never merged.
inline std::vector<std::byte> duplicate_movie() {
  return movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {32, swf_art_test::define_shape_3_payload()},
      {1, {}},
  });
}

// Constraint: name-table entries for id 0 or for an undefined id must name nothing and never refuse the model.
inline std::vector<std::byte> unnamed_symbol_movie() {
  return movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {87, {std::byte{20}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}}},
      {76, symbol_payload({{0, symbol_text("Main")},
                           {20, symbol_text("Data")},
                           {99, symbol_text("Missing.Class")}})},
      {1, {}},
  });
}

// Constraint: a character tag shorter than its leading id must be refused.
inline std::vector<std::byte> truncated_character_movie() {
  return movie_of({
      {34, {std::byte{0x01}}},
      {1, {}},
  });
}

}  // namespace swf_character_test

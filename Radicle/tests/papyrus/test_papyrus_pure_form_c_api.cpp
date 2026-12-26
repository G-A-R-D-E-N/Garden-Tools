#include "pure_natives_fixtures.hpp"

#include "fo4/c_api_env.h"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/c_api_pex.h"

namespace {

using namespace fo4::pure_natives_fixtures;

TEST_F(PureFormNatives, CApiReportsBindingsAndInstallsFormData) {
  const std::string base = (root_ / "Base.esm").string();
  const char* paths[] = {base.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  radicle_papyrus_runtime* runtime = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime), RADICLE_STATUS_OK);

  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Math", "Floor"), RADICLE_PAPYRUS_NATIVE_BINDING_BUILT_IN);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"), RADICLE_PAPYRUS_NATIVE_BINDING_NONE);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(nullptr, "Math", "Floor"), RADICLE_PAPYRUS_NATIVE_BINDING_NONE);

  radicle_papyrus_form_resolver resolver{};
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_INVALID_ARGUMENT);
  resolver.struct_size = sizeof(resolver) - 1;
  EXPECT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_INVALID_ARGUMENT);
  resolver.struct_size = sizeof(resolver);
  ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime, env, &resolver), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"),
            RADICLE_PAPYRUS_NATIVE_BINDING_BUILT_IN);

  ASSERT_EQ(radicle_papyrus_runtime_register_native_ex(runtime, "Form", "GetFormID", RADICLE_PAPYRUS_NATIVE_ENGINE_OBJECT,
                                                       nullptr, 0),
            RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Form", "GetFormID"), RADICLE_PAPYRUS_NATIVE_BINDING_HOST);

  ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime, nullptr, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_native_binding(runtime, "Location", "IsChild"),
            RADICLE_PAPYRUS_NATIVE_BINDING_NONE);
  radicle_papyrus_runtime_destroy(runtime);
  radicle_env_destroy(env);
}

struct ResolverState {
  std::map<std::uint64_t, std::pair<std::string, std::uint32_t>> forms;
  std::string plugin;
  int keyCalls{0};
  int objectCalls{0};
};

std::int32_t resolveFormKey(void* user, const radicle_papyrus_object* object, radicle_form_key* out_key) {
  auto* state = static_cast<ResolverState*>(user);
  state->keyCalls += 1;
  const auto found = state->forms.find(radicle_papyrus_object_handle(object));
  if (found == state->forms.end()) return 0;
  state->plugin = found->second.first;
  out_key->plugin = state->plugin.c_str();
  out_key->local_id = found->second.second;
  return 1;
}

std::int32_t resolveObject(void* user, const radicle_form_key* key, std::uint64_t* out_handle) {
  auto* state = static_cast<ResolverState*>(user);
  state->objectCalls += 1;
  for (const auto& [handle, form] : state->forms) {
    if (form.first == key->plugin && form.second == key->local_id) {
      *out_handle = handle;
      return 1;
    }
  }
  return 0;
}

std::int32_t resolveNothing(void*, const radicle_papyrus_object*, radicle_form_key*) { return 0; }

class PureFormCApi : public PureFormNatives {
protected:
  static constexpr std::uint64_t kHandleBase = RADICLE_PAPYRUS_ENGINE_HANDLE_BIT;

  void SetUp() override {
    PureFormNatives::SetUp();
    base_ = (root_ / "Base.esm").string();
    const char* paths[] = {base_.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_c_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime_), RADICLE_STATUS_OK);
    for (const auto& [handle, local] : std::initializer_list<std::pair<std::uint64_t, std::uint32_t>>{
             {1, 0x801}, {2, 0x802}, {3, 0x803}, {4, 0x810}, {5, 0x811}}) {
      state_.forms[kHandleBase | handle] = {"Base.esm", local};
    }
    loadProbe();
    radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_INTERNAL_ERROR;
    ASSERT_EQ(radicle_papyrus_runtime_attach(runtime_, "Probe", RADICLE_PAPYRUS_OWNER_FORM, "000900:Probe.esp", "",
                                             &instance_),
              RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_initialize(runtime_, instance_, &status), RADICLE_STATUS_OK);
    ASSERT_EQ(status, RADICLE_PAPYRUS_STATUS_OK);
  }

  void TearDown() override {
    radicle_papyrus_runtime_destroy(runtime_);
    radicle_pex_destroy(pex_);
    radicle_env_destroy(env_c_);
    PureFormNatives::TearDown();
  }

  void loadProbe() {
    PexFile model;
    model.majorVersion = 3;
    model.minorVersion = 9;
    model.gameId = 2;
    model.sourceFileName = "Probe.psc";
    PexObject form = script("Form", "");
    PexObject location = script("Location", "Form");
    const PexValue self = operand(PexValueType::Identifier, "target");
    const PexValue temp = operand(PexValueType::Identifier, "::temp0");
    const PexValue word = operand(PexValueType::Identifier, "word");
    const std::vector<PexTypedName> target{PexTypedName{"target", "Location"}};
    PexObject probe = script(
        "Probe", "",
        {method("Id", "Int", target, {PexTypedName{"::temp0", "Int"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "GetFormID"), self, temp}), ins("return", {temp})}),
         method("Kw", "Bool", {target[0], PexTypedName{"word", "Keyword"}}, {PexTypedName{"::temp0", "Bool"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "HasKeyword"), self, temp, word}),
                 ins("return", {temp})}),
         method("Parent", "Location", target, {PexTypedName{"::temp0", "Location"}},
                {ins("callmethod", {operand(PexValueType::Identifier, "GetParent"), self, temp}),
                 ins("return", {temp})})});
    for (PexObject* object : {&form, &location, &probe}) object->autoStateName = "";
    model.objects = {form, location, probe};
    model.rebuildStringTable();
    const std::vector<std::uint8_t> bytes = model.toBytes();
    ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime_, pex_), RADICLE_STATUS_OK);
  }

  void install(radicle_papyrus_form_resolver resolver) {
    resolver.struct_size = sizeof(resolver);
    resolver.user = &state_;
    ASSERT_EQ(radicle_papyrus_runtime_set_form_data(runtime_, env_c_, &resolver), RADICLE_STATUS_OK);
  }

  void installFull() {
    radicle_papyrus_form_resolver resolver{};
    resolver.form_key_of = &resolveFormKey;
    resolver.object_for = &resolveObject;
    install(resolver);
  }

  struct Answer {
    radicle_papyrus_call_info info{sizeof(radicle_papyrus_call_info), RADICLE_PAPYRUS_CALL_PENDING,
                                   RADICLE_PAPYRUS_STATUS_OK, 0};
    radicle_papyrus_value* value{nullptr};
    ~Answer() { radicle_papyrus_value_destroy(value); }
  };

  radicle_papyrus_value* handleValue(std::uint64_t index) {
    radicle_papyrus_value* value = nullptr;
    EXPECT_EQ(radicle_papyrus_value_object(kHandleBase | index, index >= 4 ? "Keyword" : "Location", "", &value),
              RADICLE_STATUS_OK);
    return value;
  }

  void run(const char* function, std::vector<std::uint64_t> handles, Answer& answer) {
    std::vector<radicle_papyrus_value*> args;
    for (const std::uint64_t index : handles) args.push_back(handleValue(index));
    std::vector<const radicle_papyrus_value*> view(args.begin(), args.end());
    std::uint64_t ticket = 0;
    radicle_papyrus_status status = RADICLE_PAPYRUS_STATUS_INTERNAL_ERROR;
    ASSERT_EQ(radicle_papyrus_runtime_call_function(runtime_, instance_, function, view.data(), view.size(), &ticket,
                                                    &status),
              RADICLE_STATUS_OK);
    for (radicle_papyrus_value* arg : args) radicle_papyrus_value_destroy(arg);
    ASSERT_NE(ticket, 0u);
    radicle_papyrus_step_result step{};
    ASSERT_EQ(radicle_papyrus_runtime_step(runtime_, 512, &step), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_call_result(runtime_, ticket, 1, &answer.info, &answer.value), RADICLE_STATUS_OK);
  }

  void expectHostError(const char* function, std::vector<std::uint64_t> handles) {
    Answer answer;
    run(function, std::move(handles), answer);
    EXPECT_EQ(answer.info.state, RADICLE_PAPYRUS_CALL_FAILED) << function;
    EXPECT_EQ(answer.info.status, RADICLE_PAPYRUS_STATUS_HOST_ERROR) << function;
  }

  std::string base_;
  radicle_env* env_c_{nullptr};
  radicle_papyrus_runtime* runtime_{nullptr};
  radicle_pex* pex_{nullptr};
  std::uint64_t instance_{0};
  ResolverState state_;
};

TEST_F(PureFormCApi, ResolverCallbacksDriveKeyAndHandleLookups) {
  installFull();
  Answer id;
  run("Id", {1}, id);
  ASSERT_EQ(id.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_int_of(id.value), 0x801);
  Answer yes;
  run("Kw", {1, 4}, yes);
  ASSERT_EQ(yes.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_bool_of(yes.value), 1);
  Answer no;
  run("Kw", {1, 5}, no);
  ASSERT_EQ(no.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_bool_of(no.value), 0);
  EXPECT_GT(state_.keyCalls, 0);

  Answer parent;
  state_.objectCalls = 0;
  run("Parent", {3}, parent);
  ASSERT_EQ(parent.info.state, RADICLE_PAPYRUS_CALL_DONE);
  ASSERT_EQ(radicle_papyrus_value_kind_of(parent.value), RADICLE_PAPYRUS_VALUE_OBJECT);
  EXPECT_EQ(radicle_papyrus_value_object_handle(parent.value), kHandleBase | 2);
  EXPECT_EQ(state_.objectCalls, 1);

  Answer top;
  run("Parent", {1}, top);
  ASSERT_EQ(top.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_kind_of(top.value), RADICLE_PAPYRUS_VALUE_NONE);
}

TEST_F(PureFormCApi, UnansweredCallbacksFailTheCallWithoutCrashing) {
  radicle_papyrus_form_resolver refusing{};
  refusing.form_key_of = &resolveNothing;
  refusing.object_for = &resolveObject;
  install(refusing);
  expectHostError("Id", {1});
  expectHostError("Kw", {1, 4});
  expectHostError("Parent", {3});

  radicle_papyrus_form_resolver missingKey{};
  missingKey.object_for = &resolveObject;
  install(missingKey);
  expectHostError("Id", {1});
  expectHostError("Kw", {1, 4});

  radicle_papyrus_form_resolver missingObject{};
  missingObject.form_key_of = &resolveFormKey;
  install(missingObject);
  expectHostError("Parent", {3});
  Answer top;
  run("Parent", {1}, top);
  ASSERT_EQ(top.info.state, RADICLE_PAPYRUS_CALL_DONE);
  EXPECT_EQ(radicle_papyrus_value_kind_of(top.value), RADICLE_PAPYRUS_VALUE_NONE);

  state_.forms.erase(kHandleBase | 2);
  installFull();
  state_.objectCalls = 0;
  expectHostError("Parent", {3});
  EXPECT_EQ(state_.objectCalls, 1);
}

}  // namespace

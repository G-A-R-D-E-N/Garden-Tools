#include "papyrus_test_helpers.hpp"

#include <gtest/gtest.h>

#include <fo4/papyrus/runtime.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::papyrus::CallRecord;
using fo4::papyrus::CallState;
using fo4::papyrus::NativeDiagnostic;
using fo4::papyrus::OwnerId;
using fo4::papyrus::Status;
using fo4::papyrus::UnboundNativeHit;
using fo4::papyrus_test_helpers::RuntimeTest;
using fo4::papyrus_test_helpers::method;
using fo4::papyrus_test_helpers::script;
using fo4::papyrus_test_helpers::state;

fo4::pex::PexFunction declaredNative(std::string name) {
  fo4::pex::PexFunction function = method(std::move(name), "None", {}, {});
  function.isNative = true;
  return function;
}

TEST_F(RuntimeTest, DirectInterpreterCallOfAnUnboundNativeIsCounted) {
  addScript(script("Kit", {state("", {declaredNative("OnInit")})}));
  buildRuntime();
  const auto attached = runtime().attachWithProperties("Kit", OwnerId::forForm("000820:Base.esm"), {});
  ASSERT_TRUE(attached.instance.has_value());
  EXPECT_EQ(runtime().initialize(*attached.instance), Status::FunctionNotFound);
  const std::vector<UnboundNativeHit> hits = runtime().unboundNativeHits();
  ASSERT_EQ(hits.size(), 1u);
  EXPECT_EQ(hits[0].script, "Kit");
  EXPECT_EQ(hits[0].function, "OnInit");
  EXPECT_EQ(hits[0].count, 1u);
}

TEST_F(RuntimeTest, ThrowingDiagnosticsCallbackStillSettlesTheUnboundEntryCall) {
  addScript(script("Kit", {state("", {declaredNative("Gone")})}));
  buildRuntime();
  int reports = 0;
  runtime().setNativeDiagnostics([&reports](const NativeDiagnostic&) {
    reports += 1;
    throw std::runtime_error("diagnostics callback failed");
  });
  const auto attached = runtime().attachWithProperties("Kit", OwnerId::forForm("000820:Base.esm"), {});
  ASSERT_TRUE(attached.instance.has_value());
  ASSERT_EQ(runtime().initialize(*attached.instance), Status::Ok);

  Status status = Status::HostError;
  const std::uint64_t ticket = runtime().submitCall(*attached.instance, "Gone", {}, status);
  ASSERT_EQ(status, Status::Ok);
  runtime().runStep(512);

  CallRecord record;
  ASSERT_TRUE(runtime().takeResult(ticket, true, record));
  EXPECT_EQ(record.state, CallState::Failed);
  EXPECT_EQ(record.status, Status::HostError);
  EXPECT_EQ(reports, 1);
}

}  // namespace

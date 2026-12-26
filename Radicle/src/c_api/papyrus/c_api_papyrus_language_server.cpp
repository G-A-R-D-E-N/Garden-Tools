#include "fo4/c_api_papyrus_analysis.h"

#include "../core/c_api_internal.hpp"
#include "fo4/papyrus/language_server.hpp"

#include <filesystem>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

struct radicle_papyrus_lsp {
  fo4::papyrus::LanguageServer server;
};

namespace {

using namespace radicle_c_detail;

constexpr CopyMessages k_copy_messages{"out_text and out_size are required", "failed to allocate language server replies"};

template <typename Body>
radicle_status guarded(Body&& body) {
  return guard_io_exceptions("unknown exception in the Papyrus language server", body);
}

}  // namespace

extern "C" {

radicle_status radicle_papyrus_lsp_create(const char* imports,
                                          const char* const* base_imports,
                                          size_t base_count,
                                          radicle_papyrus_lsp** out_server) {
  clear_error();
  if (!out_server) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_server is required");
  }
  *out_server = nullptr;
  if (base_count != 0 && !base_imports) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "base_imports is required when base_count is not zero");
  }
  return guarded([&] {
    fo4::papyrus::LanguageServerOptions options;
    options.imports = imports ? imports : "";
    for (size_t i = 0; i < base_count; ++i) {
      if (!base_imports[i]) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "base_imports must not contain null entries");
      }
      options.baseImports.push_back(utf8_path(base_imports[i]));
    }
    *out_server = new radicle_papyrus_lsp{fo4::papyrus::LanguageServer(std::move(options))};
    return RADICLE_STATUS_OK;
  });
}

void radicle_papyrus_lsp_destroy(radicle_papyrus_lsp* server) {
  delete server;
}

radicle_status radicle_papyrus_lsp_handle(radicle_papyrus_lsp* server,
                                          const uint8_t* message,
                                          size_t size,
                                          uint8_t** out_text,
                                          size_t* out_size,
                                          int32_t* out_exit_code) {
  clear_error();
  if (!out_text || !out_size || !out_exit_code) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text, out_size and out_exit_code are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  *out_exit_code = -1;
  if (!server || !message) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "server and message are required");
  }
  return guarded([&] {
    const auto replies = server->server.handle(
        std::string_view(reinterpret_cast<const char*>(message), size));
    std::string joined = "[";
    for (const auto& reply : replies) {
      if (joined.size() > 1) joined += ',';
      joined += reply;
    }
    joined += ']';
    *out_exit_code = server->server.exitCode().value_or(-1);
    return copy_out(joined, out_text, out_size, k_copy_messages);
  });
}

}

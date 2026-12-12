#include "patcher_internal.hpp"

#include <string>

namespace fo4::patchers::detail {
namespace {

constexpr std::uint64_t k_local_24 = 0x00FFFFFFull;
constexpr std::uint64_t k_local_light = 0x00000FFFull;

bool accepts(std::span<const Signature> expected, Signature actual) {
  if (expected.empty()) return true;
  for (const auto candidate : expected) {
    if (candidate == actual) return true;
  }
  return false;
}

}  // namespace

Resolver::Resolver(const env::Environment& environment) : env_(environment) {
  for (const auto& info : env_.plugins()) {
    auto& table = info.kind == PluginKind::light ? runtime_.light_plugins : runtime_.full_plugins;
    table.push_back({info.key, info.kind});
  }
}

Resolution Resolver::resolve(const FormRef& ref, std::span<const Signature> expected) const {
  Resolution out;
  using Status = Resolution::Status;
  if (ref.kind == FormRefKind::none) return out;
  if (ref.kind == FormRefKind::malformed) {
    out.status = Status::malformed;
    return out;
  }
  if (ref.id_overflow) {
    out.status = Status::overflow;
    return out;
  }

  if (ref.kind == FormRefKind::plugin_name) {
    out.status = env_.find_plugin(ref.text) ? Status::ok : Status::plugin_missing;
    return out;
  }

  if (ref.kind == FormRefKind::editor_id) {
    for (const auto signature : expected) {
      if (const auto* found = env_.find_by_editor_id(ref.text, signature)) {
        out.winner = env_.winner(env_.metadata(*found).form_key);
        break;
      }
    }
    if (expected.empty()) {
      if (const auto* found = env_.find_by_editor_id(ref.text)) out.winner = env_.winner(env_.metadata(*found).form_key);
    }
    if (out.winner == nullptr) {
      if (const auto* any = env_.find_by_editor_id(ref.text)) {
        const auto metadata = env_.metadata(*any);
        out.status = Status::wrong_type;
        out.signature = metadata.signature;
        out.key = metadata.form_key;
        out.detail = metadata.signature.to_string();
      } else {
        out.status = Status::unresolved;
      }
      return out;
    }
  } else if (!ref.plugin.empty()) {
    const auto index = env_.find_plugin(ref.plugin);
    if (!index) {
      out.status = Status::plugin_missing;
      return out;
    }
    const auto& info = env_.plugins()[*index];
    const auto local = ref.id & k_local_24;
    if (info.kind == PluginKind::light && local > k_local_light) {
      out.status = Status::light_range;
      out.detail = std::string(info.key.filename());
      return out;
    }
    out.key = FormKey(info.key, LocalFormId(static_cast<std::uint32_t>(local)));
    out.winner = env_.winner(out.key);
    if (out.winner == nullptr) {
      out.status = Status::unresolved;
      return out;
    }
  } else {
    try {
      out.key = resolve_runtime_form_id(RawFormId(static_cast<std::uint32_t>(ref.id)), runtime_);
    } catch (const FormIdError& error) {
      out.status = RawFormId(static_cast<std::uint32_t>(ref.id)).is_runtime_light() ? Status::light_range
                                                                                       : Status::index_range;
      out.detail = error.what();
      return out;
    }
    out.winner = env_.winner(out.key);
    if (out.winner == nullptr) {
      out.status = Status::unresolved;
      return out;
    }
  }

  const auto metadata = env_.metadata(*out.winner);
  out.key = metadata.form_key;
  out.signature = metadata.signature;
  if (!accepts(expected, metadata.signature)) {
    out.status = Status::wrong_type;
    out.detail = metadata.signature.to_string();
    return out;
  }
  out.status = Status::ok;
  return out;
}

TargetRecord Resolver::describe(std::string_view role, const Resolution& resolution) const {
  TargetRecord target;
  target.role = std::string(role);
  if (resolution.winner == nullptr) return target;
  const auto metadata = env_.metadata(*resolution.winner);
  target.form_key = metadata.form_key.to_string();
  target.plugin = std::string(env_.plugins()[resolution.winner->plugin].key.filename());
  target.editor_id = std::string(metadata.editor_id.value_or(std::string_view{}));
  if (metadata.name.kind == env::NameKind::inline_text) target.name = std::string(metadata.name.text);
  target.signature = metadata.signature.to_string();
  return target;
}

}  // namespace fo4::patchers::detail

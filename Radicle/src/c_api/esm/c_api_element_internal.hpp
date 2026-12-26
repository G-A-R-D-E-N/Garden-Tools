#pragma once

#include "../core/c_api_internal.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/scalar.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace radicle_c_element {

struct Refusal {
  std::string type;
  std::string message;
};

[[noreturn]] void refuse(std::string type, std::string message);

struct AuthoringPath {
  fo4::Signature signature{};
  std::optional<std::size_t> occurrence;
};

struct TemplateTarget {
  std::optional<std::size_t> index;
};

struct RawPath {
  fo4::Signature signature{};
  std::size_t ordinal{0};
};

struct LinkList {
  bool nested{false};
  fo4::schema::FormLinkListDescriptor simple{};
  fo4::schema::NestedFormLinkListDescriptor inner{};
  std::size_t container{0};
  std::optional<std::size_t> index;
  std::string base;
};

struct GenericList {
  std::string path;
  std::optional<std::size_t> index;
  std::size_t count{0};
  bool group{false};
};

std::optional<AuthoringPath> parse_authoring_path(std::string_view path);
std::optional<AuthoringPath> authoring_path(const fo4::Record& record, std::string_view path);
fo4::FormKey record_key(const char* text);
std::optional<TemplateTarget> template_target(const fo4::Record& record, std::string_view input);
std::string template_group(const fo4::Record& record);
std::optional<RawPath> raw_path(std::string_view path);
std::optional<LinkList> resolve_link_list(const fo4::Record& record, std::string_view input, std::string& error);
std::optional<std::size_t> link_count(const fo4::Plugin& plugin, const fo4::FormKey& key, const LinkList& list);
std::optional<GenericList> resolve_generic_list(const fo4::Plugin& plugin, const fo4::FormKey& key,
                                                const fo4::Record& record, std::string_view input,
                                                std::string& error);

void require_added(fo4::SubrecordAddStatus status);
void require_removed(fo4::SubrecordRemoveStatus status);
void require_template(fo4::FieldStatus status);
[[noreturn]] void refuse_template_block(const fo4::schema::SubrecordGroupError& error);
void require_link(fo4::schema::FormLinkListMutationStatus status, const std::string& path);
void require_field(fo4::FieldStatus status, const std::string& path);
void require_struct(fo4::StructEditStatus status, const std::string& path);

}  // namespace radicle_c_element

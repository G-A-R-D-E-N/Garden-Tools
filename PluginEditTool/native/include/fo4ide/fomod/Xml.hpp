#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fo4ide/core/Result.hpp>

namespace fo4ide::fomod::xml {

inline constexpr std::size_t kMaxXmlBytes = 8u * 1024u * 1024u;
inline constexpr int kMaxXmlDepth = 128;

struct Element {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<Element> children;
    std::string text;

    const std::string* attribute(std::string_view key) const;
    std::string attributeOr(std::string_view key, std::string fallback = {}) const;
    const Element* child(std::string_view childName) const;
    std::vector<const Element*> childrenNamed(std::string_view childName) const;
};

struct Document {
    Element root;
};

Result<Document> parse(std::string_view utf8);

std::string serialize(const Element& element, int indentLevel = 0);
void appendUtf8(std::string& out, std::uint32_t cp);

}

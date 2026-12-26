#include "fo4/fomod/fomod.hpp"

#include <cstdint>
#include <string>
#include <unordered_set>

namespace fo4::fomod::xml {
namespace {

constexpr std::uint32_t kMaxUnicodeScalar = (0x11u << 16) - 1u;

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool is_name_start(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' ||
         static_cast<unsigned char>(c) >= 0x80u;
}

bool is_name_char(char c) { return is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'; }

bool is_all_space(std::string_view text) {
  for (const char c : text) {
    if (!is_space(c)) return false;
  }
  return true;
}

bool valid_xml_char(std::uint32_t cp) {
  if (cp == 0x9u || cp == 0xAu || cp == 0xDu) return true;
  if (cp >= 0x20u && cp <= 0xD7FFu) return true;
  return (cp >= 0xE000u && cp <= 0xFFFDu && cp != 0xFFFEu) || (cp >= 0x10000u && cp <= kMaxUnicodeScalar);
}

class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  Result<Document> document() {
    Document doc;
    if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF &&
        static_cast<unsigned char>(text_[1]) == 0xBB && static_cast<unsigned char>(text_[2]) == 0xBF) {
      pos_ = 3;
    }
    bool have_root = false;
    for (;;) {
      skip_space();
      if (pos_ >= text_.size()) break;
      if (!looking_at("<")) return fail("text outside the root element");
      if (looking_at("<?")) {
        if (auto skipped = skip_past("?>", "processing instruction"); !skipped) return std::unexpected(skipped.error());
      } else if (looking_at("<!--")) {
        if (auto skipped = skip_past("-->", "comment"); !skipped) return std::unexpected(skipped.error());
      } else if (looking_at("<!DOCTYPE")) {
        if (auto skipped = doctype(); !skipped) return std::unexpected(skipped.error());
      } else if (!have_root) {
        auto root = element(0);
        if (!root) return std::unexpected(root.error());
        doc.root = std::move(*root);
        have_root = true;
      } else {
        return fail("more than one root element");
      }
    }
    if (!have_root) return fail("no root element");
    return doc;
  }

 private:
  std::string_view text_;
  std::size_t pos_{0};

  std::unexpected<FomodError> fail(const std::string& what) const {
    std::size_t line = 1;
    for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i) {
      if (text_[i] == '\n') ++line;
    }
    return std::unexpected(FomodError{"XmlError", "line " + std::to_string(line) + ": " + what});
  }

  bool looking_at(std::string_view token) const { return text_.substr(pos_, token.size()) == token; }

  void skip_space() {
    while (pos_ < text_.size() && is_space(text_[pos_])) ++pos_;
  }

  Result<void> skip_past(std::string_view token, const char* what) {
    const auto found = text_.find(token, pos_);
    if (found == std::string_view::npos) return fail(std::string("unterminated ") + what);
    pos_ = found + token.size();
    return {};
  }

  Result<void> doctype() {
    int bracket = 0;
    while (pos_ < text_.size()) {
      const char c = text_[pos_++];
      if (c == '[') ++bracket;
      else if (c == ']') --bracket;
      else if (c == '>' && bracket <= 0) return {};
    }
    return fail("unterminated DOCTYPE");
  }

  Result<std::string> name() {
    if (pos_ >= text_.size() || !is_name_start(text_[pos_])) return fail("expected a name");
    const auto start = pos_;
    while (pos_ < text_.size() && is_name_char(text_[pos_])) ++pos_;
    return std::string(text_.substr(start, pos_ - start));
  }

  Result<std::string> parse_char_reference(std::string_view body) const {
    const bool hex = body.size() >= 2 && body[1] == 'x';
    const auto digits = body.substr(hex ? 2 : 1);
    if (digits.empty()) return fail("bad character reference");
    std::uint32_t cp = 0;
    for (const char c : digits) {
      std::uint32_t digit = 0;
      if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
      else if (hex && c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
      else if (hex && c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
      else return fail("bad character reference");
      cp = cp * (hex ? 16u : 10u) + digit;
      if (cp > kMaxUnicodeScalar) return fail("character reference out of range");
    }
    if (!valid_xml_char(cp)) return fail("character reference is not a valid XML character");
    std::string out;
    append_utf8(out, cp);
    return out;
  }

  Result<std::string> reference() {
    const auto end = text_.find(';', pos_);
    if (end == std::string_view::npos || end - pos_ > 12) return fail("bad entity reference");
    const auto body = text_.substr(pos_ + 1, end - pos_ - 1);
    std::string out;
    if (body == "lt") out = "<";
    else if (body == "gt") out = ">";
    else if (body == "amp") out = "&";
    else if (body == "quot") out = "\"";
    else if (body == "apos") out = "'";
    else if (body.size() >= 2 && body[0] == '#') {
      auto decoded = parse_char_reference(body);
      if (!decoded) return decoded;
      out = std::move(*decoded);
    } else {
      return fail("unknown entity &" + std::string(body) + ";");
    }
    pos_ = end + 1;
    return out;
  }

  Result<std::string> attribute_value() {
    if (pos_ >= text_.size() || (text_[pos_] != '"' && text_[pos_] != '\'')) return fail("expected a quoted value");
    const char quote = text_[pos_++];
    std::string out;
    while (pos_ < text_.size() && text_[pos_] != quote) {
      const char c = text_[pos_];
      if (c == '<') return fail("'<' in an attribute value");
      if (c == '&') {
        auto decoded = reference();
        if (!decoded) return decoded;
        out += *decoded;
      } else {
        out.push_back(c == '\r' || c == '\n' || c == '\t' ? ' ' : c);
        ++pos_;
      }
    }
    if (pos_ >= text_.size()) return fail("unterminated attribute value");
    ++pos_;
    return out;
  }

  Result<bool> parse_attributes(Element& out) {
    std::unordered_set<std::string> seen_names;
    for (;;) {
      skip_space();
      if (pos_ >= text_.size()) return fail("unterminated start tag");
      if (looking_at("/>")) {
        pos_ += 2;
        return true;
      }
      if (text_[pos_] == '>') {
        ++pos_;
        return false;
      }
      auto attr_name = name();
      if (!attr_name) return std::unexpected(attr_name.error());
      skip_space();
      if (pos_ >= text_.size() || text_[pos_] != '=') return fail("expected '=' after attribute name");
      ++pos_;
      skip_space();
      auto value = attribute_value();
      if (!value) return std::unexpected(value.error());
      if (!seen_names.insert(*attr_name).second) return fail("duplicate attribute " + *attr_name);
      out.attributes.emplace_back(std::move(*attr_name), std::move(*value));
    }
  }

  Result<void> parse_children(Element& out, int depth) {
    for (;;) {
      if (pos_ >= text_.size()) return fail("unterminated element <" + out.name + ">");
      if (looking_at("</")) {
        pos_ += 2;
        auto closing = name();
        if (!closing) return std::unexpected(closing.error());
        if (*closing != out.name) return fail("</" + *closing + "> does not close <" + out.name + ">");
        skip_space();
        if (pos_ >= text_.size() || text_[pos_] != '>') return fail("expected '>' in end tag");
        ++pos_;
        return {};
      }
      if (looking_at("<!--")) {
        if (auto skipped = skip_past("-->", "comment"); !skipped) return std::unexpected(skipped.error());
      } else if (looking_at("<![CDATA[")) {
        pos_ += 9;
        const auto end = text_.find("]]>", pos_);
        if (end == std::string_view::npos) return fail("unterminated CDATA section");
        out.text.append(text_.substr(pos_, end - pos_));
        pos_ = end + 3;
      } else if (looking_at("<?")) {
        if (auto skipped = skip_past("?>", "processing instruction"); !skipped) {
          return std::unexpected(skipped.error());
        }
      } else if (text_[pos_] == '<') {
        auto child = element(depth + 1);
        if (!child) return std::unexpected(child.error());
        out.children.push_back(std::move(*child));
      } else if (text_[pos_] == '&') {
        auto decoded = reference();
        if (!decoded) return std::unexpected(decoded.error());
        out.text += *decoded;
      } else if (text_[pos_] == '\r') {
        out.text.push_back('\n');
        ++pos_;
        if (pos_ < text_.size() && text_[pos_] == '\n') ++pos_;
      } else {
        out.text.push_back(text_[pos_++]);
      }
    }
  }

  Result<Element> element(int depth) {
    if (depth > k_max_xml_depth) return fail("elements are nested too deeply");
    ++pos_;
    Element out;
    auto element_name = name();
    if (!element_name) return std::unexpected(element_name.error());
    out.name = std::move(*element_name);
    auto self_closing = parse_attributes(out);
    if (!self_closing) return std::unexpected(self_closing.error());
    if (*self_closing) return out;
    if (auto body = parse_children(out, depth); !body) return std::unexpected(body.error());
    return out;
  }
};

void append_escaped(std::string& out, std::string_view text, bool attribute) {
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    const auto byte = static_cast<unsigned char>(c);
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"' && attribute) out += "&quot;";
    else if (c == '\n' && attribute) out += "&#10;";
    else if (c == '\t' && attribute) out += "&#9;";
    else if (c == '\r') out += "&#13;";
    else if (byte < 0x20u && c != '\n' && c != '\t') continue;
    else out.push_back(c);
  }
}

void serialize_into(std::string& out, const Element& element, int level) {
  const std::string pad(static_cast<std::size_t>(level) * 2u, ' ');
  out += pad;
  out += '<';
  out += element.name;
  for (const auto& [key, value] : element.attributes) {
    out += ' ';
    out += key;
    out += "=\"";
    append_escaped(out, value, true);
    out += '"';
  }
  const bool has_text = !element.text.empty() && !(is_all_space(element.text) && !element.children.empty());
  if (element.children.empty() && !has_text) {
    out += "/>\n";
    return;
  }
  out += '>';
  if (element.children.empty()) {
    append_escaped(out, element.text, false);
    out += "</";
    out += element.name;
    out += ">\n";
    return;
  }
  out += '\n';
  if (has_text) {
    out += pad;
    out += "  ";
    append_escaped(out, element.text, false);
    out += '\n';
  }
  for (const auto& child : element.children) serialize_into(out, child, level + 1);
  out += pad;
  out += "</";
  out += element.name;
  out += ">\n";
}

}  // namespace

void append_utf8(std::string& out, std::uint32_t cp) {
  if (cp < 0x80u) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800u) {
    out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else if (cp < 0x10000u) {
    out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  } else {
    out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
    out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
  }
}

const std::string* Element::attribute(std::string_view key) const {
  for (const auto& entry : attributes) {
    if (entry.first == key) return &entry.second;
  }
  return nullptr;
}

std::string Element::attribute_or(std::string_view key, std::string fallback) const {
  const auto* value = attribute(key);
  return value ? *value : std::move(fallback);
}

const Element* Element::child(std::string_view child_name) const {
  for (const auto& entry : children) {
    if (entry.name == child_name) return &entry;
  }
  return nullptr;
}

std::vector<const Element*> Element::children_named(std::string_view child_name) const {
  std::vector<const Element*> out;
  for (const auto& entry : children) {
    if (entry.name == child_name) out.push_back(&entry);
  }
  return out;
}

Result<Document> parse(std::string_view utf8) {
  if (utf8.size() > k_max_xml_bytes) {
    return std::unexpected(FomodError{"XmlTooLarge", "XML file exceeds the 8 MiB limit"});
  }
  return Parser(utf8).document();
}

std::string serialize(const Element& element, int indent_level) {
  std::string out;
  serialize_into(out, element, indent_level);
  return out;
}

}  // namespace fo4::fomod::xml

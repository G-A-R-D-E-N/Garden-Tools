#include <fo4/avm2/events.hpp>

#include <fo4/avm2/value.hpp>

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <cstdint>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/core/hash.hpp>
#include <cmath>

// --- Merged from xml.cpp ---
namespace fo4::avm2 {

namespace {

std::string escape(std::string_view text, bool attribute) {
  std::string out;
  out.reserve(text.size());
  for (const char character : text) {
    if (character == '&') {
      out += "&amp;";
    } else if (character == '<') {
      out += "&lt;";
    } else if (character == '>' && !attribute) {
      out += "&gt;";
    } else if (character == '"' && attribute) {
      out += "&quot;";
    } else if (character == '\r') {
      out += "&#13;";
    } else if (attribute && character == '\n') {
      out += "&#10;";
    } else if (attribute && character == '\t') {
      out += "&#9;";
    } else {
      out += character;
    }
  }
  return out;
}

void append_markup(const XmlNode& node, std::string& out) {
  if (node.kind == XmlNode::Kind::Text) {
    out += escape(node.text, false);
    return;
  }
  if (node.kind == XmlNode::Kind::Attribute) {
    out += node.name + "=\"" + escape(node.text, true) + "\"";
    return;
  }
  out += "<" + node.name;
  for (const auto& attribute : node.attributes) {
    out += " ";
    append_markup(*attribute, out);
  }
  if (node.children.empty()) {
    out += "/>";
    return;
  }
  out += ">";
  for (const auto& child : node.children) {
    append_markup(*child, out);
  }
  out += "</" + node.name + ">";
}

std::shared_ptr<XmlNode> copy_at_depth(const XmlNode& node,
                                       const std::shared_ptr<std::size_t>& document_nodes,
                                       std::size_t depth) {
  auto copy = std::make_shared<XmlNode>();
  copy->kind = node.kind;
  copy->name = node.name;
  copy->text = node.text;
  copy->depth = depth;
  copy->document_nodes = document_nodes;
  ++*document_nodes;
  for (const auto& attribute : node.attributes) {
    copy->attributes.push_back(copy_at_depth(*attribute, document_nodes, depth));
  }
  for (const auto& child : node.children) {
    copy->children.push_back(copy_at_depth(*child, document_nodes, depth + 1));
  }
  return copy;
}

bool simple_content(const XmlNode& node) {
  for (const auto& child : node.children) {
    if (child->kind == XmlNode::Kind::Element) {
      return false;
    }
  }
  return true;
}

}

XmlObject::XmlObject(Class* klass, std::vector<std::shared_ptr<XmlNode>> nodes, bool list)
    : Object(ObjectKind::Xml), nodes_(std::move(nodes)), list_(list) {
  if (klass != nullptr) {
    set_instance_class(klass);
    if (klass->prototype_object != nullptr) {
      set_prototype(klass->prototype_object);
    }
  }
}

std::shared_ptr<XmlNode> copy_xml_node(const XmlNode& node,
                                       const std::shared_ptr<std::size_t>& document_nodes) {
  return copy_at_depth(node, document_nodes, 0);
}

std::string xml_markup(const XmlNode& node) {
  std::string out;
  append_markup(node, out);
  return out;
}

std::string xml_text(const XmlNode& node) {
  if (node.kind != XmlNode::Kind::Element) {
    return node.text;
  }
  if (!simple_content(node)) {
    return xml_markup(node);
  }
  std::string text;
  for (const auto& child : node.children) {
    text += child->text;
  }
  return text;
}

std::string xml_default_string(const XmlObject& object) {
  std::string text;
  for (std::size_t index = 0; index < object.nodes().size(); ++index) {
    if (index != 0) {
      text += "\n";
    }
    text += xml_text(*object.nodes()[index]);
  }
  return text;
}

}


#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fo4::avm2 {

namespace {

constexpr std::string_view kByteOrderMark = "\xEF\xBB\xBF";
constexpr std::size_t kMaxEntityLength = 12;
constexpr std::uint32_t kMaxCodePoint = 0x10FFFF;

bool is_space(char character) noexcept {
  return character == ' ' || character == '\t' || character == '\r' || character == '\n';
}

bool is_name_start(char character) noexcept {
  const auto byte = static_cast<unsigned char>(character);
  return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
         character == '_' || character == ':' || byte >= 0x80;
}

bool is_name_char(char character) noexcept {
  return is_name_start(character) || (character >= '0' && character <= '9') || character == '-' ||
         character == '.';
}

bool is_blank(std::string_view text) noexcept {
  for (const char character : text) {
    if (!is_space(character)) {
      return false;
    }
  }
  return true;
}

void append_utf8(std::uint32_t code, std::string& out) {
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

class Parser {
 public:
  Parser(std::string_view text, bool fragment, std::string& message)
      : text_(text), fragment_(fragment), message_(message) {}

  bool run(std::vector<std::shared_ptr<XmlNode>>& roots) {
    bool element_seen = false;
    while (position_ < text_.size()) {
      if (starts_with("<?")) {
        if (!skip_past("?>", position_ + 2)) {
          return fail("a processing instruction is not closed");
        }
      } else if (starts_with("<!--")) {
        if (!skip_past("-->", position_ + 4)) {
          return fail("a comment is not closed");
        }
      } else if (starts_with("<![CDATA[")) {
        std::string value;
        if (!read_cdata(value) || !add_top_text(value, roots)) {
          return false;
        }
      } else if (starts_with("<!")) {
        return fail("markup declarations are not supported");
      } else if (starts_with("</")) {
        return fail("a closing tag has no opening tag");
      } else if (peek() == '<') {
        if (element_seen && !fragment_) {
          return fail("a document holds only one root element");
        }
        element_seen = true;
        std::shared_ptr<XmlNode> element;
        if (!parse_element(0, element)) {
          return false;
        }
        roots.push_back(std::move(element));
      } else {
        std::string value;
        if (!read_text(value) || !add_top_text(value, roots)) {
          return false;
        }
      }
    }
    return true;
  }

 private:
  bool at_end() const noexcept { return position_ >= text_.size(); }
  char peek() const noexcept { return text_[position_]; }

  bool starts_with(std::string_view prefix) const noexcept {
    return text_.substr(position_, prefix.size()) == prefix;
  }

  bool skip_past(std::string_view terminator, std::size_t from) {
    const std::size_t end = text_.find(terminator, from);
    if (end == std::string_view::npos) {
      return false;
    }
    position_ = end + terminator.size();
    return true;
  }

  void skip_space() noexcept {
    while (!at_end() && is_space(peek())) {
      ++position_;
    }
  }

  bool fail(const char* reason) {
    message_ = std::string{"XML parser failure: "} + reason;
    return false;
  }

  bool new_node(XmlNode::Kind kind, std::shared_ptr<XmlNode>& out) {
    if (++*document_nodes_ > kMaxXmlNodes) {
      return fail("the XML has more nodes than the limit");
    }
    out = std::make_shared<XmlNode>();
    out->kind = kind;
    out->document_nodes = document_nodes_;
    return true;
  }

  bool parse_name(std::string& name) {
    if (at_end() || !is_name_start(peek())) {
      return false;
    }
    const std::size_t start = position_;
    while (!at_end() && is_name_char(peek())) {
      ++position_;
    }
    name.assign(text_.substr(start, position_ - start));
    return true;
  }

  bool read_cdata(std::string& value) {
    position_ += 9;
    const std::size_t end = text_.find("]]>", position_);
    if (end == std::string_view::npos) {
      return fail("a CDATA section is not closed");
    }
    value.assign(text_.substr(position_, end - position_));
    position_ = end + 3;
    return true;
  }

  bool read_text(std::string& value) {
    const std::size_t end = text_.find('<', position_);
    const std::size_t stop = end == std::string_view::npos ? text_.size() : end;
    if (!decode(text_.substr(position_, stop - position_), false, value)) {
      return false;
    }
    position_ = stop;
    return true;
  }

  bool add_top_text(const std::string& value, std::vector<std::shared_ptr<XmlNode>>& roots) {
    if (value.find(kByteOrderMark) != std::string::npos) {
      return fail("a byte order mark is not allowed outside the root element");
    }
    if (is_blank(value)) {
      return true;
    }
    if (!fragment_) {
      return fail("text is outside the root element");
    }
    std::shared_ptr<XmlNode> node;
    if (!new_node(XmlNode::Kind::Text, node)) {
      return false;
    }
    node->text = value;
    roots.push_back(std::move(node));
    return true;
  }

  bool add_child_text(const std::shared_ptr<XmlNode>& element, const std::string& value) {
    if (is_blank(value)) {
      return true;
    }
    std::shared_ptr<XmlNode> node;
    if (!new_node(XmlNode::Kind::Text, node)) {
      return false;
    }
    node->text = value;
    element->children.push_back(std::move(node));
    return true;
  }

  bool decode(std::string_view raw, bool attribute, std::string& out) {
    out.clear();
    out.reserve(raw.size());
    for (std::size_t index = 0; index < raw.size(); ++index) {
      const char character = raw[index];
      if (character == '\r') {
        if (index + 1 < raw.size() && raw[index + 1] == '\n') {
          ++index;
        }
        out += attribute ? ' ' : '\n';
      } else if (attribute && (character == '\n' || character == '\t')) {
        out += ' ';
      } else if (attribute && character == '<') {
        return fail("an attribute value holds a '<'");
      } else if (character == '&') {
        std::size_t end = index + 1;
        while (end < raw.size() && end <= index + kMaxEntityLength && raw[end] != ';') {
          ++end;
        }
        if (end >= raw.size() || raw[end] != ';') {
          return fail("an entity reference is not closed");
        }
        if (!append_entity(raw.substr(index + 1, end - index - 1), out)) {
          return false;
        }
        index = end;
      } else {
        out += character;
      }
    }
    return true;
  }

  bool append_entity(std::string_view entity, std::string& out) {
    if (entity == "lt") {
      out += '<';
    } else if (entity == "gt") {
      out += '>';
    } else if (entity == "amp") {
      out += '&';
    } else if (entity == "quot") {
      out += '"';
    } else if (entity == "apos") {
      out += '\'';
    } else if (entity.size() >= 2 && entity[0] == '#') {
      const bool hex = entity[1] == 'x';
      const std::string_view digits = entity.substr(hex ? 2 : 1);
      if (digits.empty()) {
        return fail("a character reference is empty");
      }
      std::uint32_t code = 0;
      for (const char digit : digits) {
        int value = -1;
        if (digit >= '0' && digit <= '9') {
          value = digit - '0';
        } else if (hex && digit >= 'a' && digit <= 'f') {
          value = digit - 'a' + 10;
        } else if (hex && digit >= 'A' && digit <= 'F') {
          value = digit - 'A' + 10;
        }
        if (value < 0) {
          return fail("a character reference is malformed");
        }
        code = code * (hex ? 16u : 10u) + static_cast<std::uint32_t>(value);
        if (code > kMaxCodePoint) {
          return fail("a character reference is out of range");
        }
      }
      if (code == 0 || (code >= 0xD800 && code <= 0xDFFF)) {
        return fail("a character reference is not a character");
      }
      append_utf8(code, out);
    } else {
      return fail("an entity is not known");
    }
    return true;
  }

  bool parse_attributes(const std::shared_ptr<XmlNode>& element, bool& self_closing) {
    std::unordered_set<std::string> names;
    for (;;) {
      skip_space();
      if (at_end()) {
        return fail("an element is not closed");
      }
      if (starts_with("/>")) {
        position_ += 2;
        self_closing = true;
        return true;
      }
      if (peek() == '>') {
        ++position_;
        self_closing = false;
        return true;
      }
      std::string name;
      if (!parse_name(name)) {
        return fail("an attribute name is malformed");
      }
      skip_space();
      if (at_end() || peek() != '=') {
        return fail("an attribute has no value");
      }
      ++position_;
      skip_space();
      if (at_end() || (peek() != '"' && peek() != '\'')) {
        return fail("an attribute value is not quoted");
      }
      const char quote = text_[position_++];
      const std::size_t end = text_.find(quote, position_);
      if (end == std::string_view::npos) {
        return fail("an attribute value is not closed");
      }
      std::string value;
      if (!decode(text_.substr(position_, end - position_), true, value)) {
        return false;
      }
      position_ = end + 1;
      if (!names.insert(name).second) {
        return fail("an attribute is repeated");
      }
      std::shared_ptr<XmlNode> attribute;
      if (!new_node(XmlNode::Kind::Attribute, attribute)) {
        return false;
      }
      attribute->name = std::move(name);
      attribute->text = std::move(value);
      element->attributes.push_back(std::move(attribute));
    }
  }

  bool parse_element(std::size_t depth, std::shared_ptr<XmlNode>& out) {
    if (depth >= kMaxXmlDepth) {
      return fail("elements are nested deeper than the limit");
    }
    ++position_;
    std::string name;
    if (!parse_name(name)) {
      return fail("an element name is malformed");
    }
    std::shared_ptr<XmlNode> element;
    if (!new_node(XmlNode::Kind::Element, element)) {
      return false;
    }
    element->depth = depth;
    element->name = std::move(name);
    bool self_closing = false;
    if (!parse_attributes(element, self_closing)) {
      return false;
    }
    if (self_closing) {
      out = std::move(element);
      return true;
    }
    for (;;) {
      if (at_end()) {
        return fail("an element is not closed");
      }
      if (starts_with("</")) {
        position_ += 2;
        std::string closing;
        if (!parse_name(closing) || closing != element->name) {
          return fail("a closing tag does not match its element");
        }
        skip_space();
        if (at_end() || peek() != '>') {
          return fail("a closing tag is malformed");
        }
        ++position_;
        break;
      }
      if (starts_with("<!--")) {
        if (!skip_past("-->", position_ + 4)) {
          return fail("a comment is not closed");
        }
      } else if (starts_with("<?")) {
        if (!skip_past("?>", position_ + 2)) {
          return fail("a processing instruction is not closed");
        }
      } else if (starts_with("<![CDATA[")) {
        std::string value;
        if (!read_cdata(value) || !add_child_text(element, value)) {
          return false;
        }
      } else if (starts_with("<!")) {
        return fail("markup declarations are not supported");
      } else if (peek() == '<') {
        std::shared_ptr<XmlNode> child;
        if (!parse_element(depth + 1, child)) {
          return false;
        }
        element->children.push_back(std::move(child));
      } else {
        std::string value;
        if (!read_text(value) || !add_child_text(element, value)) {
          return false;
        }
      }
    }
    out = std::move(element);
    return true;
  }

  std::string_view text_;
  bool fragment_;
  std::string& message_;
  std::size_t position_{0};
  std::shared_ptr<std::size_t> document_nodes_{std::make_shared<std::size_t>(0)};
};

}

bool is_xml_name(std::string_view name) {
  if (name.empty() || !is_name_start(name.front())) {
    return false;
  }
  for (const char character : name) {
    if (!is_name_char(character)) {
      return false;
    }
  }
  return true;
}

bool parse_xml(std::string_view text, bool fragment, std::vector<std::shared_ptr<XmlNode>>& out,
               std::string& message) {
  if (text.size() > kMaxXmlBytes) {
    message = "XML parser failure: the text is larger than the limit";
    return false;
  }
  std::vector<std::shared_ptr<XmlNode>> roots;
  Parser parser(text, fragment, message);
  if (!parser.run(roots)) {
    return false;
  }
  out = std::move(roots);
  return true;
}

}

// --- Merged from utf16.cpp ---
namespace fo4::avm2 {

std::u16string utf16_from_utf8(std::string_view text) {
  std::u16string units;
  units.reserve(text.size());
  std::size_t index = 0;
  while (index < text.size()) {
    const auto lead = static_cast<unsigned char>(text[index]);
    std::size_t length = 1;
    char32_t code = lead;
    if (lead >= 0xC2u && lead <= 0xDFu) {
      length = 2;
      code = lead & 0x1Fu;
    } else if (lead >= 0xE0u && lead <= 0xEFu) {
      length = 3;
      code = lead & 0x0Fu;
    } else if (lead >= 0xF0u && lead <= 0xF4u) {
      length = 4;
      code = lead & 0x07u;
    }
    bool valid = index + length <= text.size();
    for (std::size_t offset = 1; valid && offset < length; ++offset) {
      const auto continuation = static_cast<unsigned char>(text[index + offset]);
      valid = (continuation & 0xC0u) == 0x80u;
      code = (code << 6) | (continuation & 0x3Fu);
    }
    if (!valid) {
      length = 1;
      code = lead;
    }
    if (code > 0xFFFFu) {
      code -= 0x10000u;
      units.push_back(static_cast<char16_t>(0xD800u + (code >> 10)));
      units.push_back(static_cast<char16_t>(0xDC00u + (code & 0x3FFu)));
    } else {
      units.push_back(static_cast<char16_t>(code));
    }
    index += length;
  }
  return units;
}

std::string utf8_from_utf16(std::u16string_view units) {
  std::string text;
  text.reserve(units.size());
  for (std::size_t index = 0; index < units.size(); ++index) {
    char32_t code = units[index];
    if (code >= 0xD800u && code <= 0xDBFFu && index + 1 < units.size() &&
        units[index + 1] >= 0xDC00u && units[index + 1] <= 0xDFFFu) {
      code = 0x10000u + ((code - 0xD800u) << 10) + (units[index + 1] - 0xDC00u);
      ++index;
    }
    if (code < 0x80u) {
      text.push_back(static_cast<char>(code));
    } else if (code < 0x800u) {
      text.push_back(static_cast<char>(0xC0u | (code >> 6)));
      text.push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
    } else if (code < 0x10000u) {
      text.push_back(static_cast<char>(0xE0u | (code >> 12)));
      text.push_back(static_cast<char>(0x80u | ((code >> 6) & 0x3Fu)));
      text.push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
    } else {
      text.push_back(static_cast<char>(0xF0u | (code >> 18)));
      text.push_back(static_cast<char>(0x80u | ((code >> 12) & 0x3Fu)));
      text.push_back(static_cast<char>(0x80u | ((code >> 6) & 0x3Fu)));
      text.push_back(static_cast<char>(0x80u | (code & 0x3Fu)));
    }
  }
  return text;
}

}  // namespace fo4::avm2

// --- Merged from display_snapshot.cpp ---
namespace fo4::avm2 {

namespace {

constexpr double kFixedScale = 10000.0;
constexpr double kFixedLimit = 9.0e18;

std::string fixed(double value) {
  const double scaled = value * kFixedScale;
  if (std::isnan(scaled)) {
    return "nan";
  }
  if (!(std::fabs(scaled) < kFixedLimit)) {
    return scaled < 0.0 ? "-inf" : "inf";
  }
  return std::to_string(std::llround(scaled));
}

void append_node(const DisplayObject& object, std::size_t level, std::size_t depth,
                 const SnapshotMatrix& parent, std::string& out) {
  const SnapshotMatrix matrix = compose_matrix(parent, local_matrix(object));
  const Class* klass = object.display_class();
  const std::size_t child_count =
      object.is_container() ? static_cast<const DisplayObjectContainer&>(object).children().size()
                            : 0;
  out.append(level * 2, ' ');
  out += "class=" + (klass == nullptr ? std::string{} : klass->name);
  out += " depth=" + std::to_string(depth);
  out += " id=" + std::to_string(object.character_id());
  out += " bounds=" + fixed(object.origin_x()) + " " + fixed(object.origin_y()) + " " +
         fixed(object.origin_x() + object.width()) + " " +
         fixed(object.origin_y() + object.height());
  out += " matrix=" + fixed(matrix.a) + " " + fixed(matrix.b) + " " + fixed(matrix.c) + " " +
         fixed(matrix.d) + " " + fixed(matrix.tx) + " " + fixed(matrix.ty);
  out += object.visible() ? " visible=1" : " visible=0";
  out += object.cache_as_bitmap() ? " cache_as_bitmap=1" : " cache_as_bitmap=0";
  out += " blend=" + std::to_string(object.blend_mode());
  out += " ratio=" + (object.ratio() ? std::to_string(*object.ratio()) : std::string{"none"});
  out += " filters=" + std::to_string(object.placed_filters().size());
  out += " alpha=" + fixed(object.alpha());
  out += " children=" + std::to_string(child_count);
  if (object.is_text_field()) {
    const std::string& text = static_cast<const TextFieldObject&>(object).text();
    out += " text=" + std::to_string(text.size()) + ":" + text;
  }
  out += '\n';
  if (!object.is_container()) {
    return;
  }
  const auto& container = static_cast<const DisplayObjectContainer&>(object);
  for (std::size_t index = 0; index < container.children().size(); ++index) {
    const auto& child = container.children()[index];
    if (child != nullptr) {
      append_node(*child, level + 1, index, matrix, out);
    }
  }
}

}  // namespace

std::string display_snapshot_text(const DisplayObject& root) {
  std::string out;
  append_node(root, 0, 0, SnapshotMatrix{}, out);
  return out;
}

std::uint64_t fnv1a64(std::string_view bytes) {
  return fo4::fnv1a64(bytes);
}

std::uint64_t display_snapshot_hash(const DisplayObject& root) {
  return fnv1a64(display_snapshot_text(root));
}

}  // namespace fo4::avm2

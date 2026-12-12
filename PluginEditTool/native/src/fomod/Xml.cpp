#include <fo4ide/fomod/Xml.hpp>

#include <cstdint>
#include <string>

namespace fo4ide::fomod::xml {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool isNameStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == ':' ||
           static_cast<unsigned char>(c) >= 0x80u;
}

bool isNameChar(char c) { return isNameStart(c) || (c >= '0' && c <= '9') || c == '-' || c == '.'; }

bool isAllSpace(std::string_view text) {
    for (const char c : text) {
        if (!isSpace(c)) return false;
    }
    return true;
}

bool validXmlChar(std::uint32_t cp) {
    if (cp == 0x9u || cp == 0xAu || cp == 0xDu) return true;
    if (cp >= 0x20u && cp <= 0xD7FFu) return true;
    return (cp >= 0xE000u && cp <= 0xFFFDu && cp != 0xFFFEu) || (cp >= 0x10000u && cp <= 0x10FFFFu);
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
        bool haveRoot = false;
        for (;;) {
            skipSpace();
            if (pos_ >= text_.size()) break;
            if (!lookingAt("<")) return fail("text outside the root element");
            if (lookingAt("<?")) {
                if (auto skipped = skipPast("?>", "processing instruction"); !skipped) return std::unexpected(skipped.error());
            } else if (lookingAt("<!--")) {
                if (auto skipped = skipPast("-->", "comment"); !skipped) return std::unexpected(skipped.error());
            } else if (lookingAt("<!DOCTYPE")) {
                if (auto skipped = doctype(); !skipped) return std::unexpected(skipped.error());
            } else if (!haveRoot) {
                auto root = element(0);
                if (!root) return std::unexpected(root.error());
                doc.root = std::move(*root);
                haveRoot = true;
            } else {
                return fail("more than one root element");
            }
        }
        if (!haveRoot) return fail("no root element");
        return doc;
    }

private:
    std::string_view text_;
    std::size_t pos_{0};

    std::unexpected<Error> fail(const std::string& what) const {
        std::size_t line = 1;
        for (std::size_t i = 0; i < pos_ && i < text_.size(); ++i) {
            if (text_[i] == '\n') ++line;
        }
        return std::unexpected(Error{"XmlError", "line " + std::to_string(line) + ": " + what});
    }

    bool lookingAt(std::string_view token) const { return text_.substr(pos_, token.size()) == token; }

    void skipSpace() {
        while (pos_ < text_.size() && isSpace(text_[pos_])) ++pos_;
    }

    Result<void> skipPast(std::string_view token, const char* what) {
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
        if (pos_ >= text_.size() || !isNameStart(text_[pos_])) return fail("expected a name");
        const auto start = pos_;
        while (pos_ < text_.size() && isNameChar(text_[pos_])) ++pos_;
        return std::string(text_.substr(start, pos_ - start));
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
            const bool hex = body[1] == 'x';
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
                if (cp > 0x10FFFFu) return fail("character reference out of range");
            }
            if (!validXmlChar(cp)) return fail("character reference is not a valid XML character");
            appendUtf8(out, cp);
        } else {
            return fail("unknown entity &" + std::string(body) + ";");
        }
        pos_ = end + 1;
        return out;
    }

    Result<std::string> attributeValue() {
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

    Result<Element> element(int depth) {
        if (depth > kMaxXmlDepth) return fail("elements are nested too deeply");
        ++pos_;
        Element out;
        auto elementName = name();
        if (!elementName) return std::unexpected(elementName.error());
        out.name = std::move(*elementName);
        for (;;) {
            skipSpace();
            if (pos_ >= text_.size()) return fail("unterminated start tag");
            if (lookingAt("/>")) {
                pos_ += 2;
                return out;
            }
            if (text_[pos_] == '>') {
                ++pos_;
                break;
            }
            auto attrName = name();
            if (!attrName) return std::unexpected(attrName.error());
            skipSpace();
            if (pos_ >= text_.size() || text_[pos_] != '=') return fail("expected '=' after attribute name");
            ++pos_;
            skipSpace();
            auto value = attributeValue();
            if (!value) return std::unexpected(value.error());
            for (const auto& existing : out.attributes) {
                if (existing.first == *attrName) return fail("duplicate attribute " + *attrName);
            }
            out.attributes.emplace_back(std::move(*attrName), std::move(*value));
        }
        for (;;) {
            if (pos_ >= text_.size()) return fail("unterminated element <" + out.name + ">");
            if (lookingAt("</")) {
                pos_ += 2;
                auto closing = name();
                if (!closing) return std::unexpected(closing.error());
                if (*closing != out.name) return fail("</" + *closing + "> does not close <" + out.name + ">");
                skipSpace();
                if (pos_ >= text_.size() || text_[pos_] != '>') return fail("expected '>' in end tag");
                ++pos_;
                return out;
            }
            if (lookingAt("<!--")) {
                if (auto skipped = skipPast("-->", "comment"); !skipped) return std::unexpected(skipped.error());
            } else if (lookingAt("<![CDATA[")) {
                pos_ += 9;
                const auto end = text_.find("]]>", pos_);
                if (end == std::string_view::npos) return fail("unterminated CDATA section");
                out.text.append(text_.substr(pos_, end - pos_));
                pos_ = end + 3;
            } else if (lookingAt("<?")) {
                if (auto skipped = skipPast("?>", "processing instruction"); !skipped) {
                    return std::unexpected(skipped.error());
                }
            } else if (text_[pos_] == '<') {
                auto child = element(depth + 1);
                if (!child) return child;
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
};

void appendEscaped(std::string& out, std::string_view text, bool attribute) {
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

void serializeInto(std::string& out, const Element& element, int level) {
    const std::string pad(static_cast<std::size_t>(level) * 2u, ' ');
    out += pad;
    out += '<';
    out += element.name;
    for (const auto& [key, value] : element.attributes) {
        out += ' ';
        out += key;
        out += "=\"";
        appendEscaped(out, value, true);
        out += '"';
    }
    const bool hasText = !element.text.empty() && !(isAllSpace(element.text) && !element.children.empty());
    if (element.children.empty() && !hasText) {
        out += "/>\n";
        return;
    }
    out += '>';
    if (element.children.empty()) {
        appendEscaped(out, element.text, false);
        out += "</";
        out += element.name;
        out += ">\n";
        return;
    }
    out += '\n';
    if (hasText) {
        out += pad;
        out += "  ";
        appendEscaped(out, element.text, false);
        out += '\n';
    }
    for (const auto& child : element.children) serializeInto(out, child, level + 1);
    out += pad;
    out += "</";
    out += element.name;
    out += ">\n";
}

}

void appendUtf8(std::string& out, std::uint32_t cp) {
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

std::string Element::attributeOr(std::string_view key, std::string fallback) const {
    const auto* value = attribute(key);
    return value ? *value : std::move(fallback);
}

const Element* Element::child(std::string_view childName) const {
    for (const auto& entry : children) {
        if (entry.name == childName) return &entry;
    }
    return nullptr;
}

std::vector<const Element*> Element::childrenNamed(std::string_view childName) const {
    std::vector<const Element*> out;
    for (const auto& entry : children) {
        if (entry.name == childName) out.push_back(&entry);
    }
    return out;
}

Result<Document> parse(std::string_view utf8) {
    if (utf8.size() > kMaxXmlBytes) {
        return std::unexpected(Error{"XmlTooLarge", "XML file exceeds the 8 MiB limit"});
    }
    return Parser(utf8).document();
}

std::string serialize(const Element& element, int indentLevel) {
    std::string out;
    serializeInto(out, element, indentLevel);
    return out;
}

}

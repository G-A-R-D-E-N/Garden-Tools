#include "RadiclePluginCellEditArguments.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4ide/core/JsonInt.hpp>
#include <fo4/forms/cell_edit.hpp>
#include <fo4/forms/placed_reference.hpp>

namespace fo4ide::plugin::editargs {

std::optional<float> numberField(const nlohmann::json& object, const char* key) {
    if (!object.is_object() || !object.contains(key) || !object.at(key).is_number()) return std::nullopt;
    // Constraint: a JSON number too large for a float converts to infinity, which must not reach a record.
    const auto value = object.at(key).get<float>();
    if (!std::isfinite(value)) return std::nullopt;
    return value;
}

std::optional<Error> parseOwnershipEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference ownership must be null or {owner: FormKey, noCrime: bool, rank: integer or null}"
    };
    if (value.is_null()) {
        edit.ownership = fo4::forms::OwnershipEdit{};
        return std::nullopt;
    }
    if (!value.is_object() || !value.contains("owner") || !value.at("owner").is_string()) return invalid;
    fo4::forms::OwnershipEdit ownership;
    try {
        ownership.owner = fo4::FormKey::parse(value.at("owner").get<std::string>());
    } catch (const std::exception& error) {
        return Error{"InvalidFormKey", error.what()};
    }
    if (value.contains("noCrime")) {
        if (!value.at("noCrime").is_boolean()) return invalid;
        ownership.no_crime = value.at("noCrime").get<bool>();
    }
    if (value.contains("rank") && !value.at("rank").is_null()) {
        const auto rank = core::jsonInt(value.at("rank"));
        if (!rank) return invalid;
        ownership.faction_rank = *rank;
    }
    edit.ownership = std::move(ownership);
    return std::nullopt;
}

std::optional<Error> parsePrimitiveEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference primitive must be {bounds: {x, y, z}, color: [r, g, b, a]} and may omit either part"
    };
    if (!value.is_object()) return invalid;
    if (value.contains("type")) return Error{"PlacedEditInvalid", "The primitive shape type is read-only"};
    fo4::forms::PrimitiveValuesEdit values;
    if (value.contains("bounds")) {
        const auto& bounds = value.at("bounds");
        const auto x = numberField(bounds, "x");
        const auto y = numberField(bounds, "y");
        const auto z = numberField(bounds, "z");
        if (!x || !y || !z) return invalid;
        if (*x < 0.0f || *y < 0.0f || *z < 0.0f) {
            return Error{"PlacedEditArgumentsMissing", "EditPlacedReference primitive bounds must be non-negative"};
        }
        values.bounds = std::array<float, 3>{*x, *y, *z};
    }
    if (value.contains("color")) {
        const auto& color = value.at("color");
        if (!color.is_array() || color.size() != 4) return invalid;
        std::array<float, 4> rgba{};
        for (std::size_t i = 0; i < rgba.size(); ++i) {
            if (!color[i].is_number()) return invalid;
            rgba[i] = color[i].get<float>();
        }
        values.color = rgba;
    }
    if (!values.bounds && !values.color) return invalid;
    edit.primitive_values = std::move(values);
    return std::nullopt;
}

std::optional<Error> parseLinkedReferencesEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference linkedReferences must be an array of {keyword: FormKey or null, reference: FormKey}"
    };
    if (!value.is_array()) return invalid;
    std::vector<fo4::forms::LinkedReferenceEdit> links;
    for (const auto& entry : value) {
        if (!entry.is_object() || !entry.contains("reference") || !entry.at("reference").is_string()) return invalid;
        fo4::forms::LinkedReferenceEdit link;
        try {
            link.reference = fo4::FormKey::parse(entry.at("reference").get<std::string>());
            if (entry.contains("keyword") && !entry.at("keyword").is_null()) {
                if (!entry.at("keyword").is_string()) return invalid;
                link.keyword = fo4::FormKey::parse(entry.at("keyword").get<std::string>());
            }
        } catch (const std::exception& error) {
            return Error{"InvalidFormKey", error.what()};
        }
        links.push_back(std::move(link));
    }
    edit.linked_references = std::move(links);
    return std::nullopt;
}

std::optional<Error> parseFieldsEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference fields must be an object of group name to null or an array of [signature, value...] entries; a value is a number, a string or null"
    };
    if (!value.is_object() || value.empty()) return invalid;
    for (const auto& [group, list] : value.items()) {
        fo4::forms::PlacedFieldGroupEdit entry;
        entry.group = group;
        if (!list.is_null() && !list.is_array()) return invalid;
        for (const auto& item : list) {
            if (!item.is_array() || item.empty() || !item.at(0).is_string()) return invalid;
            fo4::forms::PlacedFieldSub sub;
            sub.signature = item.at(0).get<std::string>();
            for (std::size_t i = 1; i < item.size(); ++i) {
                const auto& token = item.at(i);
                if (token.is_null()) {
                    sub.tokens.emplace_back(std::monostate{});
                } else if (token.is_number()) {
                    sub.tokens.emplace_back(token.get<double>());
                } else if (token.is_string()) {
                    sub.tokens.emplace_back(token.get<std::string>());
                } else {
                    return invalid;
                }
            }
            entry.subs.push_back(std::move(sub));
        }
        edit.fields.push_back(std::move(entry));
    }
    return std::nullopt;
}

bool parseIndexPath(const nlohmann::json& entry, std::vector<std::size_t>& path) {
    if (!entry.contains("path")) return true;
    const auto& steps = entry.at("path");
    if (!steps.is_array() || steps.empty()) return false;
    for (const auto& step : steps) {
        const auto index = core::jsonInt(step);
        if (!index || *index < 0) return false;
        path.push_back(static_cast<std::size_t>(*index));
    }
    return true;
}

std::optional<Error> parseVmadValue(const nlohmann::json& entry, fo4::VmadValue& out) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference script values need {kind: object|string|int|float|bool, value, alias?: integer for an object}"
    };
    if (!entry.contains("kind") || !entry.at("kind").is_string()) return invalid;
    const auto kind = entry.at("kind").get<std::string>();
    const nlohmann::json none;
    const auto& raw = entry.contains("value") ? entry.at("value") : none;
    if (entry.contains("alias") && kind != "object") return invalid;
    if (kind == "object") {
        fo4::VmadObjectValue object;
        if (!raw.is_null() && !raw.is_string()) return invalid;
        try {
            if (raw.is_string() && !raw.get<std::string>().empty()) object.target = fo4::FormKey::parse(raw.get<std::string>());
        } catch (const std::exception& error) {
            return Error{"InvalidFormKey", error.what()};
        }
        if (entry.contains("alias") && !entry.at("alias").is_null()) {
            const auto alias = core::jsonInt(entry.at("alias"));
            if (!alias || *alias < -32768 || *alias > 32767) return invalid;
            object.alias = static_cast<std::int16_t>(*alias);
        }
        out = object;
    } else if (kind == "string") {
        if (!raw.is_string()) return invalid;
        const auto text = raw.get<std::string>();
        if (text.find('\0') != std::string::npos) return Error{"InvalidPropertyValue", "string value must not contain NUL"};
        out = text;
    } else if (kind == "int") {
        const auto number = raw.is_number_integer() ? core::jsonInt(raw) : std::nullopt;
        if (!number) return Error{"InvalidPropertyValue", "int value must fit a signed 32-bit integer"};
        out = static_cast<std::int32_t>(*number);
    } else if (kind == "float") {
        if (!raw.is_number()) return invalid;
        const auto number = raw.get<float>();
        if (!std::isfinite(number)) return Error{"InvalidPropertyValue", "float value must be a finite number"};
        out = number;
    } else if (kind == "bool") {
        if (!raw.is_boolean()) return invalid;
        out = raw.get<bool>();
    } else {
        return invalid;
    }
    return std::nullopt;
}

std::optional<Error> parseScriptValuesEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference scriptValues must be a non-empty array of {script: index, property: index, element?: index or path?: [child indexes] for a struct member, kind: object|string|int|float|bool, value, alias?: integer for an object}"
    };
    if (!value.is_array() || value.empty()) return invalid;
    for (const auto& entry : value) {
        if (!entry.is_object() || !entry.contains("kind") || !entry.at("kind").is_string()) return invalid;
        const int script = entry.contains("script") ? core::jsonInt(entry.at("script")).value_or(-1) : -1;
        const int property = entry.contains("property") ? core::jsonInt(entry.at("property")).value_or(-1) : -1;
        const int element = entry.contains("element") ? core::jsonInt(entry.at("element")).value_or(-1) : 0;
        if (script < 0 || property < 0 || element < 0) return invalid;
        fo4::forms::PlacedScriptValueEdit item;
        item.script = static_cast<std::size_t>(script);
        item.property = static_cast<std::size_t>(property);
        item.element = static_cast<std::size_t>(element);
        if (entry.contains("path") && entry.contains("element")) return invalid;
        if (!parseIndexPath(entry, item.path)) return invalid;
        if (auto error = parseVmadValue(entry, item.value)) return error;
        edit.script_values.push_back(std::move(item));
    }
    return std::nullopt;
}

bool parseMemberDeclarations(const nlohmann::json& entry, std::vector<fo4::VmadMemberDeclaration>& out) {
    if (!entry.contains("members")) return true;
    const auto& members = entry.at("members");
    if (!members.is_array()) return false;
    for (const auto& member : members) {
        if (!member.is_object() || !member.contains("name") || !member.at("name").is_string() ||
            !member.contains("type") || !member.at("type").is_string()) {
            return false;
        }
        out.push_back({member.at("name").get<std::string>(), member.at("type").get<std::string>()});
    }
    return true;
}

std::optional<Error> parseScriptArraysEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference scriptArrays must be a non-empty array of {script: index, property: index, path?: [child indexes], op: append|remove, index: element index for remove, kind, value and alias for a scalar append, members?: [{name, type}] for a blank struct append}"
    };
    if (!value.is_array() || value.empty()) return invalid;
    for (const auto& entry : value) {
        if (!entry.is_object() || !entry.contains("op") || !entry.at("op").is_string()) return invalid;
        const int script = entry.contains("script") ? core::jsonInt(entry.at("script")).value_or(-1) : -1;
        const int property = entry.contains("property") ? core::jsonInt(entry.at("property")).value_or(-1) : -1;
        if (script < 0 || property < 0) return invalid;
        fo4::forms::PlacedScriptArrayEdit item;
        item.script = static_cast<std::size_t>(script);
        item.property = static_cast<std::size_t>(property);
        if (!parseIndexPath(entry, item.path)) return invalid;
        const auto op = entry.at("op").get<std::string>();
        if (op == "remove") {
            const int index = entry.contains("index") ? core::jsonInt(entry.at("index")).value_or(-1) : -1;
            if (index < 0 || entry.contains("kind") || entry.contains("value")) return invalid;
            item.edit.remove = true;
            item.edit.index = static_cast<std::size_t>(index);
        } else if (op == "append") {
            if (entry.contains("index")) return invalid;
            if (entry.contains("members")) {
                std::vector<fo4::VmadMemberDeclaration> members;
                if (entry.contains("kind") || !parseMemberDeclarations(entry, members)) return invalid;
                try {
                    item.edit.blank = fo4::blank_vmad_struct(members);
                } catch (const std::exception& error) {
                    return Error{"InvalidPropertyValue", error.what()};
                }
            } else if (entry.contains("kind")) {
                fo4::VmadValue element;
                if (auto error = parseVmadValue(entry, element)) return error;
                item.edit.value = std::move(element);
            } else if (entry.contains("value") || entry.contains("alias")) {
                return invalid;
            }
        } else {
            return invalid;
        }
        edit.script_arrays.push_back(std::move(item));
    }
    return std::nullopt;
}

std::optional<Error> parseScriptStructureEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    using Op = fo4::forms::PlacedScriptStructureEdit::Op;
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference scriptStructure must be a non-empty array of {op: addScript, name, flags?} | {op: removeScript, script} | {op: addProperty, script, name, type: Papyrus type, members?: [{name, type}]} | {op: removeProperty, script, property}"
    };
    if (!value.is_array() || value.empty()) return invalid;
    const auto index = [](const nlohmann::json& entry, const char* key) -> std::optional<std::size_t> {
        if (!entry.contains(key)) return std::nullopt;
        const auto number = core::jsonInt(entry.at(key));
        if (!number || *number < 0) return std::nullopt;
        return static_cast<std::size_t>(*number);
    };
    const auto text = [](const nlohmann::json& entry, const char* key) -> std::optional<std::string> {
        if (!entry.contains(key) || !entry.at(key).is_string()) return std::nullopt;
        auto out = entry.at(key).get<std::string>();
        if (out.empty() || out.find('\0') != std::string::npos) return std::nullopt;
        return out;
    };
    for (const auto& entry : value) {
        if (!entry.is_object() || !entry.contains("op") || !entry.at("op").is_string()) return invalid;
        const auto op = entry.at("op").get<std::string>();
        fo4::forms::PlacedScriptStructureEdit item;
        if (op == "addScript") {
            const auto name = text(entry, "name");
            if (!name) return invalid;
            item.op = Op::add_script;
            item.name = *name;
            if (entry.contains("flags")) {
                const auto flags = core::jsonInt(entry.at("flags"));
                if (!flags || *flags < 0 || *flags > 255) return invalid;
                item.flags = static_cast<std::uint8_t>(*flags);
            }
        } else if (op == "removeScript") {
            const auto script = index(entry, "script");
            if (!script) return invalid;
            item.op = Op::remove_script;
            item.script = *script;
        } else if (op == "addProperty") {
            const auto script = index(entry, "script");
            const auto name = text(entry, "name");
            const auto type = text(entry, "type");
            std::vector<fo4::VmadMemberDeclaration> members;
            if (!script || !name || !type || !parseMemberDeclarations(entry, members)) return invalid;
            item.op = Op::add_property;
            item.script = *script;
            item.name = *name;
            try {
                item.value = fo4::blank_vmad_property(*name, *type, members);
            } catch (const std::exception& error) {
                return Error{"InvalidPropertyValue", error.what()};
            }
        } else if (op == "removeProperty") {
            const auto script = index(entry, "script");
            const auto property = index(entry, "property");
            if (!script || !property) return invalid;
            item.op = Op::remove_property;
            item.script = *script;
            item.property = *property;
        } else {
            return invalid;
        }
        edit.script_structure.push_back(std::move(item));
    }
    return std::nullopt;
}

std::optional<Error> parseTeleportEdit(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& edit) {
    const auto invalid = Error{
        "PlacedEditArgumentsMissing",
        "EditPlacedReference teleport must be null or {door: FormKey, position: {x, y, z}, rotation: {x, y, z}, flags?: non-negative integer, transitionInterior?: CELL FormKey or null}"
    };
    if (value.is_null()) {
        edit.remove_teleport = true;
        return std::nullopt;
    }
    if (!value.is_object() || !value.contains("door") || !value.at("door").is_string() ||
        !value.contains("position") || !value.contains("rotation")) {
        return invalid;
    }
    const auto& position = value.at("position");
    const auto& rotation = value.at("rotation");
    const auto x = numberField(position, "x");
    const auto y = numberField(position, "y");
    const auto z = numberField(position, "z");
    const auto rx = numberField(rotation, "x");
    const auto ry = numberField(rotation, "y");
    const auto rz = numberField(rotation, "z");
    if (!x || !y || !z || !rx || !ry || !rz) return invalid;
    fo4::forms::TeleportEdit teleport;
    try {
        teleport.door = fo4::FormKey::parse(value.at("door").get<std::string>());
    } catch (const std::exception& error) {
        return Error{"InvalidFormKey", error.what()};
    }
    teleport.destination = fo4::forms::PositionRotation{.x = *x, .y = *y, .z = *z, .rx = *rx, .ry = *ry, .rz = *rz};
    if (value.contains("flags")) {
        const auto flags = core::jsonInt(value.at("flags"));
        if (!flags || *flags < 0) return invalid;
        teleport.flags = static_cast<std::uint32_t>(*flags);
    }
    if (value.contains("transitionInterior")) {
        const auto& interior = value.at("transitionInterior");
        if (!interior.is_null() && !interior.is_string()) return invalid;
        try {
            teleport.transition_interior = interior.is_null()
                ? std::optional<fo4::FormKey>{}
                : std::optional<fo4::FormKey>{fo4::FormKey::parse(interior.get<std::string>())};
        } catch (const std::exception& error) {
            return Error{"InvalidFormKey", error.what()};
        }
    }
    edit.teleport = std::move(teleport);
    return std::nullopt;
}

}  // namespace fo4ide::plugin::editargs
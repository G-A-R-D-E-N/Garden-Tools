#include <fo4ide/fomod/Fomod.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iterator>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/io/atomic_write.hpp>

namespace fo4ide::fomod {
namespace {

namespace fs = std::filesystem;

bool validUtf8(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto lead = static_cast<unsigned char>(text[i]);
        std::size_t extra = 0;
        std::uint32_t cp = 0;
        if (lead < 0x80u) {
            ++i;
            continue;
        }
        if (lead >= 0xC2u && lead <= 0xDFu) {
            extra = 1;
            cp = lead & 0x1Fu;
        } else if (lead >= 0xE0u && lead <= 0xEFu) {
            extra = 2;
            cp = lead & 0x0Fu;
        } else if (lead >= 0xF0u && lead <= 0xF4u) {
            extra = 3;
            cp = lead & 0x07u;
        } else {
            return false;
        }
        if (i + extra >= text.size()) return false;
        for (std::size_t k = 1; k <= extra; ++k) {
            const auto next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0u) != 0x80u) return false;
            cp = (cp << 6u) | (next & 0x3Fu);
        }
        if ((extra == 2 && cp < 0x800u) || (extra == 3 && (cp < 0x10000u || cp > 0x10FFFFu)) ||
            (cp >= 0xD800u && cp <= 0xDFFFu)) {
            return false;
        }
        i += extra + 1;
    }
    return true;
}

std::string latin1ToUtf8(std::string_view bytes) {
    std::string out;
    out.reserve(bytes.size());
    for (const char c : bytes) xml::appendUtf8(out, static_cast<unsigned char>(c));
    return out;
}

std::string declaredEncoding(std::string_view bytes) {
    const auto head = lowerAscii(std::string(bytes.substr(0, 200)));
    const auto at = head.find("encoding");
    if (at == std::string::npos) return {};
    const auto quote = head.find_first_of("\"'", at);
    if (quote == std::string::npos) return {};
    const auto end = head.find(head[quote], quote + 1);
    return end == std::string::npos ? std::string{} : head.substr(quote + 1, end - quote - 1);
}

Result<std::string> utf16ToUtf8(std::string_view bytes, bool bigEndian) {
    if (bytes.size() % 2 != 0) return std::unexpected(Error{"BadEncoding", "UTF-16 data has an odd number of bytes"});
    std::string out;
    out.reserve(bytes.size());
    const auto unit = [&](std::size_t index) {
        const auto a = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[index * 2]));
        const auto b = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[index * 2 + 1]));
        return bigEndian ? ((a << 8u) | b) : ((b << 8u) | a);
    };
    const std::size_t count = bytes.size() / 2;
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t cp = unit(i);
        if (cp >= 0xD800u && cp <= 0xDBFFu) {
            if (i + 1 >= count) return std::unexpected(Error{"BadEncoding", "UTF-16 data ends inside a surrogate pair"});
            const auto low = unit(i + 1);
            if (low < 0xDC00u || low > 0xDFFFu) return std::unexpected(Error{"BadEncoding", "UTF-16 data has a bad surrogate pair"});
            cp = 0x10000u + ((cp - 0xD800u) << 10u) + (low - 0xDC00u);
            ++i;
        } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
            return std::unexpected(Error{"BadEncoding", "UTF-16 data has a bad surrogate pair"});
        }
        xml::appendUtf8(out, cp);
    }
    return out;
}

std::vector<std::string> splitSegments(std::string_view relative) {
    std::vector<std::string> out;
    std::string current;
    for (const char c : relative) {
        if (c == '/' || c == '\\') {
            if (!current.empty()) out.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) out.push_back(std::move(current));
    return out;
}

std::optional<fs::path> childNamed(const fs::path& directory, const std::string& name) {
    std::error_code ec;
    const auto exact = directory / utf8Path(name);
    if (fs::exists(exact, ec)) return exact;
    ec.clear();
    const auto wanted = lowerAscii(name);
    for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& entry = it->path();
        if (lowerAscii(utf8Text(entry.filename())) == wanted) return entry;
    }
    return std::nullopt;
}

Result<std::string> readWholeFile(const fs::path& path) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec) return std::unexpected(Error{"ReadFailed", "Could not read " + path.string()});
    if (size > xml::kMaxXmlBytes * 2u) return std::unexpected(Error{"FileTooLarge", path.filename().string() + " exceeds the 8 MiB limit"});
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return std::unexpected(Error{"ReadFailed", "Could not open " + path.string()});
    std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    return bytes;
}

}

Result<DecodedText> decodeBytes(std::string_view bytes) {
    DecodedText out;
    const auto byteAt = [&](std::size_t i) { return static_cast<unsigned char>(bytes[i]); };
    const bool bomLe = bytes.size() >= 2 && byteAt(0) == 0xFF && byteAt(1) == 0xFE;
    const bool bomBe = bytes.size() >= 2 && byteAt(0) == 0xFE && byteAt(1) == 0xFF;
    const bool bareBe = bytes.size() >= 2 && byteAt(0) == 0 && byteAt(1) == '<';
    if (bomLe || bomBe || bareBe || (bytes.size() >= 2 && byteAt(0) == '<' && byteAt(1) == 0)) {
        auto text = utf16ToUtf8(bytes.substr(bomLe || bomBe ? 2 : 0), bomBe || bareBe);
        if (!text) return std::unexpected(text.error());
        out.utf8 = std::move(*text);
        out.encoding = Encoding::Utf16;
        return out;
    }
    if (bytes.size() >= 3 && byteAt(0) == 0xEF && byteAt(1) == 0xBB && byteAt(2) == 0xBF) bytes.remove_prefix(3);
    const auto declared = declaredEncoding(bytes);
    const bool singleByte = declared == "windows-1252" || declared == "iso-8859-1" || declared == "latin1" ||
                            declared == "iso-8859-15" || declared == "us-ascii" || declared == "cp1252";
    if (validUtf8(bytes)) {
        out.utf8 = std::string(bytes);
    } else {
        out.utf8 = latin1ToUtf8(bytes);
        out.note = (singleByte ? "Read as " + declared : "Not valid UTF-8; read as Latin-1") + " and will be saved as UTF-8.";
    }
    return out;
}

std::string encodeBytes(std::string_view utf8, Encoding encoding) {
    if (encoding == Encoding::Utf8) return std::string(utf8);
    std::string out;
    out.reserve(utf8.size() * 2 + 2);
    out.push_back(static_cast<char>(0xFF));
    out.push_back(static_cast<char>(0xFE));
    const auto put = [&out](std::uint32_t unit) {
        out.push_back(static_cast<char>(unit & 0xFFu));
        out.push_back(static_cast<char>((unit >> 8u) & 0xFFu));
    };
    std::size_t i = 0;
    while (i < utf8.size()) {
        const auto lead = static_cast<unsigned char>(utf8[i]);
        std::size_t extra = 0;
        std::uint32_t cp = lead;
        if (lead >= 0xF0u) {
            extra = 3;
            cp = lead & 0x07u;
        } else if (lead >= 0xE0u) {
            extra = 2;
            cp = lead & 0x0Fu;
        } else if (lead >= 0xC0u) {
            extra = 1;
            cp = lead & 0x1Fu;
        }
        for (std::size_t k = 1; k <= extra && i + k < utf8.size(); ++k) {
            cp = (cp << 6u) | (static_cast<unsigned char>(utf8[i + k]) & 0x3Fu);
        }
        i += extra + 1;
        if (cp >= 0x10000u) {
            const auto shifted = cp - 0x10000u;
            put(0xD800u + (shifted >> 10u));
            put(0xDC00u + (shifted & 0x3FFu));
        } else {
            put(cp);
        }
    }
    return out;
}

std::optional<std::string> unsafeRelativePath(std::string_view relative) {
    for (const char c : relative) {
        if (static_cast<unsigned char>(c) < 0x20u) return "contains a control character";
        if (c == ':') return "contains ':' (drive letters and streams are not allowed)";
    }
    if (!relative.empty() && (relative.front() == '/' || relative.front() == '\\')) return "must be relative to the mod folder";
    for (const auto& segment : splitSegments(relative)) {
        if (segment == "..") return "must not contain '..'";
    }
    return std::nullopt;
}

std::optional<fs::path> resolveInFolder(const fs::path& root, std::string_view relative) {
    if (unsafeRelativePath(relative)) return std::nullopt;
    fs::path current = root;
    for (const auto& segment : splitSegments(relative)) {
        if (segment == ".") continue;
        const auto next = childNamed(current, segment);
        if (!next) return std::nullopt;
        current = *next;
    }
    return current;
}

FomodFiles locateFomodFiles(const fs::path& modFolder) {
    FomodFiles files;
    std::error_code ec;
    const auto folder = childNamed(modFolder, "fomod");
    files.folder = folder && fs::is_directory(*folder, ec) ? *folder : modFolder / "fomod";
    const auto infoPath = fs::is_directory(files.folder, ec) ? childNamed(files.folder, "info.xml") : std::nullopt;
    const auto modulePath = fs::is_directory(files.folder, ec) ? childNamed(files.folder, "ModuleConfig.xml") : std::nullopt;
    files.infoFile = infoPath ? *infoPath : files.folder / "info.xml";
    files.moduleFile = modulePath ? *modulePath : files.folder / "ModuleConfig.xml";
    return files;
}

Result<ReadOutcome> readFomodFolder(const fs::path& modFolder) {
    std::error_code ec;
    if (!fs::is_directory(modFolder, ec)) {
        return std::unexpected(Error{"NotADirectory", "Mod folder does not exist: " + modFolder.string()});
    }
    ReadOutcome out;
    out.files = locateFomodFiles(modFolder);

    const auto load = [&out](const fs::path& path, const char* label, auto parse, auto& slot, Encoding& encoding) {
        std::error_code exists;
        if (!fs::is_regular_file(path, exists)) return;
        auto bytes = readWholeFile(path);
        if (!bytes) {
            out.errors.push_back(std::string(label) + ": " + bytes.error().message);
            return;
        }
        auto decoded = decodeBytes(*bytes);
        if (!decoded) {
            out.errors.push_back(std::string(label) + ": " + decoded.error().message);
            return;
        }
        if (!decoded->note.empty()) out.notes.push_back(std::string(label) + ": " + decoded->note);
        auto parsed = parse(decoded->utf8);
        if (!parsed) {
            out.errors.push_back(std::string(label) + ": " + parsed.error().message);
            return;
        }
        slot = std::move(*parsed);
        encoding = decoded->encoding;
    };
    load(out.files.infoFile, "info.xml", [](std::string_view text) { return parseInfo(text); }, out.document.info,
         out.document.infoEncoding);
    load(out.files.moduleFile, "ModuleConfig.xml", [](std::string_view text) { return parseModuleConfig(text); },
         out.document.config, out.document.moduleEncoding);
    return out;
}

Result<WriteOutcome> writeFomodFolder(const fs::path& modFolder, const FomodDocument& document, bool dryRun) {
    std::error_code ec;
    if (!fs::is_directory(modFolder, ec)) {
        return std::unexpected(Error{"NotADirectory", "Mod folder does not exist: " + modFolder.string()});
    }
    if (!document.info && !document.config) {
        return std::unexpected(Error{"NothingToWrite", "The document has neither info nor module configuration"});
    }
    WriteOutcome out;
    if (document.info) out.infoXml = writeInfo(*document.info, document.infoEncoding);
    if (document.config) out.moduleXml = writeModuleConfig(*document.config, document.moduleEncoding);
    if (dryRun) return out;

    const auto files = locateFomodFiles(modFolder);
    fs::create_directories(files.folder, ec);
    if (ec) return std::unexpected(Error{"WriteFailed", "Could not create " + files.folder.string()});

    struct Item {
        fs::path path;
        std::string bytes;
        bool existed = false;
    };
    std::vector<Item> items;
    if (document.info) items.push_back({files.infoFile, encodeBytes(out.infoXml, document.infoEncoding)});
    if (document.config) items.push_back({files.moduleFile, encodeBytes(out.moduleXml, document.moduleEncoding)});

    std::vector<fo4::io::StagedFile> staged;
    const auto cancelFrom = [&staged](std::size_t first) {
        for (std::size_t i = first; i < staged.size(); ++i) std::move(staged[i]).cancel();
    };
    try {
        for (const auto& item : items) {
            auto stage = fo4::io::StagedFile::create(item.path);
            stage.write(std::as_bytes(std::span<const char>(item.bytes.data(), item.bytes.size())));
            stage.finish();
            staged.push_back(std::move(stage));
        }
    } catch (const std::exception& ex) {
        cancelFrom(0);
        return std::unexpected(Error{"WriteFailed", std::string("Could not stage the installer files: ") + ex.what()});
    }

    for (auto& item : items) {
        std::error_code local;
        if (!fs::is_regular_file(item.path, local)) continue;
        auto backup = item.path;
        backup += ".bak";
        fs::copy_file(item.path, backup, fs::copy_options::overwrite_existing, local);
        if (local) {
            cancelFrom(0);
            return std::unexpected(Error{"BackupFailed", "Could not back up " + item.path.string()});
        }
        item.existed = true;
        out.backups.push_back(backup);
    }

    for (std::size_t i = 0; i < items.size(); ++i) {
        try {
            std::move(staged[i]).commit();
        } catch (const std::exception& ex) {
            for (std::size_t done = 0; done < i; ++done) {
                std::error_code restore;
                auto backup = items[done].path;
                backup += ".bak";
                if (items[done].existed) fs::copy_file(backup, items[done].path, fs::copy_options::overwrite_existing, restore);
                else fs::remove(items[done].path, restore);
            }
            cancelFrom(i + 1);
            return std::unexpected(Error{"WriteFailed", "Could not write " + items[i].path.string() + ": " + ex.what()});
        }
        out.written.push_back(items[i].path);
    }
    return out;
}

}
